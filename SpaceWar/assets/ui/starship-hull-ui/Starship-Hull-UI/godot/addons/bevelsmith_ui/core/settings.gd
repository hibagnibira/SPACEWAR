extends Node
## BevelUI.settings: typed, saved, applied game settings (video, audio, gameplay, your own).
## Keys are "section/name". See godot-ui/ARCHITECTURE.md for the contract.

signal setting_changed(key: String, value: Variant)

const BUILTIN_TABS: Array = ["video", "audio", "gameplay"]
## Each language's own name (never translated), by Godot locale code. Codes not listed show as the code.
const LANGUAGE_NAMES := {
	"en": "English",
	"tr": "Türkçe",
	"de": "Deutsch",
	"fr": "Français",
	"es": "Español",
	"pt_BR": "Português (Brasil)",
	"it": "Italiano",
	"pl": "Polski",
}

var _ui: Node
var _defs: Dictionary = {}
var _order: Array = []
var _values: Dictionary = {}
var _path: String = "user://settings.cfg"
var _dirty: bool = false
# True while the built-in settings are applied at startup: the window is then only changed where the player's
# choice differs from how the project starts it.
var _starting: bool = false


func setup(ui: Node) -> void:
	_ui = ui
	process_mode = Node.PROCESS_MODE_ALWAYS
	_path = ui.config.settings_file
	_load_file()
	_ensure_buses()
	_starting = true
	_define_builtins()
	_starting = false


func _notification(what: int) -> void:
	if what == NOTIFICATION_WM_CLOSE_REQUEST and _dirty:
		save()


# ---------------------------------------------------------------- public API

func define(key: String, default_value: Variant, info: Dictionary = {}) -> void:
	key = _key(key)
	var d: Dictionary = info.duplicate()
	if not d.has("type"):
		d["type"] = _guess_type(default_value, d)
	if not d.has("label"):
		var nm: String = key.get_slice("/", 1) if "/" in key else key
		nm = nm.replace("_", " ")
		d["label"] = nm.substr(0, 1).to_upper() + nm.substr(1)
	if not d.has("tab"):
		d["tab"] = key.get_slice("/", 0) if "/" in key else "general"
	if not d.has("hidden"):
		d["hidden"] = false
	if d["type"] == "range":
		if not d.has("min"):
			d["min"] = 0
		if not d.has("max"):
			d["max"] = 100
		if not d.has("step"):
			d["step"] = 1
	if d["type"] == "option":
		if not d.has("options"):
			d["options"] = [default_value]
		if not d.has("option_labels"):
			var labels: Array = []
			for o in d["options"]:
				labels.append(str(o))
			d["option_labels"] = labels
	d["default"] = default_value
	var res: Array = _normalise(d, default_value)
	d["default"] = res[1] if res[0] else default_value
	if not _defs.has(key):
		_order.append(key)
	_defs[key] = d
	var value: Variant = d["default"]
	if _values.has(key):
		var saved: Array = _normalise(d, _values[key])
		if saved[0]:
			value = saved[1]
	_values[key] = value
	_apply(key)


func get_value(key: String, fallback: Variant = null) -> Variant:
	key = _key(key)
	if _values.has(key):
		return _values[key]
	return fallback


func set_value(key: String, value: Variant, save_now: bool = true) -> void:
	key = _key(key)
	var nv: Variant = value
	if _defs.has(key):
		var res: Array = _normalise(_defs[key], value)
		if not res[0]:
			return
		nv = res[1]
	if _values.has(key) and _same(_values[key], nv):
		return
	_values[key] = nv
	_apply(key)
	_dirty = true
	if save_now:
		save()
	setting_changed.emit(key, nv)


func reset(key: String) -> void:
	key = _key(key)
	if _defs.has(key):
		set_value(key, _defs[key]["default"])


func reset_all() -> void:
	for key in _order:
		set_value(key, _defs[key]["default"], false)
	save()


func definitions(tab: String) -> Array:
	var out: Array = []
	for key in _order:
		var d: Dictionary = _defs[key]
		if d["tab"] != tab or _is_hidden(key):
			continue
		var item: Dictionary = d.duplicate()
		item["key"] = key
		item["value"] = _values.get(key, d["default"])
		out.append(item)
	return out


