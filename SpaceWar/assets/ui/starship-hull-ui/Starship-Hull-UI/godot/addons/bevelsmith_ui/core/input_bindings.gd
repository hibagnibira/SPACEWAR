extends Node
## BevelUI.input: rebindable actions (keyboard + gamepad columns), saved through BevelUI.settings.
## See godot-ui/ARCHITECTURE.md for the contract.
## The blocks between the "bevelsmith:full" marker lines are key rebinding: the lite addon of the UI packs and the
## demo kits ships without them (src/export/godot-ui/index.ts stripFullOnly).

signal bindings_changed
## The player switched between keyboard/mouse and a gamepad (pad = true for the gamepad). Prompts listen to this.
signal device_changed(pad: bool)

const ADDON_DEFAULTS: Dictionary = {
	"ui_prev_tab": ["key:Q", "key:PageUp", "joy_button:9"],
	"ui_next_tab": ["key:E", "key:PageDown", "joy_button:10"],
	"hotbar_prev": ["mouse:4", "joy_button:9"],
	"hotbar_next": ["mouse:5", "joy_button:10"],
	"hotbar_use": ["key:Q", "joy_button:1"],
	"pause": ["key:Escape", "joy_button:6"],
}

const PAD_BUTTONS: Dictionary = {
	"xbox": ["A", "B", "X", "Y", "Back", "Guide", "Start", "LS", "RS", "LB", "RB", "Up", "Down", "Left", "Right"],
	"playstation": ["Cross", "Circle", "Square", "Triangle", "Share", "PS", "Options", "L3", "R3", "L1", "R1", "Up", "Down", "Left", "Right"],
	"nintendo": ["B", "A", "Y", "X", "Minus", "Home", "Plus", "LS", "RS", "L", "R", "Up", "Down", "Left", "Right"],
}
const PAD_TRIGGERS: Dictionary = {
	"xbox": ["LT", "RT"],
	"playstation": ["L2", "R2"],
	"nintendo": ["ZL", "ZR"],
}

const PROMPT_DIR := "res://ui/prompts/"
const MOUSE_PROMPTS: Dictionary = {
	MOUSE_BUTTON_LEFT: "left",
	MOUSE_BUTTON_RIGHT: "right",
	MOUSE_BUTTON_MIDDLE: "middle",
	MOUSE_BUTTON_WHEEL_UP: "wheel_up",
	MOUSE_BUTTON_WHEEL_DOWN: "wheel_down",
}
## The glyph names of the left/right stick and trigger axes (joypad axes 0-5).
const AXIS_PROMPTS: Array = ["stick_l", "stick_l", "stick_r", "stick_r"]

var capturing: bool = false
## True while the last input came from a gamepad, false after a key or mouse button.
var last_device_pad: bool = false
var _prompt_cache: Dictionary = {}

var _ui: Node
var _last_pad: int = -1
## Tests only: device id -> joypad name, standing in for connected pads (headless Godot has none).
var _fake_pads: Dictionary = {}

## The pixel font's characters, the same list as FONT_CHARS in src/core/font (a test keeps them equal). Key names in
## other alphabets fall back to the physical key's English name.
const FONT_CHARS := "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?:-+/'() \"#$%&*;<=>@[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~ ¡¢£¤¥¦§¨©ª«¬®¯°±²³´µ¶·¸¹º»¼½¾¿ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÐÑÒÓÔÕÖ×ØÙÚÛÜÝÞßàáâãäåæçèéêëìíîïðñòóôõö÷øùúûüýþÿĀāĂăĄąĆćĈĉĊċČčĎďĐđĒēĔĕĖėĘęĚěĜĝĞğĠġĢģĤĥĦħĨĩĪīĬĭĮįİıĲĳĴĵĶķĸĹĺĻļĽľĿŀŁłŃńŅņŇňŊŋŌōŎŏŐőŒœŔŕŖŗŘřŚśŜŝŞşŠšŢţŤťŦŧŨũŪūŬŭŮůŰűŲųŴŵŶŷŸŹźŻżŽžſȘșȚțẞ –—‘’‚“”„•… ‹›€™←↑→↓"



