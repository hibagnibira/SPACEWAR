@tool
extends EditorPlugin

# Enabling the plugin sets up the BevelUI autoload, the default config path and the input actions the menus use.
# Everything here is idempotent: it runs on every editor start and on enabling, and only saves when it changed
# something.

const AUTOLOAD_NAME := "BevelUI"
const AUTOLOAD_PATH := "res://addons/bevelsmith_ui/bevel_ui.gd"
const CONFIG_SETTING := "bevelsmith_ui/config"
const DEFAULT_CONFIG := "res://ui/bevelsmith_ui_config.tres"
## Project Settings > Localization > Translations: the exporter's .po files (ui/i18n/) are listed here.
const TRANSLATIONS_SETTING := "internationalization/locale/translations"
const TRANSLATIONS_DIR := "res://ui/i18n"
const BINDINGS_PATH := "res://addons/bevelsmith_ui/core/input_bindings.gd"
const MENU_ITEM := "Bevelsmith UI: use the kit theme for the whole project"
## The `scene` of findings in an open scene that was never saved.
const UNSAVED_SCENE := "(unsaved scene)"
const MENU_CHECK := "Bevelsmith UI: check my UI..."
const MENU_MAKE := "Bevelsmith UI: make this menu a screen"
## The editor tools are left out of the lite addon in the UI packs: then these stay null and their menu items aren't added.
var UICheck: GDScript = _load_tool("res://addons/bevelsmith_ui/tools/ui_check.gd")
var MakeScreen: GDScript = _load_tool("res://addons/bevelsmith_ui/tools/make_screen.gd")
var CheckDialog: GDScript = _load_tool("res://addons/bevelsmith_ui/tools/ui_check_dialog.gd")


static func _load_tool(path: String) -> GDScript:
	if not ResourceLoader.exists(path):
		return null
	return load(path) as GDScript

const ADDON_ACTIONS := {
	"ui_prev_tab": ["key:Q", "key:PageUp", "joy_button:9"],
	"ui_next_tab": ["key:E", "key:PageDown", "joy_button:10"],
	"hotbar_prev": ["mouse:4", "joy_button:9"],
	"hotbar_next": ["mouse:5", "joy_button:10"],
	"hotbar_use": ["key:Q", "joy_button:1"],
	"pause": ["key:Escape", "joy_button:6"],
}

var _warned_autoload := false
var _dialog: Window


func _enter_tree() -> void:
	_ensure_setup()
	add_tool_menu_item(MENU_ITEM, _use_kit_theme)
	if UICheck != null and CheckDialog != null:
		add_tool_menu_item(MENU_CHECK, _open_check_window)
	if MakeScreen != null:
		add_tool_menu_item(MENU_MAKE, _make_screen_from_menu)
	Engine.set_meta(&"bevelsmith_ui_plugin", self)


func _exit_tree() -> void:
	remove_tool_menu_item(MENU_ITEM)
	if UICheck != null and CheckDialog != null:
		remove_tool_menu_item(MENU_CHECK)
	if MakeScreen != null:
		remove_tool_menu_item(MENU_MAKE)
	if Engine.has_meta(&"bevelsmith_ui_plugin"):
		Engine.remove_meta(&"bevelsmith_ui_plugin")
	if _dialog != null and is_instance_valid(_dialog):
		_dialog.queue_free()
	_dialog = null


func _enable_plugin() -> void:
	_ensure_setup()


func _disable_plugin() -> void:
	var key := "autoload/" + AUTOLOAD_NAME
	if ProjectSettings.has_setting(key) and _autoload_target(str(ProjectSettings.get_setting(key))) == AUTOLOAD_PATH:
		remove_autoload_singleton(AUTOLOAD_NAME)
	_remove_translations()


# The script an autoload entry points at. Godot 4.4+ saves autoloads as "uid://..." ids: those are resolved. "" when
# the id points at nothing.
static func _autoload_target(value: String) -> String:
	var v := value.trim_prefix("*")
	if not v.begins_with("uid://"):
		return v
	var id := ResourceUID.text_to_id(v)
	if id == ResourceUID.INVALID_ID or not ResourceUID.has_id(id):
		return ""
	return ResourceUID.get_id_path(id)


