extends Node

# Keeps keyboard/gamepad focus and mouse use apart: in mouse mode the focus frame is hidden (buttons lose focus on
# mouse movement); the first key or pad press brings it back on the screen's default control.

signal mode_changed(using_mouse: bool)

const WRAP_V_META := &"_bv_wrap_v"
const WRAP_H_META := &"_bv_wrap_h"
const HOOK_META := &"_bv_mouse_hook"
const NAV_ACTIONS: Array[StringName] = [&"ui_up", &"ui_down", &"ui_left", &"ui_right", &"ui_accept"]

var using_mouse: bool = false
var follows_mouse: bool = false:
	set(value):
		follows_mouse = value
		_update_node_hook()
var ui


func setup(ui_node: Node) -> void:
	ui = ui_node
	process_mode = Node.PROCESS_MODE_ALWAYS
	follows_mouse = ui.config.focus_follows_mouse


func _ready() -> void:
	get_viewport().gui_focus_changed.connect(_on_gui_focus_changed)


func _on_gui_focus_changed(control: Control) -> void:
	reveal_soon(control)


func _update_node_hook() -> void:
	if not is_inside_tree():
		return
	var tree := get_tree()
	var hooked := tree.node_added.is_connected(_on_node_added)
	if follows_mouse and not hooked:
		tree.node_added.connect(_on_node_added)
	elif not follows_mouse and hooked:
		tree.node_added.disconnect(_on_node_added)


# With focus-follows-mouse on, buttons that screens add later (settings rows, ...) are hooked as they appear.
func _on_node_added(node: Node) -> void:
	if not (node is BaseButton or node is Range):
		return
	var parent := node.get_parent()
	while parent != null:
		if parent.is_in_group("bevel_screen"):
			_hook(node as Control)
			return
		parent = parent.get_parent()


func _input(event: InputEvent) -> void:
	# While the input module captures a key for rebinding it must see the event untouched.
	if ui != null and ui.input != null and ui.input.capturing:
		return
	if event is InputEventMouseMotion or (event is InputEventMouseButton and event.pressed):
		_set_mode(true)
		if not follows_mouse:
			var held := get_viewport().gui_get_focus_owner()
			if held is BaseButton or held is Range:
				held.release_focus()
	elif _is_key_or_pad_press(event):
		_set_mode(false)
		var current := get_viewport().gui_get_focus_owner()
		if current == null or not current.is_visible_in_tree() or _outside_top(current):
			refocus()
			var now := get_viewport().gui_get_focus_owner()
			if now != null and _is_nav_press(event):
				# The first press only shows the focus; it must not also move it.
				get_viewport().set_input_as_handled()


# True when a screen is open and the focus is somewhere else (a text field in the game kept it while the mouse was
# used): the next key or pad press must go to the screen, not behind it.
func _outside_top(current: Control) -> bool:
	if ui == null or ui.screens == null:
		return false
	var top: Control = ui.screens.top()
	return top != null and current != top and not top.is_ancestor_of(current)


# Focus that keys and pads can use: visible, focusable, not a disabled button.
func _usable(c: Control) -> bool:
	if c == null or not c.is_visible_in_tree() or c.focus_mode == Control.FOCUS_NONE:
		return false
	return not (c is BaseButton and (c as BaseButton).disabled)


func _is_key_or_pad_press(event: InputEvent) -> bool:
	if event is InputEventKey:
		return event.pressed and not event.echo
	if event is InputEventJoypadButton:
		return event.pressed
	if event is InputEventJoypadMotion:
		return absf(event.axis_value) >= 0.5
	return false


func _is_nav_press(event: InputEvent) -> bool:
	for action in NAV_ACTIONS:
		if event.is_action_pressed(action):
			return true
	return false


func _set_mode(mouse: bool) -> void:
	if using_mouse == mouse:
		return
	using_mouse = mouse
	mode_changed.emit(using_mouse)


## Focuses the top screen's default control unless a visible control inside it already has focus.
func refocus() -> void:
	var top: Control = ui.screens.top()
	if top == null:
		return
	var current := get_viewport().gui_get_focus_owner()
	if _usable(current) and (current == top or top.is_ancestor_of(current)):
		return
	var top_api: Object = ui.screens.api(top)
	if top_api != null and top_api.has_method("focus_default"):
		top_api.call("focus_default")


## Up from the first control goes to the last, down from the last goes to the first.
## Only the vertical neighbours are touched. The other axis is left to Godot: with nothing focusable to the
## left/right of a menu column the focus stays where it is, and screens underneath a pushed screen are made
## unfocusable by the screen stack, so nothing can escape.
func wrap_vertical(controls: Array) -> void:
	_wrap(controls, true)


## Left from the first control goes to the last, right from the last goes to the first.
func wrap_horizontal(controls: Array) -> void:
	_wrap(controls, false)


