@tool
extends "res://addons/bevelsmith_ui/screens/bevel_screen.gd"
## Auto-scrolling credits. Reads a plain text file; hold the accept key to scroll 4x faster.

@export_file("*.txt") var credits_file: String = "res://ui/credits.txt":
	set(v):
		credits_file = v
		_load_text()
@export var show_bevelsmith_credit: bool = true:
	set(v):
		show_bevelsmith_credit = v
		_apply_credit()
## Kit pixels per second.
@export var scroll_speed: float = 12.0

var _pos: float = 0.0


func _ready() -> void:
	_load_text()
	_apply_credit()
	_update_spacers()
	set_process(not Engine.is_editor_hint())
	if Engine.is_editor_hint():
		return
	super._ready()
	var back := get_node_or_null("%Back") as Button
	if back != null:
		back.pressed.connect(close)
		# Holding Accept scrolls faster; a focused Back would be pressed when it's let go. Cancel closes the credits.
		back.focus_mode = Control.FOCUS_NONE
	get_viewport().size_changed.connect(_update_spacers)
	# The scrolling text holds the focus instead (so keys and pads stay on this screen), with no visible frame.
	var scroll := get_node_or_null("%Scroll") as ScrollContainer
	if scroll != null:
		scroll.focus_mode = Control.FOCUS_ALL
		scroll.add_theme_stylebox_override("focus", StyleBoxEmpty.new())
	default_focus = scroll


func _on_open(_opts: Dictionary) -> void:
	_pos = 0.0
	var scroll := get_node_or_null("%Scroll") as ScrollContainer
	if scroll != null:
		scroll.scroll_vertical = 0
	_update_spacers()


func _load_text() -> void:
	if not is_node_ready():
		return
	_set_label_text("Title", tr("Credits"))
	var t := get_node_or_null("%Text") as Label
	if t == null:
		return
	var content := ""
	if credits_file != "" and FileAccess.file_exists(credits_file):
		content = FileAccess.get_file_as_string(credits_file).replace("\r", "").strip_edges()
	t.text = content
	t.visible = content != ""
	_apply_text_size()


# Large text: the credits body is reading text (the title, the Back button and the credit line keep their size).
func _apply_text_size() -> void:
	var t := get_node_or_null("%Text") as Label
	if t != null and not Engine.is_editor_hint():
		BevelUI.scale_text(t, ["font_size"], BevelUI.text_scale())


func _on_text_size_changed() -> void:
	_apply_text_size()


func _apply_credit() -> void:
	if not is_node_ready():
		return
	var l := get_node_or_null("%BevelsmithCredit") as Label
	if l != null:
		l.text = tr("UI made with Bevelsmith")
		l.visible = show_bevelsmith_credit


func _update_spacers() -> void:
	if not is_node_ready():
		return
	var h := get_viewport_rect().size.y
	for n in ["TopSpacer", "BottomSpacer"]:
		var c := get_node_or_null("%" + n) as Control
		if c != null:
			c.custom_minimum_size.y = h


func _process(delta: float) -> void:
	if Engine.is_editor_hint() or not is_visible_in_tree():
		return
	var scroll := get_node_or_null("%Scroll") as ScrollContainer
	if scroll == null:
		return
	var bar := scroll.get_v_scroll_bar()
	var max_v := bar.max_value - bar.page
	if max_v <= 0.0:
		return
	var speed := scroll_speed * BevelUI.px(1.0)
	if Input.is_action_pressed(&"ui_accept"):
		speed *= 4.0
	_pos += speed * delta
	if _pos >= max_v:
		_pos = 0.0
	scroll.scroll_vertical = int(_pos)
