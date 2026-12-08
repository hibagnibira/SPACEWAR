extends Node

# The screen stack: pushes screens (menus, popups) over the game, handles pause, focus return, the pause/cancel
# keys and scene changes with a transition and a loading screen. Screens are found by the group "bevel_screen" and
# called by name (_bevel_open, _bevel_close, cancel, handle_input, focus_default); this file knows no screen class.

signal screen_opened(screen: Control)
signal screen_closed(screen: Control)
signal scene_changed(path: String)

const LOADING_DELAY_MSEC := 300
const SAFETY_SECONDS := 60.0
const NAME_META := &"_bv_screen_name"
const HELPER_META := &"_bv_screen_helper"
const KEEP_META := &"_bv_keep"
const MODE_META := &"_bv_process_mode"

## True while change_scene runs; all input is swallowed then.
var busy: bool = false
var ui

var _scenes: Dictionary = {}
var _stack: Array[Control] = []
var _focus_return: Dictionary = {}
var _frozen: Dictionary = {}
var _root_screen: Control
var _pause_active: bool = false
var _paused_before: bool = false
var _change_id: int = 0
var _loading: Control


func setup(ui_node: Node) -> void:
	ui = ui_node
	process_mode = Node.PROCESS_MODE_ALWAYS
	for key in ui.config.screens:
		register(str(key), str(ui.config.screens[key]))


func register(screen_name: String, scene_path: String) -> void:
	_scenes[screen_name] = scene_path


func has_screen(screen_name: String) -> bool:
	return _scenes.has(screen_name)


## `screen` is a registered name, a "res://" scene path or a PackedScene. Returns null on failure.
func push(screen: Variant, options: Dictionary = {}) -> Control:
	var screen_name := ""
	var packed: PackedScene = null
	if screen is PackedScene:
		packed = screen
	elif screen is String or screen is StringName:
		var key := String(screen)
		var path := key
		if _scenes.has(key):
			screen_name = key
			path = _scenes[key]
		elif not (key.begins_with("res://") or key.begins_with("uid://")):
			push_error("BevelUI.screens.push: no screen named \"%s\" is registered." % key)
			return null
		packed = _load_scene(path)
	else:
		push_error("BevelUI.screens.push: expected a screen name, a scene path or a PackedScene.")
		return null
	if packed == null:
		return null
	var node := packed.instantiate()
	var control := node as Control
	if control == null:
		push_error("BevelUI.screens.push: the scene's root must be a Control.")
		node.free()
		return null

	var previous := top()
	var focus_owner := get_viewport().gui_get_focus_owner()
	if previous != null:
		_freeze(previous)
	control.process_mode = Node.PROCESS_MODE_ALWAYS
	control.set_meta(NAME_META, screen_name)
	ui.screens_layer.add_child(control)
	_after_add(control, screen_name, options, focus_owner)
	return control


## The object that answers for `screen`: its BevelScreenHelper if it has one, else the screen itself.
func api(screen: Control) -> Object:
	if screen == null or not is_instance_valid(screen):
		return null
	if screen.has_meta(HELPER_META):
		var helper: Variant = screen.get_meta(HELPER_META)
		if helper != null and is_instance_valid(helper):
			return helper
	return screen


## Opens a Control that is already in the tree (not instantiated, not reparented) as a screen. It is hidden again
## (not freed) when it closes.
func push_existing(control: Control, options: Dictionary = {}) -> Control:
	if control == null or not is_instance_valid(control) or not control.is_inside_tree():
		push_error("BevelUI.screens.push_existing: the control must be inside the scene tree.")
		return null
	if _stack.has(control):
		return control
	var previous := top()
	var focus_owner := get_viewport().gui_get_focus_owner()
	if previous != null and previous != control:
		# A menu nested inside the one below (a sub-menu panel) must not be frozen with it.
		_freeze(previous, control)
	control.set_meta(KEEP_META, true)
	control.set_meta(NAME_META, "")
	# Menus work while the game is paused, like pushed screens; the node's own mode comes back when it closes.
	if control.process_mode != Node.PROCESS_MODE_ALWAYS:
		control.set_meta(MODE_META, control.process_mode)
		control.process_mode = Node.PROCESS_MODE_ALWAYS
	control.visible = true
	_after_add(control, "", options, focus_owner)
	return control