func tabs() -> PackedStringArray:
	var seen: Array = []
	for key in _order:
		if _is_hidden(key):
			continue
		var t: String = _defs[key]["tab"]
		if not seen.has(t):
			seen.append(t)
	var out := PackedStringArray()
	for t in BUILTIN_TABS:
		if seen.has(t):
			out.append(t)
	for t in seen:
		if not BUILTIN_TABS.has(t):
			out.append(t)
	return out


func save() -> void:
	var cfg := ConfigFile.new()
	for key in _values:
		var k: String = key
		cfg.set_value(k.get_slice("/", 0), k.substr(k.find("/") + 1), _values[key])
	cfg.save(_path)
	_dirty = false


## The languages the menus offer (Godot locale codes): config.languages, with English first and always there.
func offered_languages() -> PackedStringArray:
	var out := PackedStringArray(["en"])
	for code in _ui.config.languages:
		if not out.has(code):
			out.append(code)
	return out


## The language "Auto" picks: the computer's language if it is offered (the exact locale first, then the same base
## language, so pt_PT gets pt_BR), else English. `os_locale` is for tests; "" means the real one.
func auto_language(os_locale: String = "") -> String:
	var wanted := os_locale if os_locale != "" else OS.get_locale()
	wanted = wanted.replace("-", "_")
	var offered := offered_languages()
	if offered.has(wanted):
		return wanted
	var base := wanted.get_slice("_", 0).to_lower()
	for code in offered:
		if code.to_lower() == base or code.to_lower().begins_with(base + "_"):
			return code
	return "en"


func window_scale_options() -> Array:
	var vp := _viewport_size()
	var screen := Vector2i.ZERO
	if _window_ok():
		screen = DisplayServer.screen_get_usable_rect(DisplayServer.window_get_current_screen()).size
	var out: Array = [0]
	if screen.x <= 0 or screen.y <= 0:
		out.append_array([1, 2])
		return out
	var n := 1
	while vp.x * n <= screen.x and vp.y * n <= screen.y:
		out.append(n)
		n += 1
	if out.size() == 1:
		out.append(1)
	return out


# ---------------------------------------------------------------- internals

func _load_file() -> void:
	_values.clear()
	if _path == "" or not FileAccess.file_exists(_path):
		return
	var cfg := ConfigFile.new()
	var err := cfg.load(_path)
	if err != OK:
		_keep_unreadable(err)
		return
	for section in cfg.get_sections():
		for k in cfg.get_section_keys(section):
			_values[section + "/" + k] = cfg.get_value(section, k)


# The file is there but can't be read (damaged, or hand-edited with a typo): every setting and key binding starts from
# its default and the next save writes a new file. A copy of the unreadable file is kept first, next to it
# (settings.cfg.bak, the newest one), and the developer is told, so nothing the player had is lost without a trace.
func _keep_unreadable(err: Error) -> void:
	var backup := _path + ".bak"
	var kept := false
	var bytes := FileAccess.get_file_as_bytes(_path)
	var out := FileAccess.open(backup, FileAccess.WRITE)
	if out != null:
		out.store_buffer(bytes)
		out.close()
		kept = true
	push_warning("BevelUI.settings: %s could not be read (%s), so the defaults are used and the next save replaces it. %s" % [
		_path, error_string(err), ("The unreadable file was kept as " + backup + ".") if kept else "It could not be copied."])


## "name" and "general/name" are the same setting.
func _key(key: String) -> String:
	return key if "/" in key else "general/" + key


func _ensure_buses() -> void:
	for bus in _ui.config.audio_buses:
		var bname: String = bus
		if bname == "Master" or AudioServer.get_bus_index(bname) >= 0:
			continue
		AudioServer.add_bus()
		var idx := AudioServer.bus_count - 1
		AudioServer.set_bus_name(idx, bname)
		AudioServer.set_bus_send(idx, "Master")


func _window_ok() -> bool:
	return DisplayServer.get_name() != "headless" and not OS.has_feature("web") and not OS.has_feature("mobile")


## The window size the project starts with (its window size override, else the viewport size).
func _project_window_size() -> Vector2i:
	var w := int(ProjectSettings.get_setting("display/window/size/window_width_override", 0))
	var h := int(ProjectSettings.get_setting("display/window/size/window_height_override", 0))
	return Vector2i(w, h) if w > 0 and h > 0 else _viewport_size()


