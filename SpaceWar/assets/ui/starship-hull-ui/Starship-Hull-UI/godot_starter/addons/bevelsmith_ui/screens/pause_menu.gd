@tool
extends "res://addons/bevelsmith_ui/screens/bevel_screen.gd"
## Pause menu: Resume, Options, Main menu, Quit.

@export var show_save: bool = true:
	set(v):
		show_save = v
		_apply_buttons()
@export var show_options: bool = true:
	set(v):
		show_options = v
		_apply_buttons()
@export var show_main_menu: bool = true:
	set(v):
		show_main_menu = v
		_apply_buttons()
@export var show_quit: bool = true:
	set(v):
		show_quit = v
		_apply_buttons()
@export var confirm_main_menu: bool = true
@export var confirm_quit: bool = true

var _busy: bool = false


func _ready() -> void:
	_apply_buttons()
	if Engine.is_editor_hint():
		return
	super._ready()
	_connect("Resume", _on_resume)
	_connect("Save", _on_save)
	_connect("Options", _on_options)
	_connect("MainMenu", _on_main_menu)
	_connect("Quit", _on_quit)
	for b in _buttons():
		b.visibility_changed.connect(_update_focus)
	_update_focus()


func _connect(n: String, cb: Callable) -> void:
	var b := get_node_or_null("%" + n) as Button
	if b != null:
		b.pressed.connect(cb)


func _buttons() -> Array[Button]:
	var out: Array[Button] = []
	for n in ["Resume", "Save", "Options", "MainMenu", "Quit"]:
		var b := get_node_or_null("%" + n) as Button
		if b != null:
			out.append(b)
	return out


func _apply_buttons() -> void:
	if not is_node_ready():
		return
	var can_save := show_save
	if not Engine.is_editor_hint():
		can_save = show_save and BevelUI.screens.has_screen("save_slots") and BevelUI.saves != null and BevelUI.saves.gather.is_valid()
	var flags := {
		"Save": can_save,
		"Options": show_options,
		"MainMenu": show_main_menu,
		"Quit": show_quit and not OS.has_feature("web"),
	}
	for n in flags:
		var b := get_node_or_null("%" + n) as Button
		if b != null:
			b.visible = flags[n]
	_update_focus()


func _update_focus() -> void:
	if not is_node_ready():
		return
	var list: Array = []
	for b in _buttons():
		b.focus_neighbor_top = NodePath()
		b.focus_neighbor_bottom = NodePath()
		if b.visible and not b.disabled:
			list.append(b)
	var resume := get_node_or_null("%Resume") as Button
	default_focus = resume if resume != null and resume.visible else (list[0] if not list.is_empty() else null)
	if not Engine.is_editor_hint() and list.size() > 1:
		BevelUI.focus.wrap_vertical(list)


func _on_resume() -> void:
	close()


func _on_open(_opts: Dictionary) -> void:
	# The game may have set BevelUI.saves.gather since the scene was built.
	_apply_buttons()


func _on_save() -> void:
	BevelUI.screens.push("save_slots", {"mode": "save"})


func _on_options() -> void:
	BevelUI.screens.push("settings")


func _on_main_menu() -> void:
	if _busy:
		return
	_busy = true
	var ok := true
	if confirm_main_menu:
		ok = await BevelUI.confirm(tr("Quit to the main menu?"), tr("Unsaved progress is lost."), tr("Main menu"), tr("Cancel"), true)
	_busy = false
	if ok:
		BevelUI.screens.change_scene(BevelUI.config.main_menu_scene)


func _on_quit() -> void:
	if _busy:
		return
	_busy = true
	var ok := true
	if confirm_quit:
		ok = await BevelUI.confirm(tr("Quit the game?"), tr("Unsaved progress is lost."), tr("Quit"), tr("Cancel"), true)
	_busy = false
	if ok:
		BevelUI.quit_game()
