extends Control

# Short messages stacked at the bottom centre of the screen. Never takes focus or mouse input.

const MAX_VISIBLE := 3
const FADE_IN := 0.15
const FADE_OUT := 0.3

var ui
var _box: VBoxContainer


func setup(ui_node: Node) -> void:
	ui = ui_node
	process_mode = Node.PROCESS_MODE_ALWAYS
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_box = VBoxContainer.new()
	_box.name = "Stack"
	_box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_box.alignment = BoxContainer.ALIGNMENT_END
	_box.add_theme_constant_override("separation", int(ui.px(4)))
	_box.anchor_left = 0.5
	_box.anchor_right = 0.5
	_box.anchor_top = 1.0
	_box.anchor_bottom = 1.0
	_box.offset_left = 0.0
	_box.offset_right = 0.0
	_box.offset_top = 0.0
	_box.offset_bottom = -ui.px(8)
	_box.grow_horizontal = Control.GROW_DIRECTION_BOTH
	_box.grow_vertical = Control.GROW_DIRECTION_BEGIN
	add_child(_box)


func show_toast(text: String, seconds: float) -> void:
	if _box == null:
		return
	while _box.get_child_count() >= MAX_VISIBLE:
		var oldest := _box.get_child(0)
		_box.remove_child(oldest)
		oldest.queue_free()
	var panel := PanelContainer.new()
	panel.theme_type_variation = &"ToastPanel"
	panel.mouse_filter = Control.MOUSE_FILTER_IGNORE
	panel.focus_mode = Control.FOCUS_NONE
	panel.process_mode = Node.PROCESS_MODE_ALWAYS
	panel.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	var label := Label.new()
	label.text = text
	label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	label.focus_mode = Control.FOCUS_NONE
	panel.add_child(label)
	panel.modulate.a = 0.0
	_box.add_child(panel)
	_fit(panel, label)
	var tween := panel.create_tween()
	tween.set_pause_mode(Tween.TWEEN_PAUSE_PROCESS)
	tween.tween_property(panel, "modulate:a", 1.0, FADE_IN)
	tween.tween_interval(maxf(0.0, seconds))
	tween.tween_property(panel, "modulate:a", 0.0, FADE_OUT)
	tween.tween_callback(panel.queue_free)


# The message wrapped to the screen's width (a long one must not run off the sides, at Normal text too), at 2x with
# Large text, and the oldest toasts dropped while the stack is taller than the screen.
func _fit(panel: PanelContainer, label: Label) -> void:
	if ui.text_scale() > 1:
		ui.scale_text(label, ["font_size"], 2)
	var vp := get_viewport_rect().size
	var pad := panel.get_theme_stylebox("panel").get_minimum_size().x if panel.has_theme_stylebox("panel") else 0.0
	var room := maxf(ui.px(16), vp.x - 2.0 * ui.px(8) - pad)
	var font := label.get_theme_font("font")
	var natural := font.get_string_size(label.text, HORIZONTAL_ALIGNMENT_LEFT, -1, label.get_theme_font_size("font_size")).x
	if natural > room:
		label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		# A wrapped Label reports its height for the width it was last laid out at: size it to the wrapped width first
		# (its height then includes the line spacing) and keep that height until the layout runs.
		label.custom_minimum_size.x = room
		label.size.x = room
		label.custom_minimum_size.y = label.get_minimum_size().y
	while _box.get_child_count() > 1 and _box.get_combined_minimum_size().y > vp.y - ui.px(16):
		var oldest := _box.get_child(0)
		_box.remove_child(oldest)
		oldest.queue_free()
	# One toast taller than the screen: cut its text to the lines that fit, with "..." at the end of the last one.
	if _box.get_combined_minimum_size().y > vp.y - ui.px(16) and label.autowrap_mode != TextServer.AUTOWRAP_OFF:
		label.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		for n in range(label.get_line_count() - 1, 0, -1):
			label.max_lines_visible = n
			label.custom_minimum_size.y = 0.0
			label.custom_minimum_size.y = label.get_minimum_size().y
			if _box.get_combined_minimum_size().y <= vp.y - ui.px(16):
				break
