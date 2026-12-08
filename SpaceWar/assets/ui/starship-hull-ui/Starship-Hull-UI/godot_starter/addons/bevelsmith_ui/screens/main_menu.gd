@tool
extends "res://addons/bevelsmith_ui/screens/bevel_screen.gd"
## Main menu: title, subtitle and a list of buttons. Every option below is editable in the Inspector.

signal continue_requested
signal new_game_requested
signal load_requested
signal quit_requested

@export var title: String = "":
	set(v):
		title = v
		_apply_texts()
@export var subtitle: String = "":
	set(v):
		subtitle = v
		_apply_texts()
## 0 left, 1 centre, 2 right, 3 bottom
@export_enum("Left", "Centre", "Right", "Bottom") var layout: int = 1:
	set(v):
		layout = v
		_apply_layout()
@export var framed: bool = true:
	set(v):
		framed = v
		_apply_framed()
@export var show_continue: bool = true:
	set(v):
		show_continue = v
		_apply_buttons()
@export var show_new_game: bool = true:
	set(v):
		show_new_game = v
		_apply_buttons()
@export var show_load: bool = false:
	set(v):
		show_load = v
		_apply_buttons()
@export var show_options: bool = true:
	set(v):
		show_options = v
		_apply_buttons()
@export var show_credits: bool = false:
	set(v):
		show_credits = v
		_apply_buttons()
@export var show_quit: bool = true:
	set(v):
		show_quit = v
		_apply_buttons()
## Scene opened by New game / Continue. Empty uses the BevelUI config's game scene.
@export_file("*.tscn") var game_scene: String = ""

var _connected: bool = false
var _fit_base: Dictionary = {}  # the scene's margins and gaps, restored before each fit


func _init() -> void:
	super()
	pauses_game = false
	closes_on_cancel = false


func _ready() -> void:
	_apply_all()
	if Engine.is_editor_hint():
		return
	super._ready()
	_connect_buttons()
	visibility_changed.connect(_refresh)
	for b in _all_buttons():
		b.visibility_changed.connect(_update_focus_wrap)
	_refresh()


func _on_open(_opts: Dictionary) -> void:
	_refresh()


func _all_buttons() -> Array[Button]:
	var out: Array[Button] = []
	for n in ["Continue", "NewGame", "Load", "Options", "Credits", "Quit"]:
		var b := get_node_or_null("%" + n) as Button
		if b != null:
			out.append(b)
	return out


func _connect_buttons() -> void:
	if _connected:
		return
	_connected = true
	var map := {
		"Continue": _on_continue,
		"NewGame": _on_new_game,
		"Load": _on_load,
		"Options": _on_options,
		"Credits": _on_credits,
		"Quit": _on_quit,
	}
	for n in map:
		var b := get_node_or_null("%" + n) as Button
		if b != null:
			b.pressed.connect(map[n])


func _apply_all() -> void:
	_apply_texts()
	_apply_layout()
	_apply_framed()
	_apply_buttons()
	_apply_version()


func _resolve_title() -> String:
	if title != "":
		return title
	if not Engine.is_editor_hint() and BevelUI.config.game_title != "":
		return BevelUI.config.game_title
	return str(ProjectSettings.get_setting("application/config/name", ""))


func _resolve_subtitle() -> String:
	if subtitle != "":
		return subtitle
	if not Engine.is_editor_hint():
		return BevelUI.config.subtitle
	return ""


func _apply_texts() -> void:
	if not is_node_ready():
		return
	var t := get_node_or_null("%Title") as Label
	if t != null:
		t.text = _resolve_title()
	var s := get_node_or_null("%Subtitle") as Label
	if s != null:
		var st := _resolve_subtitle()
		s.text = st
		s.visible = st != ""


func _apply_version() -> void:
	var v := get_node_or_null("%Version") as Label
	if v == null:
		return
	var ver := str(ProjectSettings.get_setting("application/config/version", ""))
	if not ver.is_empty():
		v.text = ver
	v.visible = not v.text.is_empty()


func _apply_layout() -> void:
	if not is_node_ready():
		return
	var column := get_node_or_null("%Column") as Control
	if column == null:
		return
	var h := Control.SIZE_SHRINK_BEGIN
	var align := HORIZONTAL_ALIGNMENT_LEFT
	match layout:
		1:
			h = Control.SIZE_SHRINK_CENTER
			align = HORIZONTAL_ALIGNMENT_CENTER
		2:
			h = Control.SIZE_SHRINK_END
			align = HORIZONTAL_ALIGNMENT_RIGHT
		3:
			h = Control.SIZE_SHRINK_CENTER
			align = HORIZONTAL_ALIGNMENT_CENTER
	column.size_flags_horizontal = h
	column.size_flags_vertical = Control.SIZE_SHRINK_END if layout == 3 else Control.SIZE_SHRINK_CENTER
	var buttons := get_node_or_null("%Buttons") as BoxContainer
	if buttons != null:
		buttons.vertical = layout != 3
	for n in ["Title", "Subtitle"]:
		var l := get_node_or_null("%" + n) as Label
		if l != null:
			l.horizontal_alignment = align
	_update_focus_wrap()