# What push and push_existing share once the node is in the tree.
func _after_add(control: Control, screen_name: String, options: Dictionary, focus_owner: Control) -> void:
	_stack.append(control)
	# Freed by someone else (the game frees a menu, or the scene it lives in) instead of closed: forget it, or the
	# stack would hold a freed screen.
	if not control.tree_exiting.is_connected(_on_screen_exiting.bind(control)):
		control.tree_exiting.connect(_on_screen_exiting.bind(control), CONNECT_ONE_SHOT)
	_focus_return[control] = focus_owner
	var target := api(control)
	if target != null and target.has_method("_bevel_open"):
		target.call("_bevel_open", screen_name, options)
	screen_opened.emit(control)
	_update_pause()
	if not ui.focus.using_mouse:
		_focus_default(control)


func _on_screen_exiting(screen: Control) -> void:
	var index := _stack.find(screen)
	if index < 0:
		return
	var was_top := index == _stack.size() - 1
	_stack.remove_at(index)
	_frozen.erase(screen)
	var saved: Variant = _focus_return.get(screen, null)
	_focus_return.erase(screen)
	screen_closed.emit(screen)
	if was_top:
		var below := top()
		if below != null:
			_thaw(below)
	_update_pause()
	if was_top:
		_restore_focus.call_deferred(saved)


func pop() -> void:
	if not _stack.is_empty():
		close(_stack[_stack.size() - 1])


## Closes `screen` and every screen above it.
func close(screen: Control) -> void:
	var index := _stack.find(screen)
	if index < 0:
		return
	var saved: Variant = _focus_return.get(screen, null)
	while _stack.size() > index:
		_close_top()
	_update_pause()
	_restore_focus(saved)


func replace(screen: Variant, options: Dictionary = {}) -> Control:
	var old: Control = null
	if not _stack.is_empty():
		old = _stack[_stack.size() - 1]
	var fresh := push(screen, options)
	if fresh == null or old == null:
		return fresh
	# The new screen takes over the old one's focus return; the old one is closed from underneath.
	_focus_return[fresh] = _focus_return.get(old, null)
	_stack.erase(old)
	if old.has_meta(KEEP_META):
		_thaw(old)
	_frozen.erase(old)
	_focus_return.erase(old)
	_dispose(old)
	_update_pause()
	return fresh


func clear() -> void:
	if not _stack.is_empty():
		close(_stack[0])


## The top pushed screen, else the current scene's root screen, else null.
func top() -> Control:
	if not _stack.is_empty():
		return _stack[_stack.size() - 1]
	if _root_screen != null and is_instance_valid(_root_screen):
		return _root_screen
	return null


## Pushed screens, bottom first.
func stack() -> Array:
	return _stack.duplicate()


func is_open(screen_name: String) -> bool:
	for screen in _stack:
		if str(screen.get_meta(NAME_META, "")) == screen_name:
			return true
	return false


## Called by a screen that is the current scene's root, so it is the "top" when nothing is pushed.
func set_root_screen(screen: Control) -> void:
	_root_screen = screen
	# Registered late (deferred), after a screen was already pushed over it: it's covered, so freeze it too.
	if screen != null and not _stack.is_empty():
		_freeze(screen)
	# The bound callable is what's connected, so that's what the check must look for.
	if screen != null and not screen.tree_exiting.is_connected(_on_root_exiting.bind(screen)):
		screen.tree_exiting.connect(_on_root_exiting.bind(screen), CONNECT_ONE_SHOT)


func _on_root_exiting(screen: Control) -> void:
	if _root_screen == screen:
		_root_screen = null


# ---------------------------------------------------------------- scene changes