func _ensure_setup() -> void:
	var changed := false
	var key := "autoload/" + AUTOLOAD_NAME
	if ProjectSettings.has_setting(key):
		var target := _autoload_target(str(ProjectSettings.get_setting(key)))
		if target == "":
			# Its id points at nothing: the addon folder was copied in again and Godot gave the scripts new ids. Without
			# this the game wouldn't start ("Failed to instantiate an autoload").
			remove_autoload_singleton(AUTOLOAD_NAME)
			add_autoload_singleton(AUTOLOAD_NAME, AUTOLOAD_PATH)
			changed = true
		elif target != AUTOLOAD_PATH and not _warned_autoload:
			_warned_autoload = true
			push_warning("Bevelsmith UI: the autoload name BevelUI is already used by another script, so the addon's own was not added.")
	else:
		add_autoload_singleton(AUTOLOAD_NAME, AUTOLOAD_PATH)
		changed = true
	if not ProjectSettings.has_setting(CONFIG_SETTING):
		ProjectSettings.set_setting(CONFIG_SETTING, DEFAULT_CONFIG)
		changed = true
	ProjectSettings.add_property_info({
		"name": CONFIG_SETTING,
		"type": TYPE_STRING,
		"hint": PROPERTY_HINT_FILE,
		"hint_string": "*.tres,*.res",
	})
	var bindings: Dictionary = ADDON_ACTIONS.duplicate()
	var config := _load_config()
	if config != null:
		var configured: Variant = config.get("default_bindings")
		if configured is Dictionary:
			for action in configured:
				if not bindings.has(String(action)):
					bindings[String(action)] = configured[action]
	for action in bindings:
		if _add_action(String(action), bindings[action]):
			changed = true
	if _add_translations():
		changed = true
	if changed:
		ProjectSettings.save()


# The .po files in res://ui/i18n/, sorted.
func _translation_files() -> PackedStringArray:
	var out := PackedStringArray()
	var dir := DirAccess.open(TRANSLATIONS_DIR)
	if dir == null:
		return out
	var names := dir.get_files()
	names.sort()
	for file_name in names:
		if file_name.ends_with(".po"):
			out.append(TRANSLATIONS_DIR + "/" + file_name)
	return out


# The project's translation list with every entry as a plain path (Godot 4.4+ may save "uid://..." ids).
func _listed_translations() -> PackedStringArray:
	var out := PackedStringArray()
	var value: Variant = ProjectSettings.get_setting(TRANSLATIONS_SETTING, PackedStringArray())
	if value is PackedStringArray or value is Array:
		for entry in value:
			out.append(_autoload_target(str(entry)))
	return out


# Adds the .po files of res://ui/i18n/ to the project's translations. Returns true when the setting changed.
func _add_translations() -> bool:
	var wanted := _translation_files()
	if wanted.is_empty():
		return false
	var listed := _listed_translations()
	var next := PackedStringArray()
	var value: Variant = ProjectSettings.get_setting(TRANSLATIONS_SETTING, PackedStringArray())
	if value is PackedStringArray or value is Array:
		for entry in value:
			next.append(str(entry))
	var changed := false
	for path in wanted:
		if not listed.has(path):
			next.append(path)
			changed = true
	if changed:
		ProjectSettings.set_setting(TRANSLATIONS_SETTING, next)
	return changed


# Takes this addon's .po files out of the project's translations again (disabling the plugin).
func _remove_translations() -> void:
	var value: Variant = ProjectSettings.get_setting(TRANSLATIONS_SETTING, PackedStringArray())
	if not (value is PackedStringArray or value is Array):
		return
	var keep := PackedStringArray()
	var changed := false
	for entry in value:
		var path := _autoload_target(str(entry))
		if path.begins_with(TRANSLATIONS_DIR + "/") and path.ends_with(".po"):
			changed = true
		else:
			keep.append(str(entry))
	if changed:
		ProjectSettings.set_setting(TRANSLATIONS_SETTING, keep)
		ProjectSettings.save()


func _add_action(action: String, strings: Variant) -> bool:
	var key := "input/" + action
	if ProjectSettings.has_setting(key):
		return false
	var events: Array = []
	var bindings_script: Script = null
	if ResourceLoader.exists(BINDINGS_PATH):
		bindings_script = load(BINDINGS_PATH) as Script
	if bindings_script != null and bindings_script.has_method("string_to_event"):
		for text in strings:
			var event: Variant = bindings_script.call("string_to_event", String(text))
			if event is InputEvent:
				events.append(event)
	ProjectSettings.set_setting(key, {"deadzone": 0.5, "events": events})
	return true


func _load_config() -> Resource:
	var path := str(ProjectSettings.get_setting(CONFIG_SETTING, DEFAULT_CONFIG))
	if path.is_empty() or not ResourceLoader.exists(path):
		return null
	return load(path) as Resource


func _use_kit_theme() -> void:
	var config := _load_config()
	var theme: Theme = null
	if config != null:
		theme = config.get("theme") as Theme
	if theme == null or theme.resource_path.is_empty():
		push_warning("Bevelsmith UI: no kit theme found. Set the config file (Project Settings > Bevelsmith UI > Config) to your bevelsmith_ui_config.tres first.")
		return
	ProjectSettings.set_setting("gui/theme/custom", theme.resource_path)
	ProjectSettings.set_setting("rendering/textures/canvas_textures/default_texture_filter", 0)
	ProjectSettings.save()
	print("Bevelsmith UI: the project theme is now ", theme.resource_path, " (nearest filtering on).")