func setup(ui: Node) -> void:
	_ui = ui
	process_mode = Node.PROCESS_MODE_ALWAYS
	var defaults: Dictionary = ui.config.default_bindings
	for action in defaults:
		_register(str(action), defaults[action])
	for action in ADDON_DEFAULTS:
		_register(action, ADDON_DEFAULTS[action])
	# A connected pad means pad glyphs from the first frame (Steam Deck, console-style play).
	last_device_pad = _pad_present()
	if not Input.joy_connection_changed.is_connected(_on_joy_connection):
		Input.joy_connection_changed.connect(_on_joy_connection)
	_add_pad_menu_buttons()


# Godot's own ui_accept and ui_cancel have no gamepad buttons (4.7 ships them with keys only), so A / Cross and
# B / Circle would do nothing in menus. Add them for this run when the project hasn't given those actions any pad
# button itself (nothing is saved to the project).
func _add_pad_menu_buttons() -> void:
	for pair in [[&"ui_accept", JOY_BUTTON_A], [&"ui_cancel", JOY_BUTTON_B]]:
		var action: StringName = pair[0]
		if not InputMap.has_action(action):
			continue
		var has_pad := false
		for e in InputMap.action_get_events(action):
			if e is InputEventJoypadButton:
				has_pad = true
		if has_pad:
			continue
		var ev := InputEventJoypadButton.new()
		ev.device = -1
		ev.button_index = pair[1]
		InputMap.action_add_event(action, ev)


# ---------------------------------------------------------------- public API

func actions() -> PackedStringArray:
	var out := PackedStringArray()
	for action in _ui.config.actions:
		if InputMap.has_action(action):
			out.append(action)
	return out


func action_label(action: StringName) -> String:
	var labels: Dictionary = _ui.config.action_labels
	var text := ""
	for k in labels:
		if str(k) == str(action):
			text = str(labels[k])
			break
	if text == "":
		text = str(action).replace("_", " ")
		text = text.substr(0, 1).to_upper() + text.substr(1)
	return text


func events(action: StringName, gamepad: bool) -> Array:
	var out: Array = []
	if not InputMap.has_action(action):
		return out
	for e in InputMap.action_get_events(action):
		if _is_pad(e) == gamepad and (gamepad or _is_keyboard(e)):
			out.append(e)
	return out


func binding_label(action: StringName, gamepad: bool) -> String:
	var list := events(action, gamepad)
	if list.is_empty():
		return "-"
	return event_label(list[0])


