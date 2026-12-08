extends ColorRect

# Full-screen cover used when changing scenes. Idle: invisible and ignores the mouse. While covering (or
# covered) it blocks the mouse. `active` is true from the start of cover() until uncover() has finished.

enum Style { NONE, FADE, SLIDE, DITHER }

const DitherShader := preload("res://addons/bevelsmith_ui/core/dither.gdshader")

signal _completed

var active: bool = false
var ui
var _tween: Tween
var _material: ShaderMaterial


func setup(ui_node: Node) -> void:
	ui = ui_node
	process_mode = Node.PROCESS_MODE_ALWAYS
	_material = ShaderMaterial.new()
	_material.shader = DitherShader
	_set_idle()


func cover(style: int = -1, duration: float = -1.0) -> void:
	await _run(true, style, duration)


func uncover(style: int = -1, duration: float = -1.0) -> void:
	await _run(false, style, duration)


## Drops the overlay at once (used by the scene-change safety net). Anything awaiting cover/uncover continues.
func reset() -> void:
	_kill()
	_set_idle()


func _run(covering: bool, style: int, duration: float) -> void:
	if style < 0:
		style = ui.config.transition_style
	if duration < 0.0:
		duration = ui.config.transition_duration
	_kill()
	if not covering and not active:
		return
	if style == Style.NONE or duration <= 0.0:
		if covering:
			_set_covered(Style.NONE)
		else:
			_set_idle()
		return
	_set_covered(style)
	_tween = create_tween()
	_tween.set_pause_mode(Tween.TWEEN_PAUSE_PROCESS)
	_tween.set_trans(Tween.TRANS_LINEAR)
	var width: float = get_viewport_rect().size.x
	match style:
		Style.FADE:
			modulate.a = 0.0 if covering else 1.0
			_tween.tween_property(self, "modulate:a", 1.0 if covering else 0.0, duration)
		Style.SLIDE:
			position.x = -width if covering else 0.0
			_tween.tween_property(self, "position:x", 0.0 if covering else width, duration)
		_:
			_material.set_shader_parameter("progress", 0.0 if covering else 1.0)
			_tween.tween_property(_material, "shader_parameter/progress", 1.0 if covering else 0.0, duration)
	_tween.finished.connect(_on_tween_finished.bind(covering))
	await _completed


func _on_tween_finished(covering: bool) -> void:
	_tween = null
	if covering:
		_set_covered(Style.NONE)
	else:
		_set_idle()
	_completed.emit()


func _kill() -> void:
	if _tween != null:
		_tween.kill()
		_tween = null
	# Release anything still waiting on a run that was cut short.
	_completed.emit()


func _fill_screen() -> void:
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)


func _set_idle() -> void:
	active = false
	visible = false
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	modulate = Color.WHITE
	material = null
	_fill_screen()


# Fully covering the screen. `style` only picks the look: NONE means "reuse the look already set up".
func _set_covered(style: int) -> void:
	active = true
	visible = true
	mouse_filter = Control.MOUSE_FILTER_STOP
	_fill_screen()
	modulate = Color.WHITE
	if style == Style.NONE:
		# Final covered state: everything opaque, in whichever look is active.
		if material == _material:
			_material.set_shader_parameter("progress", 1.0)
		else:
			color = ui.config.transition_color
		return
	if style == Style.DITHER:
		color = Color.WHITE
		_material.set_shader_parameter("color", ui.config.transition_color)
		_material.set_shader_parameter("pixel_size", float(maxi(1, ui.config.scale)))
		material = _material
	else:
		color = ui.config.transition_color
		material = null
