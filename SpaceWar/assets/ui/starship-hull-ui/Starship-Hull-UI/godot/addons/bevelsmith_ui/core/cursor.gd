extends Node

# The kit's mouse cursors, scaled by the integer factor between the window and the game's viewport so they match
# the size of the game's pixels. Does nothing headless or when the config has no cursor textures.

var enabled: bool = true
var ui
var _applied: bool = false
var _factor: int = 0
var _hover: Texture2D
var _pressed: Texture2D
var _hover_spot: Vector2 = Vector2.ZERO
var _pressed_spot: Vector2 = Vector2.ZERO


func setup(ui_node: Node) -> void:
	ui = ui_node
	process_mode = Node.PROCESS_MODE_ALWAYS
	enabled = ui.config.use_kit_cursors
	set_process_input(false)
	if DisplayServer.get_name() == "headless":
		return
	get_window().size_changed.connect(apply)
	apply()


func set_enabled(on: bool) -> void:
	enabled = on
	if on:
		apply()
	else:
		_reset()


func apply() -> void:
	if ui == null or not enabled or DisplayServer.get_name() == "headless":
		return
	var config = ui.config
	if config.cursor_normal == null:
		return
	var viewport_height: float = maxf(1.0, get_viewport().get_visible_rect().size.y)
	var factor: int = maxi(1, int(float(get_window().size.y) / viewport_height))
	# Godot rejects custom cursors bigger than 256x256 (and prints an error on every click).
	for tex in [config.cursor_normal, config.cursor_hover, config.cursor_pressed]:
		if tex != null:
			var biggest := maxi((tex as Texture2D).get_width(), (tex as Texture2D).get_height())
			@warning_ignore("integer_division")
			factor = clampi(factor, 1, maxi(1, 256 / maxi(1, biggest)))
	if _applied and factor == _factor:
		return
	_factor = factor
	_applied = true
	var normal := _scaled(config.cursor_normal, factor)
	if normal != null:
		Input.set_custom_mouse_cursor(normal, Input.CURSOR_ARROW, config.cursor_normal_hotspot * factor)
	_hover = _scaled(config.cursor_hover, factor)
	_pressed = _scaled(config.cursor_pressed, factor)
	_hover_spot = config.cursor_hover_hotspot * factor
	_pressed_spot = config.cursor_pressed_hotspot * factor
	if _hover != null:
		Input.set_custom_mouse_cursor(_hover, Input.CURSOR_POINTING_HAND, _hover_spot)
	set_process_input(_hover != null and _pressed != null)


# Swap to the "pressed" cursor while the left button is held (buttons use the pointing-hand cursor shape).
func _input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT:
		if event.pressed:
			Input.set_custom_mouse_cursor(_pressed, Input.CURSOR_POINTING_HAND, _pressed_spot)
		else:
			Input.set_custom_mouse_cursor(_hover, Input.CURSOR_POINTING_HAND, _hover_spot)


func _scaled(texture: Texture2D, factor: int) -> Texture2D:
	if texture == null:
		return null
	var image := texture.get_image()
	if image == null:
		return null
	if image.is_compressed():
		image.decompress()
	image.resize(image.get_width() * factor, image.get_height() * factor, Image.INTERPOLATE_NEAREST)
	return ImageTexture.create_from_image(image)


func _reset() -> void:
	if not _applied:
		return
	_applied = false
	_factor = 0
	_hover = null
	_pressed = null
	set_process_input(false)
	Input.set_custom_mouse_cursor(null, Input.CURSOR_ARROW)
	Input.set_custom_mouse_cursor(null, Input.CURSOR_POINTING_HAND)


# Give the cursor textures back before the engine shuts down (avoids "leaked at exit" warnings).
func _exit_tree() -> void:
	_reset()