func change_scene(path: String) -> void:
	if busy:
		return
	if not ResourceLoader.exists(path):
		push_error("BevelUI.screens.change_scene: \"%s\" does not exist." % path)
		return
	busy = true
	_change_id += 1
	var id := _change_id
	get_tree().create_timer(SAFETY_SECONDS, true).timeout.connect(_on_safety_timeout.bind(id))

	await ui.transition.cover()
	if id != _change_id:
		return
	var packed: PackedScene = null
	if ResourceLoader.load_threaded_request(path) == OK:
		var started := Time.get_ticks_msec()
		while true:
			var progress: Array = []
			var status := ResourceLoader.load_threaded_get_status(path, progress)
			if status == ResourceLoader.THREAD_LOAD_LOADED:
				packed = ResourceLoader.load_threaded_get(path) as PackedScene
				break
			if status != ResourceLoader.THREAD_LOAD_IN_PROGRESS:
				break
			if _loading == null and Time.get_ticks_msec() - started >= LOADING_DELAY_MSEC:
				_show_loading()
			if _loading != null and _loading.has_method("set_progress") and not progress.is_empty():
				_loading.call("set_progress", float(progress[0]))
			await get_tree().process_frame
			if id != _change_id:
				return
	if packed == null:
		push_error("BevelUI.screens.change_scene: could not load \"%s\"." % path)
	else:
		clear()
		get_tree().paused = false
		_pause_active = false
		if get_tree().change_scene_to_packed(packed) != OK:
			push_error("BevelUI.screens.change_scene: could not switch to \"%s\"." % path)
			packed = null
		else:
			await get_tree().process_frame
			await get_tree().process_frame
			if id != _change_id:
				return
	_remove_loading()
	await ui.transition.uncover()
	if id != _change_id:
		return
	busy = false
	_change_id += 1
	if packed != null:
		scene_changed.emit(path)


# If something went wrong and the change never finished, free the input and the overlay.
func _on_safety_timeout(id: int) -> void:
	if not busy or id != _change_id:
		return
	push_error("BevelUI.screens.change_scene: timed out, input released.")
	_change_id += 1
	busy = false
	_remove_loading()
	ui.transition.reset()


func _show_loading() -> void:
	if not has_screen("loading"):
		return
	var packed := _load_scene(_scenes["loading"])
	if packed == null:
		return
	var control := packed.instantiate() as Control
	if control == null:
		return
	control.process_mode = Node.PROCESS_MODE_ALWAYS
	ui.loading_layer.add_child(control)
	_loading = control
	if control.has_method("set_progress"):
		control.call("set_progress", 0.0)


func _remove_loading() -> void:
	if _loading != null and is_instance_valid(_loading):
		_loading.queue_free()
	_loading = null


# ---------------------------------------------------------------- input

func _input(_event: InputEvent) -> void:
	if busy:
		get_viewport().set_input_as_handled()


func _unhandled_input(event: InputEvent) -> void:
	if busy:
		get_viewport().set_input_as_handled()
		return
	var current := top()
	var current_api := api(current)
	if current_api != null and current_api.has_method("handle_input") and current_api.call("handle_input", event) == true:
		get_viewport().set_input_as_handled()
		return
	if event.is_action_pressed(&"ui_cancel"):
		if current_api != null and current_api.get("closes_on_cancel") == true and current_api.has_method("cancel"):
			current_api.call("cancel")
			get_viewport().set_input_as_handled()
			return
	if InputMap.has_action(&"pause") and event.is_action_pressed(&"pause"):
		if not _stack.is_empty():
			if str(current.get_meta(NAME_META, "")) == "pause":
				pop()
				get_viewport().set_input_as_handled()
			elif current_api != null and current_api.get("allow_pause") == true and _can_auto_pause(false):
				push("pause")
				get_viewport().set_input_as_handled()
		elif _can_auto_pause():
			push("pause")
			get_viewport().set_input_as_handled()
		return
	for action in ui.config.screen_hotkeys:
		var action_name := StringName(str(action))
		if not InputMap.has_action(action_name) or not event.is_action_pressed(action_name):
			continue
		var wanted := str(ui.config.screen_hotkeys[action])
		if not _stack.is_empty():
			if str(current.get_meta(NAME_META, "")) == wanted:
				pop()
				get_viewport().set_input_as_handled()
				return
		elif has_screen(wanted) and _can_open_hotkey_screen():
			push(wanted)
			get_viewport().set_input_as_handled()
			return