func _wrap(controls: Array, vertical: bool) -> void:
	var meta := WRAP_V_META if vertical else WRAP_H_META
	var usable: Array[Control] = []
	for item in controls:
		var control := item as Control
		if control == null or not is_instance_valid(control):
			continue
		# Undo an earlier wrap (a control that is no longer first or last must navigate normally again).
		if control.has_meta(meta):
			control.remove_meta(meta)
			if vertical:
				control.focus_neighbor_top = NodePath()
				control.focus_neighbor_bottom = NodePath()
			else:
				control.focus_neighbor_left = NodePath()
				control.focus_neighbor_right = NodePath()
		if control.visible and control.is_inside_tree() and control.focus_mode != Control.FOCUS_NONE:
			if control is BaseButton and (control as BaseButton).disabled:
				continue
			usable.append(control)
	# One control alone would point at itself and trap the focus there (Back or tabs out of reach).
	if usable.size() < 2:
		return
	var first := usable[0]
	var last := usable[usable.size() - 1]
	first.set_meta(meta, true)
	last.set_meta(meta, true)
	if vertical:
		first.focus_neighbor_top = first.get_path_to(last)
		last.focus_neighbor_bottom = last.get_path_to(first)
	else:
		first.focus_neighbor_left = first.get_path_to(last)
		last.focus_neighbor_right = last.get_path_to(first)


## How far the focus frame reaches outside a control, per side (left, top, right, bottom), for the control types a
## screen's rows use: the theme's focus boxes draw outside the control (expand margins). A list that clips (a scroll
## area) keeps this much room around its rows so the frame is never cut.
func ring_room(around: Control) -> Array[float]:
	var room: Array[float] = [0.0, 0.0, 0.0, 0.0]
	for type in [&"Button", &"OptionButton", &"CheckButton", &"CheckBox", &"HSlider", &"LineEdit"]:
		var box := around.get_theme_stylebox(&"focus", type)
		if box == null:
			continue
		var sides: Array = [box.get("expand_margin_left"), box.get("expand_margin_top"), box.get("expand_margin_right"), box.get("expand_margin_bottom")]
		for i in 4:
			if sides[i] != null:
				room[i] = maxf(room[i], ceilf(float(sides[i])))
	return room


## A scroll area that follows focus scrolls just far enough to show the focused control itself, which leaves its focus
## frame cut at the top or bottom edge. This scrolls the area around `control` so the whole frame shows (when the area is
## tall enough). Runs at the end of this frame and again after the next layout pass (a screen that is still fitting
## itself changes its scroll areas' sizes).
## (Untyped: the control may be freed before the deferred call or the next frame.)
func reveal_soon(control: Variant) -> void:
	reveal.call_deferred(control)
	if is_inside_tree():
		await get_tree().process_frame
		reveal(control)


func reveal(target: Variant) -> void:
	if not is_instance_valid(target) or not (target is Control):
		return
	var control := target as Control
	if not control.is_inside_tree() or not control.has_focus():
		return
	var sc: ScrollContainer = null
	var p := control.get_parent()
	while p != null and not (p is Viewport):
		if p is ScrollContainer:
			sc = p
			break
		p = p.get_parent()
	if sc == null or not sc.follow_focus:
		return
	var content: Control = null
	for c in sc.get_children():
		if c is Control and not (c is ScrollBar):
			content = c
			break
	if content == null:
		return
	var room := ring_room(control)
	var top := control.global_position.y - room[1] - content.global_position.y
	var bottom := control.global_position.y + control.size.y + room[3] - content.global_position.y
	var view := sc.size.y
	var panel := sc.get_theme_stylebox(&"panel")
	if panel != null:
		view -= panel.get_margin(SIDE_TOP) + panel.get_margin(SIDE_BOTTOM)
	var bar := sc.get_h_scroll_bar()
	if bar != null and bar.visible:
		view -= bar.size.y
	var v := float(sc.scroll_vertical)
	if bottom > v + view:
		v = bottom - view
	if top < v:
		v = top
	var want := int(maxf(0.0, floorf(v)))
	if want != sc.scroll_vertical:
		sc.scroll_vertical = want


## Sets a MarginContainer's margins (inside a scroll area, around its rows) to ring_room().
func keep_ring_room(margin: MarginContainer) -> void:
	var room := ring_room(margin)
	var names := ["margin_left", "margin_top", "margin_right", "margin_bottom"]
	for i in 4:
		margin.add_theme_constant_override(names[i], int(room[i]))


## Focus follows the mouse for this screen's buttons and sliders (when the option is on). Safe to call again.
func attach(screen: Control) -> void:
	_attach_below(screen)


func _attach_below(node: Node) -> void:
	for child in node.get_children(true):
		if child is BaseButton or child is Range:
			_hook(child as Control)
		_attach_below(child)


func _hook(control: Control) -> void:
	if control.has_meta(HOOK_META):
		return
	control.set_meta(HOOK_META, true)
	control.mouse_entered.connect(_on_mouse_entered.bind(control))


func _on_mouse_entered(control: Control) -> void:
	# Controls also get mouse_entered when they appear or scroll under a cursor that isn't moving.
	if not follows_mouse or not using_mouse or not is_instance_valid(control):
		return
	if control.focus_mode == Control.FOCUS_NONE:
		return
	if control is BaseButton and (control as BaseButton).disabled:
		return
	control.grab_focus()
