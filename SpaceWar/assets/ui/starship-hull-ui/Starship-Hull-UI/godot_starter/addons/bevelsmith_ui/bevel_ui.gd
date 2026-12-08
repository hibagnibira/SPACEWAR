extends Node

# The BevelUI autoload: builds the UI layer, owns the core modules and exposes the API games and screens use.
# See ARCHITECTURE.md. Core modules never refer to this script by name; they get this node through setup(ui).

const ConfigScript := preload("res://addons/bevelsmith_ui/config.gd")
const SettingsScript := preload("res://addons/bevelsmith_ui/core/settings.gd")
const InputScript := preload("res://addons/bevelsmith_ui/core/input_bindings.gd")
const FocusScript := preload("res://addons/bevelsmith_ui/core/focus.gd")
const CursorScript := preload("res://addons/bevelsmith_ui/core/cursor.gd")
const TransitionScript := preload("res://addons/bevelsmith_ui/core/transition.gd")
const ScreenStackScript := preload("res://addons/bevelsmith_ui/core/screen_stack.gd")
const ToastsScript := preload("res://addons/bevelsmith_ui/core/toasts.gd")
const SAVES_PATH := "res://addons/bevelsmith_ui/core/saves.gd"
const INVENTORY_PATH := "res://addons/bevelsmith_ui/core/inventory.gd"
const HUD_PATH := "res://addons/bevelsmith_ui/core/hud.gd"
const DIALOGUE_PATH := "res://addons/bevelsmith_ui/core/dialogue.gd"

const DEFAULT_CONFIG_PATH := "res://ui/bevelsmith_ui_config.tres"
## Where the exporter puts the translations of the screens (one .po file per language).
const TRANSLATIONS_DIR := "res://ui/i18n"

## Waits for a confirm popup to answer, or to disappear (then the answer is "no").
class _ConfirmWaiter extends RefCounted:
	signal done(ok: bool)
	var finished: bool = false

	func answer(ok: bool) -> void:
		_finish(ok)

	func gone() -> void:
		_finish(false)

	func _finish(ok: bool) -> void:
		if finished:
			return
		finished = true
		done.emit(ok)


var config: ConfigScript
var settings
var input
var focus
var cursor
var screens
var transition
var toasts
var dialogue
var hud
var inventory
var saves
var ui_root: Control
var screens_layer: Control
var loading_layer: Control
var hud_layer: Control
var has_save_callback: Callable = Callable()

var _layer: CanvasLayer


func _ready() -> void:
	process_mode = Node.PROCESS_MODE_ALWAYS
	config = _load_config()
	_register_translations()
	settings = _add_module(SettingsScript.new(), "Settings")
	input = _add_module(InputScript.new(), "Input")
	focus = _add_module(FocusScript.new(), "Focus")
	cursor = _add_module(CursorScript.new(), "Cursor")
	screens = _add_module(ScreenStackScript.new(), "Screens")

	_layer = CanvasLayer.new()
	_layer.name = "Layer"
	_layer.layer = 100
	_layer.process_mode = Node.PROCESS_MODE_ALWAYS
	add_child(_layer)
	ui_root = _make_control("Root", Control.new())
	ui_root.theme = config.theme
	_layer.add_child(ui_root)
	ui_root.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	hud_layer = _make_control("Hud", Control.new())
	ui_root.add_child(hud_layer)
	screens_layer = _make_control("Screens", Control.new())
	ui_root.add_child(screens_layer)
	toasts = _make_control("Toasts", ToastsScript.new())
	ui_root.add_child(toasts)
	transition = _make_control("Transition", TransitionScript.new())
	ui_root.add_child(transition)
	loading_layer = _make_control("Loading", Control.new())
	ui_root.add_child(loading_layer)
	for child in [hud_layer, screens_layer, toasts, transition, loading_layer]:
		(child as Control).set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)

	settings.setup(self)
	settings.setting_changed.connect(_on_setting_changed)
	_apply_tooltip_size()
	input.setup(self)
	focus.setup(self)
	cursor.setup(self)
	transition.setup(self)
	screens.setup(self)
	toasts.setup(self)
	saves = _optional_module(SAVES_PATH, "Saves")
	inventory = _optional_module(INVENTORY_PATH, "Inventory")
	hud = _optional_module(HUD_PATH, "Hud")
	dialogue = _optional_module(DIALOGUE_PATH, "Dialogue")
	_handle_command_line()


