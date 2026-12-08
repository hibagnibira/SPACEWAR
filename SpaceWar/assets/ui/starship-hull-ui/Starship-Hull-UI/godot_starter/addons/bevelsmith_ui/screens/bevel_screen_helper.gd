@tool
class_name BevelScreenHelper
extends Node
## Add this as a child of your own menu's root Control to make that menu a Bevelsmith screen: Esc / B goes back,
## a keyboard or pad gets focus on its first control, focus wraps, and it can pause the game. Your menu's own script
## is not changed. Contract: godot-ui/ARCHITECTURE.md, "Phase 5b".

signal opened
signal closed
## Cancel (Esc / B) was pressed while this screen was on top.
signal cancelled

## Off by default: existing menus usually pause the game themselves.
@export var pauses_game: bool = false
@export var closes_on_cancel: bool = true
## When this is the top pushed screen, the pause action opens the pause menu over it.
@export var allow_pause: bool = false
## The control a keyboard or pad focuses first. Empty: the first focusable control.
@export var default_focus: Control
## Cancel presses this button instead of closing the menu (so your own Back / Resume code runs).
@export var back_button: BaseButton
## Up from the first button goes to the last (and back) in each button column or row.
@export var wrap_focus: bool = true
## For menus inside another scene: showing the menu opens it as a screen, hiding it closes it.
@export var follow_visibility: bool = true

var screen_name: String = ""
var options: Dictionary = {}


const HELPER_META := &"_bv_screen_helper"
const GROUP := &"bevel_screen"

var _parent: Control
var _sync_pending: bool = false


func _ready() -> void:
	if Engine.is_editor_hint():
		return
	var ui := _ui()
	if ui == null:
		return
	_parent = get_parent() as Control
	if _parent == null:
		push_error("BevelScreenHelper: the parent of \"%s\" must be a Control." % name)
		return
	_parent.set_meta(HELPER_META, self)
	_parent.add_to_group(GROUP)
	_parent.process_mode = Node.PROCESS_MODE_ALWAYS
	ui.focus.attach(_parent)
	_decide.call_deferred()


func _exit_tree() -> void:
	if Engine.is_editor_hint() or _parent == null:
		return
	var parent := _parent
	_parent = null
	if not is_instance_valid(parent):
		return
	if parent.has_meta(HELPER_META) and parent.get_meta(HELPER_META) == self:
		var ui := _ui()
		if ui != null and ui.screens.stack().has(parent):
			ui.screens.close(parent)
		parent.remove_meta(HELPER_META)
		parent.remove_from_group(GROUP)
	if parent.visibility_changed.is_connected(_on_parent_visibility):
		parent.visibility_changed.disconnect(_on_parent_visibility)


func _ui() -> Node:
	if not is_inside_tree():
		return null
	return get_node_or_null("/root/BevelUI")


# Deferred: decides what the parent is (pushed scene, current scene root, or embedded in another scene).
func _decide() -> void:
	var ui := _ui()
	if ui == null or _parent == null or not is_instance_valid(_parent) or not _parent.is_inside_tree():
		return
	if ui.screens.stack().has(_parent):
		return
	if get_tree().current_scene == _parent:
		ui.screens.set_root_screen(_parent)
		_bevel_open("", {})
		if not ui.focus.using_mouse and ui.screens.top() == _parent:
			focus_default()
		return
	if follow_visibility:
		if not _parent.visibility_changed.is_connected(_on_parent_visibility):
			_parent.visibility_changed.connect(_on_parent_visibility)
		_sync_visibility()


# Showing: while the parent's visibility_changed runs, Godot still counts its children as hidden (they're updated
# after the signal), so nothing inside could take focus yet: it's answered at the end of the frame. Hiding closes at
# once: a game that hides its menu and opens Options (a screen) in the same click must not see Options closed with
# the menu at the end of the frame.
func _on_parent_visibility() -> void:
	if _parent != null and is_instance_valid(_parent) and not _parent.is_visible_in_tree():
		_sync_visibility()
		return
	if _sync_pending:
		return
	_sync_pending = true
	_sync_visibility.call_deferred()


func _sync_visibility() -> void:
	_sync_pending = false
	var ui := _ui()
	if ui == null or _parent == null or not is_instance_valid(_parent):
		return
	# KEEP_META is set by the stack while it opens the menu: that visible = true is not ours to answer.
	if _parent.has_meta(ui.screens.KEEP_META) and not ui.screens.stack().has(_parent):
		return
	var on_stack: bool = ui.screens.stack().has(_parent)
	if _parent.is_visible_in_tree():
		if not on_stack:
			ui.screens.push_existing(_parent)
	elif on_stack:
		ui.screens.close(_parent)


## The menu this helper serves (its parent), or null if the parent isn't a Control.
func screen() -> Control:
	return get_parent() as Control


func _bevel_open(p_name: String, opts: Dictionary) -> void:
	screen_name = p_name
	options = opts
	if wrap_focus and screen() != null:
		var ui := _ui()
		if ui != null:
			_wrap_boxes(screen(), ui)
	opened.emit()


func _bevel_close() -> void:
	closed.emit()


func _wrap_boxes(node: Node, ui: Node) -> void:
	for child in node.get_children():
		if child is VBoxContainer or child is HBoxContainer:
			var vertical := child is VBoxContainer
			var list: Array = []
			for item in child.get_children():
				var c := item as Control
				if c != null and c.visible and _can_focus(c):
					list.append(c)
			if list.size() >= 2:
				var first: Control = list[0]
				var last: Control = list[list.size() - 1]
				if vertical and _free_axis(first, last, true):
					ui.focus.wrap_vertical(list)
				elif not vertical and _free_axis(first, last, false):
					ui.focus.wrap_horizontal(list)
		_wrap_boxes(child, ui)


# True when neither end has an explicit focus neighbour of its own (ones we set on an earlier open don't count).
func _free_axis(first: Control, last: Control, vertical: bool) -> bool:
	var meta := &"_bv_wrap_v" if vertical else &"_bv_wrap_h"
	var a := first.focus_neighbor_top if vertical else first.focus_neighbor_left
	var b := last.focus_neighbor_bottom if vertical else last.focus_neighbor_right
	return (a.is_empty() or first.has_meta(meta)) and (b.is_empty() or last.has_meta(meta))


func handle_input(event: InputEvent) -> bool:
	var parent := screen()
	if parent == null:
		return false
	var tabs := _first_tabs(parent)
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
	return true


func _first_tabs(node: Node) -> TabContainer:
	for child in node.get_children():
		var c := child as Control
		if child is TabContainer and c.is_visible_in_tree():
			return child
		var deeper := _first_tabs(child)
		if deeper != null:
			return deeper
	return null


func cancel() -> void:
	cancelled.emit()
	if back_button != null and is_instance_valid(back_button) and back_button.is_visible_in_tree() \
			and not back_button.disabled:
		back_button.pressed.emit()
		return
	if closes_on_cancel:
		close()


func close() -> void:
	if Engine.is_editor_hint():
		return
	var ui := _ui()
	var parent := screen()
	if ui != null and parent != null and ui.screens.stack().has(parent):
		ui.screens.close(parent)


func focus_default() -> void:
	if default_focus != null and is_instance_valid(default_focus) and _can_focus(default_focus):
		default_focus.grab_focus()
		return
	var c := first_focusable()
	if c != null:
		c.grab_focus()


func first_focusable() -> Control:
	var parent := screen()
	return _find_focusable(parent) if parent != null else null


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