func _apply_framed() -> void:
	if not is_node_ready():
		return
	var panel := get_node_or_null("%Panel") as PanelContainer
	if panel == null:
		return
	if framed:
		panel.remove_theme_stylebox_override("panel")
	else:
		panel.add_theme_stylebox_override("panel", StyleBoxEmpty.new())


func _apply_buttons() -> void:
	if not is_node_ready():
		return
	var flags := {
		"Continue": show_continue,
		"NewGame": show_new_game,
		"Load": show_load,
		"Options": show_options,
		"Credits": show_credits,
		"Quit": show_quit and not OS.has_feature("web"),
	}
	for n in flags:
		var b := get_node_or_null("%" + n) as Button
		if b != null:
			b.visible = flags[n]
	_update_focus_wrap()


func _notification(what: int) -> void:
	# Covered screens are frozen, not hidden: a language switched in Options on top of the menu must re-fit it.
	if what == NOTIFICATION_TRANSLATION_CHANGED and not Engine.is_editor_hint() and is_node_ready():
		_fit_to_viewport.call_deferred()


func _refresh() -> void:
	if Engine.is_editor_hint() or not is_node_ready():
		return
	var cont := get_node_or_null("%Continue") as Button
	if cont != null:
		cont.disabled = not BevelUI.has_save()
	_update_focus_wrap()
	_fit_to_viewport.call_deferred()


# Small base resolutions (320x180) with thick-bordered kits or long game names can make the menu bigger than the
# screen. Width first: smaller side margins, then none, then the title and subtitle broken into lines at word gaps.
# Then height: outer margins, the gaps, the subtitle, and as a last resort a normal-size title (re-broken for its new
# size). The scene's own values and the full texts are the starting point every time, so a bigger window or fewer
# buttons gets the roomy layout back. The editor preview (screenpreview.ts mainMenu) takes the same steps.

func _fit_to_viewport() -> void:
	if Engine.is_editor_hint() or not is_inside_tree():
		return
	var margin := get_node_or_null("%Margin") as MarginContainer
	var column := get_node_or_null("%Column") as Control
	var buttons := get_node_or_null("%Buttons") as Control
	var sub := get_node_or_null("%Subtitle") as Label
	var title_label := get_node_or_null("%Title") as Label
	if margin == null or column == null:
		return
	if not get_viewport().size_changed.is_connected(_fit_to_viewport):
		get_viewport().size_changed.connect(_fit_to_viewport)
	if _fit_base.is_empty():
		_fit_base = {
			"left": margin.get_theme_constant("margin_left"),
			"right": margin.get_theme_constant("margin_right"),
			"top": margin.get_theme_constant("margin_top"),
			"bottom": margin.get_theme_constant("margin_bottom"),
			"column": column.get_theme_constant("separation"),
			"buttons": buttons.get_theme_constant("separation") if buttons != null else 0,
			"title": title_label.get_theme_font_size("font_size") if title_label != null else 0,
		}
	margin.add_theme_constant_override("margin_left", _fit_base["left"])
	margin.add_theme_constant_override("margin_right", _fit_base["right"])
	margin.add_theme_constant_override("margin_top", _fit_base["top"])
	margin.add_theme_constant_override("margin_bottom", _fit_base["bottom"])
	column.add_theme_constant_override("separation", _fit_base["column"])
	if buttons != null:
		buttons.add_theme_constant_override("separation", _fit_base["buttons"])
	var full_title := _resolve_title()
	var full_sub := _resolve_subtitle()
	if title_label != null:
		title_label.text = full_title
		title_label.add_theme_font_size_override("font_size", _fit_base["title"])
	if sub != null:
		sub.text = full_sub
		sub.visible = full_sub != ""
	var screen := get_viewport_rect().size
	var wrap_title := false
	for step in 3:
		if margin.get_combined_minimum_size().x <= screen.x:
			break
		match step:
			0:
				margin.add_theme_constant_override("margin_left", mini(_fit_base["left"], int(BevelUI.px(4))))
				margin.add_theme_constant_override("margin_right", mini(_fit_base["right"], int(BevelUI.px(4))))
			1:
				margin.add_theme_constant_override("margin_left", 0)
				margin.add_theme_constant_override("margin_right", 0)
			2:
				wrap_title = true
				if title_label != null:
					title_label.text = _break_lines(title_label, full_title, screen.x)
				if sub != null:
					sub.text = _break_lines(sub, full_sub, screen.x)
	var available := screen.y
	for step in 7:
		if margin.get_combined_minimum_size().y <= available:
			break
		match step:
			0:
				margin.add_theme_constant_override("margin_top", mini(_fit_base["top"], int(BevelUI.px(4))))
				margin.add_theme_constant_override("margin_bottom", mini(_fit_base["bottom"], int(BevelUI.px(4))))
			1:
				column.add_theme_constant_override("separation", mini(_fit_base["column"], int(BevelUI.px(2))))
			2:
				if buttons != null:
					buttons.add_theme_constant_override("separation", mini(_fit_base["buttons"], int(BevelUI.px(1))))
			3:
				margin.add_theme_constant_override("margin_top", 0)
				margin.add_theme_constant_override("margin_bottom", 0)
			4:
				if sub != null:
					sub.visible = false
			5:
				if buttons != null:
					buttons.add_theme_constant_override("separation", 0)
			6:
				# The pixel font's own size (whole multiples stay crisp).
				if title_label != null:
					title_label.add_theme_font_size_override("font_size", get_theme_font_size("font_size", &"Label"))
					if wrap_title:
						title_label.text = _break_lines(title_label, full_title, screen.x)
	# A control grown past its anchors by its minimum size doesn't shrink back by itself in the same frame: re-anchor
	# it so it takes the screen's size again (its offsets are 0 in the scene).
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)