func px(kit_pixels: float) -> float:
	return kit_pixels * config.scale


## How many times reading text is drawn: 1 (gameplay/text_size Normal) or 2 (Large, a whole multiple of the pixel
## font so it stays crisp). Dialogue, inventory details, credits, toasts and tooltips follow it.
func text_scale() -> int:
	if settings != null and str(settings.get_value("gameplay/text_size", "normal")) == "large":
		return 2
	return 1


## Draws `c`'s text at `scale` times the theme's size (1 removes the override again). `size_names` are the theme font
## size items to scale: ["font_size"] for a Label or Button, RICH_TEXT_SIZES for a RichTextLabel.
func scale_text(c: Control, size_names: Array, scale: int) -> void:
	for n in size_names:
		var key := StringName(n)
		# Removed first, so the size read next is the theme's own and not an earlier override.
		c.remove_theme_font_size_override(key)
		if scale > 1:
			c.add_theme_font_size_override(key, c.get_theme_font_size(key) * scale)


const RICH_TEXT_SIZES := ["normal_font_size", "bold_font_size", "italics_font_size", "bold_italics_font_size", "mono_font_size"]


## Asks the player a yes/no question with the "confirm" screen. Returns true for OK.
func confirm(title: String, text: String = "", ok_text: String = "OK", cancel_text: String = "Cancel", danger: bool = false) -> bool:
	if not screens.has_screen("confirm"):
		push_error("BevelUI.confirm: no \"confirm\" screen is registered (config.screens).")
		return false
	var popup: Control = screens.push("confirm", {
		"title": title,
		"text": text,
		"ok_text": ok_text,
		"cancel_text": cancel_text,
		"danger": danger,
	})
	if popup == null:
		return false
	if not popup.has_signal("answered"):
		push_error("BevelUI.confirm: the confirm screen has no \"answered\" signal.")
		screens.close(popup)
		return false
	var waiter := _ConfirmWaiter.new()
	popup.connect("answered", waiter.answer)
	popup.tree_exited.connect(waiter.gone)
	if not waiter.finished:
		return await waiter.done
	return false


## Saves, inventory, HUD and dialogue are optional: the lite addon in the UI packs leaves their files out. A missing
## module stays null.
func _optional_module(path: String, module_name: String) -> Node:
	if not ResourceLoader.exists(path):
		return null
	var module: Node = _add_module(load(path).new(), module_name)
	module.setup(self)
	return module


func _on_setting_changed(key: String, _value: Variant) -> void:
	if key == "gameplay/text_size":
		_apply_tooltip_size()


# Godot's own tooltips (inventory slots) take their size from the kit theme's TooltipLabel.
var _tooltip_base: int = -2


func _apply_tooltip_size() -> void:
	var theme: Theme = config.theme
	if theme == null:
		return
	if _tooltip_base == -2:
		_tooltip_base = theme.get_font_size("font_size", "TooltipLabel") if theme.has_font_size("font_size", "TooltipLabel") else -1
	if text_scale() > 1:
		var base := _tooltip_base if _tooltip_base > 0 else theme.default_font_size
		if base > 0:
			theme.set_font_size("font_size", "TooltipLabel", base * 2)
	elif _tooltip_base > 0:
		theme.set_font_size("font_size", "TooltipLabel", _tooltip_base)
	elif theme.has_font_size("font_size", "TooltipLabel"):
		theme.clear_font_size("font_size", "TooltipLabel")


func toast(text: String, seconds: float = -1.0) -> void:
	toasts.show_toast(text, config.toast_seconds if seconds < 0.0 else seconds)


func has_save() -> bool:
	if has_save_callback.is_valid():
		return bool(has_save_callback.call())
	return (saves != null and saves.has_any()) or FileAccess.file_exists(config.save_file)


func quit_game() -> void:
	if OS.has_feature("web"):
		return
	get_tree().quit()


func _load_config() -> ConfigScript:
	var path := str(ProjectSettings.get_setting("bevelsmith_ui/config", DEFAULT_CONFIG_PATH))
	if not path.is_empty() and ResourceLoader.exists(path):
		var loaded := load(path)
		if loaded != null and loaded.get_script() == ConfigScript:
			return loaded as ConfigScript
		push_error("BevelUI: %s is not a Bevelsmith UI config; using defaults." % path)
	return ConfigScript.new()


func _add_module(node: Node, node_name: String) -> Node:
	node.name = node_name
	node.process_mode = Node.PROCESS_MODE_ALWAYS
	add_child(node)
	return node