func event_label(event: InputEvent) -> String:
	if event is InputEventKey:
		var pk: int = event.physical_keycode
		if pk != 0:
			var lk: int = 0
			if DisplayServer.get_name() != "headless" and not OS.has_feature("web") and not OS.has_feature("mobile"):
				lk = DisplayServer.keyboard_get_label_from_physical(pk as Key)
			var text := OS.get_keycode_string((lk if lk != 0 else pk) as Key)
			if text == "" or not _font_safe(text):
				text = OS.get_keycode_string(pk as Key)
			return _translate_key(text) if text != "" else "-"
		var code: int = event.keycode if event.keycode != 0 else event.key_label
		var key_name := OS.get_keycode_string(code as Key) if code != 0 else ""
		return _translate_key(key_name) if key_name != "" and _font_safe(key_name) else "-"
	if event is InputEventMouseButton:
		match event.button_index:
			MOUSE_BUTTON_LEFT:
				return tr("Left click")
			MOUSE_BUTTON_RIGHT:
				return tr("Right click")
			MOUSE_BUTTON_MIDDLE:
				return tr("Middle click")
			MOUSE_BUTTON_WHEEL_UP:
				return tr("Wheel up")
			MOUSE_BUTTON_WHEEL_DOWN:
				return tr("Wheel down")
			MOUSE_BUTTON_WHEEL_LEFT:
				return tr("Wheel left")
			MOUSE_BUTTON_WHEEL_RIGHT:
				return tr("Wheel right")
			MOUSE_BUTTON_XBUTTON1:
				return tr("Mouse 4")
			MOUSE_BUTTON_XBUTTON2:
				return tr("Mouse 5")
		return tr("Mouse {number}").format({"number": event.button_index})
	if event is InputEventJoypadButton:
		var names: Array = PAD_BUTTONS[pad_type()]
		var i: int = event.button_index
		if i >= 0 and i < names.size():
			return _translate_dpad(names[i])
		return tr("Button {number}").format({"number": i})
	if event is InputEventJoypadMotion:
		var axis: int = event.axis
		var neg: bool = event.axis_value < 0.0
		match axis:
			JOY_AXIS_LEFT_X:
				return tr("Left stick ←") if neg else tr("Left stick →")
			JOY_AXIS_LEFT_Y:
				return tr("Left stick ↑") if neg else tr("Left stick ↓")
			JOY_AXIS_RIGHT_X:
				return tr("Right stick ←") if neg else tr("Right stick →")
			JOY_AXIS_RIGHT_Y:
				return tr("Right stick ↑") if neg else tr("Right stick ↓")
			JOY_AXIS_TRIGGER_LEFT:
				return PAD_TRIGGERS[pad_type()][0]
			JOY_AXIS_TRIGGER_RIGHT:
				return PAD_TRIGGERS[pad_type()][1]
		return tr("Axis {number}").format({"number": axis})
	return "-"


# The English name of a keyboard key (from OS.get_keycode_string) in the player's language. Letters, digits and F1-F12
# stay as they are. Every name is a literal tr() so the translation tools find it.
func _translate_key(key_name: String) -> String:
	match key_name:
		"Space":
			return tr("Space")
		"Enter":
			return tr("Enter")
		"Escape":
			return tr("Escape")
		"Tab":
			return tr("Tab")
		"Backspace":
			return tr("Backspace")
		"Delete":
			return tr("Delete")
		"Insert":
			return tr("Insert")
		"Home":
			return tr("Home")
		"End":
			return tr("End")
		"PageUp":
			return tr("Page Up")
		"PageDown":
			return tr("Page Down")
		"Shift":
			return tr("Shift")
		"Ctrl":
			return tr("Ctrl")
		"Alt":
			return tr("Alt")
		"CapsLock":
			return tr("Caps Lock")
	return _translate_dpad(key_name)


# Up, Down, Left and Right are the arrow keys and the buttons of the gamepad cross.
func _translate_dpad(button_name: String) -> String:
	match button_name:
		"Up":
			return tr("Up")
		"Down":
			return tr("Down")
		"Left":
			return tr("Left")
		"Right":
			return tr("Right")
	return button_name


func pad_type() -> String:
	var pads := _connected_pads()
	var device := -1
	if _last_pad >= 0 and pads.has(_last_pad):
		device = _last_pad
	elif not pads.is_empty():
		device = pads[0]
	if device < 0:
		return "xbox"
	return pad_type_from_name(str(_fake_pads[device]) if _fake_pads.has(device) else Input.get_joy_name(device))


func _connected_pads() -> Array:
	if not _fake_pads.is_empty():
		return _fake_pads.keys()
	return Input.get_connected_joypads()


static func pad_type_from_name(joy_name: String) -> String:
	var lower := joy_name.to_lower()
	var words := PackedStringArray()
	var current := ""
	for i in lower.length():
		var c := lower[i]
		if (c >= "a" and c <= "z") or (c >= "0" and c <= "9"):
			current += c
		else:
			if current != "":
				words.append(current)
			current = ""
	if current != "":
		words.append(current)
	for w in words:
		if w == "ps" or w == "sony" or (w.length() == 3 and w.begins_with("ps") and w[2] >= "0" and w[2] <= "9"):
			return "playstation"
	for key in ["playstation", "dualshock", "dualsense"]:
		if lower.contains(key):
			return "playstation"
	for key in ["nintendo", "switch", "joy-con", "joycon", "pro controller"]:
		if lower.contains(key):
			return "nintendo"
	return "xbox"