func _viewport_size() -> Vector2i:
	return Vector2i(
		int(ProjectSettings.get_setting("display/window/size/viewport_width", 1152)),
		int(ProjectSettings.get_setting("display/window/size/viewport_height", 648)))


func _guess_type(default_value: Variant, d: Dictionary) -> String:
	if d.has("options"):
		return "option"
	match typeof(default_value):
		TYPE_BOOL:
			return "bool"
		TYPE_INT, TYPE_FLOAT:
			return "range"
	return "option"


func _is_hidden(key: String) -> bool:
	var d: Dictionary = _defs[key]
	if d["hidden"]:
		return true
	if key == "video/window_scale" and _values.get("video/window_mode", "windowed") == "fullscreen":
		return true
	return false


func _is_number(v: Variant) -> bool:
	return typeof(v) == TYPE_INT or typeof(v) == TYPE_FLOAT


func _same(a: Variant, b: Variant) -> bool:
	if _is_number(a) and _is_number(b):
		return float(a) == float(b)
	if (a is String or a is StringName) and (b is String or b is StringName):
		return String(a) == String(b)
	if typeof(a) != typeof(b):
		return false
	return a == b


# Returns [ok, normalised value].
func _normalise(d: Dictionary, v: Variant) -> Array:
	match d["type"]:
		"bool":
			if typeof(v) == TYPE_BOOL:
				return [true, v]
			if _is_number(v) and is_finite(float(v)):
				return [true, v != 0]
		"range":
			# "nan" or "inf" in a hand-edited settings.cfg: NaN survives clampf and became the int64 minimum (a muted bus,
			# a nonsense slider). Not a number to use: the default takes over.
			if _is_number(v) and is_finite(float(v)):
				var f := float(v)
				var step := float(d.get("step", 0))
				if step > 0.0:
					f = snappedf(f, step)
				f = clampf(f, float(d["min"]), float(d["max"]))
				if typeof(d.get("default", 0)) == TYPE_FLOAT or typeof(d["min"]) == TYPE_FLOAT or typeof(d["max"]) == TYPE_FLOAT or step != roundf(step):
					return [true, f]
				return [true, int(roundf(f))]
		"option":
			for o in d["options"]:
				if _same(o, v):
					return [true, o]
	return [false, null]


func _apply(key: String) -> void:
	var d: Variant = _defs.get(key)
	if d == null or not d.has("apply"):
		return
	var cb: Callable = d["apply"]
	if cb.is_valid():
		cb.call(_values[key])


func _define_builtins() -> void:
	var window_ok := _window_ok()
	var no_window: bool = OS.has_feature("web") or OS.has_feature("mobile")
	define("video/window_mode", _project_window_mode(), {
		"label": "Window mode", "tab": "video", "type": "option",
		"options": ["windowed", "fullscreen"], "option_labels": ["Windowed", "Fullscreen"],
		"hidden": no_window, "apply": _apply_window_mode})
	var vp := _viewport_size()
	var scales: Array = window_scale_options()
	var scale_labels: Array = []
	for n in scales:
		if n == 0:
			scale_labels.append("Auto")
		else:
			scale_labels.append("x%d (%dx%d)" % [n, vp.x * n, vp.y * n])
	define("video/window_scale", 0, {
		"label": "Window size", "tab": "video", "type": "option",
		"options": scales, "option_labels": scale_labels,
		"hidden": no_window, "apply": _apply_window_scale})
	define("video/vsync", true, {
		"label": "VSync", "tab": "video", "type": "bool", "apply": _apply_vsync})
	define("video/max_fps", 0, {
		"label": "Max FPS", "tab": "video", "type": "option",
		"options": [0, 30, 60, 120, 144],
		"option_labels": ["Unlimited", "30", "60", "120", "144"],
		"apply": _apply_max_fps})
	for bus in _ui.config.audio_buses:
		var bname: String = bus
		define("audio/" + bname.to_lower().replace(" ", "_"), 80, {
			"label": "Master volume" if bname == "Master" else bname,
			"tab": "audio", "type": "range", "min": 0, "max": 100, "step": 5,
			"apply": _apply_bus.bind(bname)})
	var langs: Array = ["auto"]
	var lang_labels: Array = ["Auto"]
	for code in offered_languages():
		langs.append(code)
		lang_labels.append(_language_label(code))
	define("gameplay/language", "auto", {
		"label": "Language", "tab": "gameplay", "type": "option",
		"options": langs, "option_labels": lang_labels,
		"hidden": offered_languages().size() <= 1, "apply": _apply_language})
	define("gameplay/text_speed", _default_text_speed(), {
		"label": "Text speed", "tab": "gameplay", "type": "option",
		"options": ["slow", "normal", "fast", "instant"],
		"option_labels": ["Slow", "Normal", "Fast", "Instant"]})
	# Reading text (dialogue, inventory details, credits, toasts, tooltips) at 2x the pixel font. See BevelUI.text_scale().
	define("gameplay/text_size", "normal", {
		"label": "Text size", "tab": "gameplay", "type": "option",
		"options": ["normal", "large"], "option_labels": ["Normal", "Large"]})
	define("gameplay/screen_shake", 100, {
		"label": "Screen shake", "tab": "gameplay", "type": "range",
		"min": 0, "max": 100, "step": 10})
	if window_ok:
		_apply_window_scale(get_value("video/window_scale", 0))