# Makes sure the .po files of ui/i18n/ are loaded. The starter and the plugin list them in the project settings, where
# Godot loads them itself; this covers exported games and projects where the plugin was never enabled. Adding a
# translation that is already loaded does nothing (the same cached resource), so there is no check for that.
# In an exported game a .po file is listed as ".po.remap".
func _register_translations() -> void:
	var dir := DirAccess.open(TRANSLATIONS_DIR)
	if dir == null:
		return
	for file in dir.get_files():
		var file_name := file.trim_suffix(".remap")
		if not file_name.ends_with(".po") and not file_name.ends_with(".translation"):
			continue
		var loaded := load(TRANSLATIONS_DIR + "/" + file_name)
		if loaded is Translation:
			TranslationServer.add_translation(loaded as Translation)


func _make_control(node_name: String, control: Control) -> Control:
	control.name = node_name
	control.process_mode = Node.PROCESS_MODE_ALWAYS
	control.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return control


# --bv-screen=<name>: open that screen right away (for screenshots).
func _handle_command_line() -> void:
	var wanted := ""
	for argument in OS.get_cmdline_user_args():
		if argument.begins_with("--bv-screen="):
			wanted = argument.trim_prefix("--bv-screen=")
	if wanted.is_empty():
		return
	await get_tree().process_frame
	await get_tree().process_frame
	# "main_menu" is the current scene's own screen, never a registered one.
	if wanted != "main_menu" and not screens.has_screen(wanted):
		push_error("BevelUI: --bv-screen=%s is not a registered screen." % wanted)
		return
	await show_sample(wanted)


## Opens a registered screen with sample content and the focus frame showing, for screenshots (--bv-screen and the
## exporter's screenshot run). "main_menu" focuses the current scene's root screen.
func show_sample(wanted: String) -> void:
	if wanted == "main_menu":
		focus.using_mouse = false
		var root_screen: Control = screens.top()
		var root_api: Object = screens.api(root_screen)
		if root_api != null and root_api.has_method("focus_default"):
			root_api.call("focus_default")
		return
	if not screens.has_screen(wanted):
		return
	var current := get_tree().current_scene
	match wanted:
		"dialogue":
			await _show_dialogue_sample()
			return
		"hud":
			_show_hud_sample()
			return
		"inventory":
			_fill_inventory_sample()
	var already := current != null and current.is_in_group("bevel_screen") \
			and (current.scene_file_path == str(config.screens.get(wanted, "")) or str(current.get("screen_name")) == wanted)
	if not already:
		# The confirm popup shows the question the pause menu asks, so its screenshot shows it in use.
		var sample := {"title": "Quit to the main menu?", "text": "Unsaved progress is lost.", "ok_text": "Main menu", "cancel_text": "Cancel", "danger": true}
		var opts := {}
		if wanted == "confirm":
			opts = sample
		elif wanted == "save_slots":
			opts = {"mode": "load", "preview": true}
		screens.push(wanted, opts)
	focus.using_mouse = false
	var top: Control = screens.top()
	var top_api: Object = screens.api(top)
	if top_api != null and top_api.has_method("focus_default"):
		top_api.call("focus_default")


func _show_dialogue_sample() -> void:
	dialogue.say("Welcome, traveller! The road north is long, and the nights are cold.", "Elder")
	await get_tree().process_frame
	var box: Control = screens.top()
	if box != null and box.has_method("skip_typing"):
		box.call("skip_typing")


func _sample_items() -> Dictionary:
	var items := {}
	for id in ["potion", "ether", "sword", "shield", "gem", "coin"]:
		var path := "res://ui/items/%s.tres" % id
		if ResourceLoader.exists(path):
			items[id] = load(path)
	return items


func _show_hud_sample() -> void:
	hud.set_hp(14, 20)
	hud.set_mp(6, 10)
	hud.set_xp(30, 100)
	var items := _sample_items()
	var slot := 0
	for entry in [["potion", 3], ["ether", 2], ["sword", 1], ["gem", 1]]:
		if items.has(entry[0]):
			hud.set_slot(slot, items[entry[0]], entry[1])
		slot += 1
	hud.select_slot(0)


func _fill_inventory_sample() -> void:
	var items := _sample_items()
	var counts := {"potion": 3, "ether": 2, "coin": 25}
	inventory.clear()
	for id in items:
		inventory.add_item(items[id], int(counts.get(id, 1)))