# Greedy word wrap measured by the label itself (its font, size and shadow), so the minimum size is exact in the same
# frame (autowrap would need a layout pass first). A single word wider than max_w stays on its own line.
func _break_lines(l: Label, full: String, max_w: float) -> String:
	var lines: PackedStringArray = []
	var line := ""
	for word in full.split(" ", false):
		var next: String = word if line == "" else line + " " + word
		l.text = next
		if line != "" and l.get_minimum_size().x > max_w:
			lines.append(line)
			line = word
		else:
			line = next
	if line != "":
		lines.append(line)
	var out := "\n".join(lines)
	l.text = out
	return out


func _update_focus_wrap() -> void:
	if not is_node_ready():
		return
	var list: Array = []
	var new_game := get_node_or_null("%NewGame") as Button
	var cont := get_node_or_null("%Continue") as Button
	for b in _all_buttons():
		if b.visible and not b.disabled:
			list.append(b)
		b.focus_neighbor_top = NodePath()
		b.focus_neighbor_bottom = NodePath()
		b.focus_neighbor_left = NodePath()
		b.focus_neighbor_right = NodePath()
	if cont != null and cont.visible and not cont.disabled:
		default_focus = cont
	elif new_game != null and new_game.visible:
		default_focus = new_game
	elif not list.is_empty():
		default_focus = list[0]
	else:
		default_focus = null
	if Engine.is_editor_hint() or list.size() < 2:
		return
	if layout == 3:
		BevelUI.focus.wrap_horizontal(list)
	else:
		BevelUI.focus.wrap_vertical(list)


func _on_continue() -> void:
	if not continue_requested.get_connections().is_empty():
		continue_requested.emit()
		return
	if BevelUI.saves != null and BevelUI.saves.has_any():
		BevelUI.saves.continue_game(game_scene)
		return
	_start_game()


func _on_new_game() -> void:
	if not new_game_requested.get_connections().is_empty():
		new_game_requested.emit()
		return
	# A new game autosaves into the autosave slot: if that holds a save, a mis-click would lose it. Ask first.
	var autosave: Dictionary = {}
	if BevelUI.saves != null:
		autosave = BevelUI.saves.slot_info(0)  # slot 0 is the autosave slot
	if BevelUI.config.autosave_slot and bool(autosave.get("exists", false)) \
			and BevelUI.screens.has_screen("confirm"):
		var ok: bool = await BevelUI.confirm(tr("Start a new game?"), tr("Your autosave will be replaced."), tr("New game"), tr("Cancel"), true)
		if not ok:
			return
	if BevelUI.saves != null:
		BevelUI.saves.start_new()
	_start_game()


func _start_game() -> void:
	var path: String = game_scene if game_scene != "" else BevelUI.config.game_scene
	if path == "":
		BevelUI.toast(tr("Set Game Scene on the main menu"))
		return
	BevelUI.screens.change_scene(path)


func _on_load() -> void:
	if not load_requested.get_connections().is_empty():
		load_requested.emit()
		return
	if BevelUI.screens.has_screen("save_slots"):
		BevelUI.screens.push("save_slots", {"mode": "load"})


func _on_options() -> void:
	BevelUI.screens.push("settings")


func _on_credits() -> void:
	BevelUI.screens.push("credits")


func _on_quit() -> void:
	if not quit_requested.get_connections().is_empty():
		quit_requested.emit()
		return
	BevelUI.quit_game()