func _pad_present(ignoring: int = -1) -> bool:
	for id in _connected_pads():
		if id != ignoring:
			return true
	return false


# A pad connecting switches to pad glyphs; the last pad going away switches back to the keyboard.
func _on_joy_connection(device: int, connected: bool) -> void:
	_set_device(true if connected else _pad_present(device))


func _set_device(pad: bool) -> void:
	if pad == last_device_pad:
		return
	last_device_pad = pad
	device_changed.emit(pad)


# A press on a pad. Two pads of different families connected (an Xbox pad and a DualSense): a press on the other one
# changes the family the prompts draw, so device_changed(true) is sent again even though it was a pad before.
func _use_pad(device: int) -> void:
	var family := pad_type()
	_last_pad = device
	if not last_device_pad:
		_set_device(true)
	elif pad_type() != family:
		device_changed.emit(true)


## What to show for an action's first binding on the keyboard/mouse (pad = false) or gamepad (pad = true) side, in the
## kit's art: {"texture": Texture2D} for pad buttons, sticks, triggers and mouse buttons, {"text": "Enter"} for keys
## (the key's name, for a PromptKey panel), {} when the action has no binding there or the glyph file is missing.
## Without `pad` it follows the device used last.
func prompt(action: StringName, pad: Variant = null) -> Dictionary:
	var gamepad: bool = last_device_pad if pad == null else bool(pad)
	var list := events(action, gamepad)
	if list.is_empty():
		return {}
	var event: InputEvent = list[0]
	var path := _prompt_path(event)
	if path != "":
		var tex := _prompt_texture(path)
		return {"texture": tex} if tex != null else {}
	if event is InputEventKey:
		return {"text": event_label(event)}
	return {}


# The glyph of an event, as "family/name" under PROMPT_DIR ("" when it has none).
func _prompt_path(event: InputEvent) -> String:
	if event is InputEventJoypadButton:
		var names: Array = PAD_BUTTONS[pad_type()]
		var i: int = event.button_index
		return "%s/%s" % [pad_type(), String(names[i]).to_lower()] if i >= 0 and i < names.size() else ""
	if event is InputEventJoypadMotion:
		var axis: int = event.axis
		if axis < AXIS_PROMPTS.size():
			return "%s/%s" % [pad_type(), AXIS_PROMPTS[axis]]
		if axis == JOY_AXIS_TRIGGER_LEFT or axis == JOY_AXIS_TRIGGER_RIGHT:
			return "%s/%s" % [pad_type(), String(PAD_TRIGGERS[pad_type()][axis - JOY_AXIS_TRIGGER_LEFT]).to_lower()]
		return ""
	if event is InputEventMouseButton and MOUSE_PROMPTS.has(event.button_index):
		return "mouse/" + MOUSE_PROMPTS[event.button_index]
	return ""


func _prompt_texture(path: String) -> Texture2D:
	if _prompt_cache.has(path):
		return _prompt_cache[path]
	var file := PROMPT_DIR + path + ".png"
	var tex: Texture2D = load(file) if ResourceLoader.exists(file) else null
	_prompt_cache[path] = tex
	return tex




## `with_modifiers`: keep Shift/Ctrl/Alt/Meta held with the key ("key:Shift+Space"). A key the game binds by its
## Latin letter rather than its position (a logical keycode) is written "keycode:<Name>" so it survives a save.
static func event_to_string(event: InputEvent, with_modifiers: bool = true) -> String:
	if event is InputEventKey:
		var prefix := "key:"
		var code: int = event.physical_keycode
		if code == 0:
			code = event.keycode
			prefix = "keycode:"
		if code == 0:
			return ""
		if with_modifiers and not _is_modifier_key(code):
			code |= int(event.get_modifiers_mask())
		return prefix + OS.get_keycode_string(code as Key)
	if event is InputEventMouseButton:
		return "mouse:%d" % event.button_index
	if event is InputEventJoypadButton:
		return "joy_button:%d" % event.button_index
	if event is InputEventJoypadMotion:
		if event.axis_value == 0.0:
			return ""
		return "joy_axis:%d:%d" % [event.axis, 1 if event.axis_value > 0.0 else -1]
	return ""