func _default_text_speed() -> String:
	var wanted := str(_ui.config.text_speed)
	return wanted if wanted in ["slow", "normal", "fast", "instant"] else "normal"


func _language_label(code: String) -> String:
	return str(LANGUAGE_NAMES.get(code, code))


# The default window mode is how the project starts (Project Settings > Display > Window > Size > Mode).
func _project_window_mode() -> String:
	var mode := int(ProjectSettings.get_setting("display/window/size/mode", 0))
	if mode == DisplayServer.WINDOW_MODE_FULLSCREEN or mode == DisplayServer.WINDOW_MODE_EXCLUSIVE_FULLSCREEN:
		return "fullscreen"
	return "windowed"


func _is_fullscreen() -> bool:
	var mode := DisplayServer.window_get_mode()
	return mode == DisplayServer.WINDOW_MODE_FULLSCREEN or mode == DisplayServer.WINDOW_MODE_EXCLUSIVE_FULLSCREEN


func _apply_window_mode(v: Variant) -> void:
	if not _window_ok():
		return
	if _starting:
		# At startup only a real difference is applied: a project that starts maximized stays maximized.
		if v == "fullscreen" and not _is_fullscreen():
			DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_FULLSCREEN)
		elif v == "windowed" and _is_fullscreen():
			DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED)
		return
	if v == "fullscreen":
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_FULLSCREEN)
	else:
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED)
		_apply_window_scale(get_value("video/window_scale", 0))


func _apply_window_scale(v: Variant) -> void:
	if not _window_ok() or not _is_number(v):
		return
	var n := int(v)
	if get_value("video/window_mode", "windowed") != "windowed":
		return
	# At startup "Auto" keeps the project's own window size and position; a size the player picked is applied.
	if _starting and (n <= 0 or DisplayServer.window_get_mode() != DisplayServer.WINDOW_MODE_WINDOWED):
		return
	var size := _viewport_size() * n if n > 0 else _project_window_size()
	if not _starting and DisplayServer.window_get_mode() != DisplayServer.WINDOW_MODE_WINDOWED:
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED)  # a maximized window ignores resizing
	DisplayServer.window_set_size(size)
	var area := DisplayServer.screen_get_usable_rect(DisplayServer.window_get_current_screen())
	DisplayServer.window_set_position(area.position + (area.size - size) / 2)


func _apply_vsync(v: Variant) -> void:
	if not _window_ok():
		return
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_ENABLED if v else DisplayServer.VSYNC_DISABLED)


func _apply_max_fps(v: Variant) -> void:
	Engine.max_fps = int(v)


func _apply_bus(v: Variant, bus: String) -> void:
	var idx := AudioServer.get_bus_index(bus)
	if idx < 0:
		return
	var amount := float(v)
	AudioServer.set_bus_mute(idx, amount <= 0.0)
	AudioServer.set_bus_volume_db(idx, linear_to_db(amount / 100.0) if amount > 0.0 else -80.0)


func _apply_language(v: Variant) -> void:
	var code := str(v)
	if code == "auto":
		# With only English offered the engine's own locale stays in charge (a game with its own translations).
		if offered_languages().size() <= 1:
			return
		code = auto_language()
	TranslationServer.set_locale(code)