# ---- check my UI / make a screen (Phase 5b) ------------------------------------------------------------------

func _headless() -> bool:
	return DisplayServer.get_name() == "headless"


func _kit_config_path() -> String:
	var path := str(ProjectSettings.get_setting(CONFIG_SETTING, DEFAULT_CONFIG))
	if not path.is_empty() and ResourceLoader.exists(path):
		return path
	return ""


func _new_checker() -> RefCounted:
	var checker: RefCounted = UICheck.new()
	var theme: Theme = null
	var config := _load_config()
	if config != null:
		theme = config.get("theme") as Theme
		checker.config_path = _kit_config_path()
	if theme == null:
		var custom := str(ProjectSettings.get_setting("gui/theme/custom", ""))
		if not custom.is_empty() and ResourceLoader.exists(custom):
			theme = load(custom) as Theme
	checker.kit_theme = theme
	return checker


func _scene_paths(dir_path: String, out: Array) -> void:
	var dir := DirAccess.open(dir_path)
	if dir == null:
		return
	for sub in dir.get_directories():
		if sub.begins_with("."):
			continue
		var full := dir_path.path_join(sub)
		if full == "res://addons":
			continue
		_scene_paths(full, out)
	for f in dir.get_files():
		if f.ends_with(".tscn"):
			out.append(dir_path.path_join(f))


## Findings for the project settings and the open scene (or every scene when all_scenes). A coroutine: await it.
func check_ui(all_scenes: bool = false) -> Array:
	if UICheck == null:
		return []
	var checker := _new_checker()
	var vp: Vector2 = UICheck.project_viewport_size()
	var findings: Array = checker.check_project()
	var root := EditorInterface.get_edited_scene_root()
	if root != null:
		if root.scene_file_path.is_empty():
			# A scene that was never saved has no path: its fixes could later land in another open scene, so they
			# wait until it is saved.
			for f in checker.check_scene(root, UNSAVED_SCENE, vp):
				var d: Dictionary = f
				if bool(d.get("fixable", false)):
					d["fixable"] = false
					d["safe"] = false
					d["detail"] = String(d.get("detail", "")) + " Save the scene to use the fix."
				findings.append(d)
		else:
			findings.append_array(checker.check_scene(root, root.scene_file_path, vp))
	if all_scenes:
		var paths: Array = []
		_scene_paths("res://", paths)
		for path in paths:
			if root != null and String(path) == root.scene_file_path:
				continue
			var packed := load(path) as PackedScene
			if packed == null:
				continue
			var inst := packed.instantiate()
			if inst == null:
				continue
			var holder := SubViewport.new()
			holder.size = Vector2i(vp)
			holder.render_target_update_mode = SubViewport.UPDATE_DISABLED
			# Under the editor's scene viewport, so the scene is laid out with the project's theme and fonts: anywhere
			# else in the editor it would get the editor's own theme (wrong font sizes, false off-screen findings).
			EditorInterface.get_editor_viewport_2d().add_child(holder)
			holder.add_child(inst)
			await get_tree().process_frame
			await get_tree().process_frame
			findings.append_array(checker.check_scene(inst, String(path), vp))
			holder.queue_free()
	return findings


func _set_setting_value(key: String, value: Variant) -> void:
	if value == null:
		ProjectSettings.clear(key)
	else:
		ProjectSettings.set_setting(key, value)
	ProjectSettings.save()


func _set_resource_value(path: String, property: String, value: Variant) -> void:
	var res := load(path) as Resource
	if res != null:
		res.set(property, value)
		ResourceSaver.save(res, path)


func _set_node_value(node: Object, property: String, value: Variant) -> void:
	UICheck.set_property(node, property, value)


## Applies one fix with undo. Scene fixes only work for the open scene.
func fix(finding: Dictionary) -> bool:
	return fix_all([finding]) > 0