static func _is_modifier_key(code: int) -> bool:
	return code == KEY_SHIFT or code == KEY_CTRL or code == KEY_ALT or code == KEY_META


static func string_to_event(text: String) -> InputEvent:
	var parts := text.strip_edges().split(":")
	if parts.size() < 2:
		return null
	match parts[0]:
		"key", "keycode":
			if parts.size() != 2:
				return null
			var full: int = OS.find_keycode_from_string(parts[1])
			var code: int = full & int(KEY_CODE_MASK)
			if code == KEY_NONE:
				return null
			var key := InputEventKey.new()
			if parts[0] == "key":
				key.physical_keycode = code as Key
			else:
				key.keycode = code as Key
			key.shift_pressed = (full & KEY_MASK_SHIFT) != 0
			key.ctrl_pressed = (full & KEY_MASK_CTRL) != 0
			key.alt_pressed = (full & KEY_MASK_ALT) != 0
			key.meta_pressed = (full & KEY_MASK_META) != 0
			key.device = -1
			return key
		"mouse":
			if parts.size() != 2 or not parts[1].is_valid_int():
				return null
			var index := parts[1].to_int()
			if index < 1 or index > 20:
				return null
			var mouse := InputEventMouseButton.new()
			mouse.button_index = index as MouseButton
			mouse.device = -1
			return mouse
		"joy_button":
			if parts.size() != 2 or not parts[1].is_valid_int():
				return null
			var button := parts[1].to_int()
			if button < 0 or button >= JOY_BUTTON_MAX:
				return null
			var pad := InputEventJoypadButton.new()
			pad.button_index = button as JoyButton
			pad.device = -1
			return pad
		"joy_axis":
			if parts.size() != 3 or not parts[1].is_valid_int() or not parts[2].is_valid_int():
				return null
			var axis := parts[1].to_int()
			var sign_value := parts[2].to_int()
			if axis < 0 or axis >= JOY_AXIS_MAX or (sign_value != 1 and sign_value != -1):
				return null
			var motion := InputEventJoypadMotion.new()
			motion.axis = axis as JoyAxis
			motion.axis_value = float(sign_value)
			motion.device = -1
			return motion
	return null


# ---------------------------------------------------------------- capture

func _input(event: InputEvent) -> void:
	if (event is InputEventJoypadButton and event.pressed and event.device >= 0) \
			or (event is InputEventJoypadMotion and absf(event.axis_value) >= 0.5 and event.device >= 0):
		_use_pad(event.device)
	elif (event is InputEventKey and event.pressed) or (event is InputEventMouseButton and event.pressed):
		_set_device(false)




# ---------------------------------------------------------------- internals

func _is_pad(event: InputEvent) -> bool:
	return event is InputEventJoypadButton or event is InputEventJoypadMotion


func _is_keyboard(event: InputEvent) -> bool:
	return event is InputEventKey or event is InputEventMouseButton


func _register(action: String, list: Variant) -> void:
	if InputMap.has_action(action):
		return
	InputMap.add_action(action)
	for e in _parse_list(list):
		InputMap.action_add_event(action, e)


func _parse_list(list: Variant) -> Array:
	var out: Array = []
	for s in list:
		var e := string_to_event(str(s))
		if e != null:
			out.append(e)
	return out


## True when the kit's pixel font can draw every character of `text` (used for key names and save titles).
func font_safe(text: String) -> bool:
	return _font_safe(text)


func _font_safe(text: String) -> bool:
	for i in text.length():
		if not FONT_CHARS.contains(text[i]):
			return false
	return true




