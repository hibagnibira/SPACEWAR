@tool
class_name BevelScreen
extends Control
## Base class of every Bevelsmith UI screen. Opened by BevelUI.screens (pushed) or used as a scene's root.

signal opened
signal closed

@export var pauses_game: bool = true
@export var closes_on_cancel: bool = true
## When this is the top pushed screen, the pause action opens the pause menu over it.
@export var allow_pause: bool = false
@export var default_focus: Control

var screen_name: String = ""
var options: Dictionary = {}


func _init() -> void:
	add_to_group("bevel_screen")


func _ready() -> void:
	if Engine.is_editor_hint():
		return
	process_mode = Node.PROCESS_MODE_ALWAYS
	BevelUI.focus.attach(self)
	BevelUI.settings.setting_changed.connect(_on_text_size_setting)
	_register_root_deferred.call_deferred()


func _register_root_deferred() -> void:
	if not is_inside_tree() or Engine.is_editor_hint():
		return
	if get_tree().current_scene != self or screen_name != "":
		return
	if BevelUI.screens.top() == self and BevelUI.screens.stack().has(self):
		return
	BevelUI.screens.set_root_screen(self)
	_on_open({})
	opened.emit()
	if not BevelUI.focus.using_mouse and BevelUI.screens.top() == self:
		focus_default()


func _on_text_size_setting(key: String, _value: Variant) -> void:
	if key == "gameplay/text_size":
		_on_text_size_changed()


## The player switched gameplay/text_size while this screen exists: screens with reading text re-lay out.
func _on_text_size_changed() -> void:
	pass


func _bevel_open(p_name: String, opts: Dictionary) -> void:
	screen_name = p_name
	options = opts
	_on_open(opts)
	opened.emit()


func _bevel_close() -> void:
	_on_close()
	closed.emit()


func _on_open(_opts: Dictionary) -> void:
	pass


func _on_close() -> void:
	pass


func handle_input(event: InputEvent) -> bool:
	var tabs := get_node_or_null("%Tabs") as TabContainer
	if tabs == null or not event.is_pressed() or event.is_echo():
		return false
	var dir := 0
	if event.is_action_pressed(&"ui_prev_tab"):
		dir = -1
	elif event.is_action_pressed(&"ui_next_tab"):
		dir = 1
	if dir == 0:
		return false
	var count := tabs.get_tab_count()
	var index := tabs.current_tab
	for i in count:
		index = posmod(index + dir, count)
		if not tabs.is_tab_hidden(index) and not tabs.is_tab_disabled(index):
			break
	if index != tabs.current_tab:
		tabs.current_tab = index
		_on_tab_switched(index)
	return true


func _on_tab_switched(_index: int) -> void:
	pass


func cancel() -> void:
	close()


func close() -> void:
	if Engine.is_editor_hint():
		return
	if BevelUI.screens.stack().has(self):
		BevelUI.screens.close(self)


func focus_default() -> void:
	if default_focus != null and _can_focus(default_focus):
		default_focus.grab_focus()
		return
	var c := first_focusable()
	if c != null:
		c.grab_focus()


func first_focusable() -> Control:
	return _find_focusable(self)


func _can_focus(c: Control) -> bool:
	if c.focus_mode != Control.FOCUS_ALL or not c.is_visible_in_tree():
		return false
	if c is BaseButton and (c as BaseButton).disabled:
		return false
	return true


func _find_focusable(node: Node) -> Control:
	for child in node.get_children():
		var c := child as Control
		if c == null:
			var deeper := _find_focusable(child)
			if deeper != null:
				return deeper
			continue
		if not c.visible:
			continue
		if _can_focus(c):
			return c
		var found := _find_focusable(c)
		if found != null:
			return found
	return null


## Helpers shared by the screen scripts.
func _node(unique_name: String) -> Node:
	return get_node_or_null("%" + unique_name)


func _set_label_text(unique_name: String, text: String) -> void:
	var l := get_node_or_null("%" + unique_name) as Label
	if l != null:
		l.text = text