func _can_auto_pause(nothing_pushed: bool = true) -> bool:
	if not ui.config.auto_pause or not has_screen("pause") or ui.transition.active:
		return false
	if nothing_pushed and _root_screen != null and is_instance_valid(_root_screen):
		return false
	var scene := get_tree().current_scene
	return scene == null or not scene.is_in_group("bevel_screen")


func _can_open_hotkey_screen() -> bool:
	if ui.transition.active:
		return false
	if _root_screen != null and is_instance_valid(_root_screen):
		return false
	var scene := get_tree().current_scene
	return scene == null or not scene.is_in_group("bevel_screen")


# ---------------------------------------------------------------- internals

func _load_scene(path: String) -> PackedScene:
	if not ResourceLoader.exists(path):
		push_error("BevelUI.screens: the scene \"%s\" does not exist." % path)
		return null
	var packed := load(path) as PackedScene
	if packed == null:
		push_error("BevelUI.screens: \"%s\" is not a scene." % path)
	return packed


# Closes the top pushed screen (no pause or focus handling: callers do that once at the end).
func _close_top() -> void:
	var screen: Control = _stack.pop_back()
	if is_instance_valid(screen) and screen.has_meta(KEEP_META):
		_thaw(screen)
	_frozen.erase(screen)
	_focus_return.erase(screen)
	_dispose(screen)
	var below := top()
	if below != null:
		_thaw(below)


func _dispose(screen: Control) -> void:
	if is_instance_valid(screen):
		var target := api(screen)
		if target != null and target.has_method("_bevel_close"):
			target.call("_bevel_close")
		screen_closed.emit(screen)
		if screen.has_meta(KEEP_META):
			# An existing node (an embedded menu): hidden and kept, never freed.
			screen.visible = false
			screen.remove_meta(KEEP_META)
			if screen.has_meta(MODE_META):
				screen.process_mode = int(screen.get_meta(MODE_META)) as Node.ProcessMode
				screen.remove_meta(MODE_META)
			return
		# Hidden now (this releases its focus and mouse), freed at the end of the frame so code that is still
		# running inside the screen (a button handler that called close) keeps working.
		screen.visible = false
		screen.queue_free()


func _update_pause() -> void:
	var wanted := false
	for screen in _stack:
		var target := api(screen)
		if target != null and target.get("pauses_game") == true:
			wanted = true
			break
	var tree := get_tree()
	if wanted and not _pause_active:
		_paused_before = tree.paused
		_pause_active = true
		tree.paused = true
	elif not wanted and _pause_active:
		_pause_active = false
		tree.paused = _paused_before


func _focus_default(screen: Control) -> void:
	var target := api(screen)
	if target != null and target.has_method("focus_default"):
		target.call("focus_default")


func _restore_focus(saved: Variant) -> void:
	if is_instance_valid(saved) and saved is Control:
		var control := saved as Control
		if control.is_inside_tree() and control.is_visible_in_tree() and control.focus_mode != Control.FOCUS_NONE \
				and not (control is BaseButton and (control as BaseButton).disabled):
			control.grab_focus()
			return
	if not ui.focus.using_mouse:
		ui.focus.refocus()


# While a screen is covered by another, its controls must not be reachable with the keyboard or pad.
func _freeze(screen: Control, opening: Control = null) -> void:
	if _frozen.has(screen):
		return
	var list: Array = []
	_collect_focusable(screen, list, opening)
	for entry in list:
		(entry[0] as Control).focus_mode = Control.FOCUS_NONE
	_frozen[screen] = list


func _thaw(screen: Control) -> void:
	if not _frozen.has(screen):
		return
	for entry in _frozen[screen]:
		if is_instance_valid(entry[0]):
			(entry[0] as Control).focus_mode = entry[1]
	_frozen.erase(screen)


# Skips the screen being opened and other screens nested inside (adopted sub-menus): they handle their own focus.
func _collect_focusable(node: Node, out: Array, opening: Control = null) -> void:
	for child in node.get_children(true):
		if child == opening or child.has_meta(HELPER_META) or child.is_in_group(&"bevel_screen"):
			continue
		var control := child as Control
		if control != null and control.focus_mode != Control.FOCUS_NONE:
			out.append([control, control.focus_mode])
		_collect_focusable(child, out, opening)