## Applies the fixes of several findings as ONE undo step; returns how many findings were fixed.
func fix_all(findings: Array) -> int:
	if UICheck == null:
		return 0
	var root := EditorInterface.get_edited_scene_root()
	var checker := _new_checker()
	var count := 0
	var all_changes: Array = []
	for f in findings:
		var d: Dictionary = f
		if not bool(d.get("fixable", false)):
			continue
		var scene := String(d.get("scene", ""))
		var changes: Array = checker.fix_changes(d, root)
		if changes.is_empty():
			continue
		# Node fixes need their scene open; settings and config-file fixes (auto pause) work from anywhere.
		var touches_nodes := false
		for ch in changes:
			if (ch as Dictionary).has("node"):
				touches_nodes = true
		if touches_nodes and (root == null or scene.is_empty() or scene != root.scene_file_path):
			continue
		all_changes.append_array(changes)
		count += 1
	if count == 0:
		return 0
	var ur := get_undo_redo()
	var has_scene := false
	for ch in all_changes:
		if (ch as Dictionary).has("node"):
			has_scene = true
	if has_scene and root != null:
		ur.create_action("Bevelsmith UI: fix", UndoRedo.MERGE_DISABLE, root)
	else:
		ur.create_action("Bevelsmith UI: fix")
	for ch in all_changes:
		var c: Dictionary = ch
		if c.has("setting"):
			ur.add_do_method(self, "_set_setting_value", c["setting"], c["new"])
			ur.add_undo_method(self, "_set_setting_value", c["setting"], c["old"])
		elif c.has("resource"):
			ur.add_do_method(self, "_set_resource_value", c["resource"], c["property"], c["new"])
			ur.add_undo_method(self, "_set_resource_value", c["resource"], c["property"], c["old"])
		elif c.has("node") and root != null:
			var node := root.get_node_or_null(c["node"])
			if node == null:
				continue
			ur.add_do_method(self, "_set_node_value", node, c["property"], c["new"])
			ur.add_undo_method(self, "_set_node_value", node, c["property"], c["old"])
	ur.commit_action()
	return count


## Adds a BevelScreenHelper to the menu (the target, or the selection / scene root). Returns it, or null.
func make_screen(target: Control = null) -> Node:
	if MakeScreen == null:
		return null
	var root := EditorInterface.get_edited_scene_root()
	if target == null:
		target = MakeScreen.target_for(EditorInterface.get_selection().get_selected_nodes(), root)
	var p: Dictionary = MakeScreen.plan(target)
	if not bool(p["ok"]):
		push_warning("Bevelsmith UI: " + String(p["message"]))
		return null
	var helper: Node = MakeScreen.make_helper(target, p)
	if helper == null:
		return null
	# The helper must be owned by the scene the target is saved in, or it isn't saved with it.
	var scene_root: Node = target.owner if target.owner != null else target
	if root != null and (target == root or root.is_ancestor_of(target)):
		scene_root = root
	var ur := get_undo_redo()
	ur.create_action("Bevelsmith UI: make this menu a screen", UndoRedo.MERGE_DISABLE, scene_root)
	ur.add_do_method(target, "add_child", helper)
	ur.add_do_property(helper, "owner", scene_root)
	ur.add_do_reference(helper)
	ur.add_undo_method(target, "remove_child", helper)
	ur.commit_action()
	if not _headless():
		var sel := EditorInterface.get_selection()
		sel.clear()
		sel.add_node(helper)
		var back := p["back_button"] as BaseButton
		var focus := p["default_focus"] as Control
		var cancel_text := "Cancel (Esc / B) closes the menu."
		if back != null:
			cancel_text = "Cancel (Esc / B) presses " + str(back.name) + "."
		var focus_text := "The first focus goes to the first focusable control."
		if focus != null:
			focus_text = "The first focus goes to " + str(focus.name) + "."
		var dlg := AcceptDialog.new()
		dlg.title = "Bevelsmith UI"
		dlg.dialog_text = "Added a BevelScreen helper to " + str(target.name) + ".\n\n" + cancel_text + "\n" \
			+ focus_text + "\nPausing the game is off.\n\nChange any of this in the Inspector."
		dlg.confirmed.connect(dlg.queue_free)
		dlg.canceled.connect(dlg.queue_free)
		EditorInterface.get_base_control().add_child(dlg)
		dlg.popup_centered()
	return helper


func select_finding_node(scene: String, path: NodePath) -> void:
	var root := EditorInterface.get_edited_scene_root()
	if root == null or root.scene_file_path != scene:
		EditorInterface.open_scene_from_path(scene)
		await get_tree().process_frame
		await get_tree().process_frame
		root = EditorInterface.get_edited_scene_root()
	if root == null:
		return
	var node := root.get_node_or_null(path)
	if node != null:
		var sel := EditorInterface.get_selection()
		sel.clear()
		sel.add_node(node)
		EditorInterface.edit_node(node)


func _open_check_window() -> void:
	if _headless():
		return
	if _dialog == null or not is_instance_valid(_dialog):
		_dialog = CheckDialog.new()
		EditorInterface.get_base_control().add_child(_dialog)
		_dialog.call("setup", self)
	_dialog.popup_centered()


func _make_screen_from_menu() -> void:
	make_screen()
