@tool
extends "res://addons/bevelsmith_ui/screens/bevel_screen.gd"
## Options screen. Setting rows are built at runtime from BevelUI.settings, control rows from BevelUI.input.
## The blocks between the "bevelsmith:full" marker lines are the Controls tab (key rebinding): the lite addon of the
## UI packs and the demo kits ships without them (src/export/godot-ui/index.ts stripFullOnly).

const SettingRow := preload("res://addons/bevelsmith_ui/screens/setting_row.gd")

const BUILTIN_TABS: Array[String] = ["video", "audio", "gameplay"]

@export var show_video: bool = true:
	set(v):
		show_video = v
		_apply_tabs()
@export var show_audio: bool = true:
	set(v):
		show_audio = v
		_apply_tabs()
@export var show_gameplay: bool = true:
	set(v):
		show_gameplay = v
		_apply_tabs()

var _tab_rows: Dictionary = {}      # tab name -> VBoxContainer holding the rows
var _tab_ctl: Dictionary = {}       # tab name -> tab control (the ScrollContainer)
var _tab_entries: Dictionary = {}   # tab name -> Array of row entries
var _tab_keys: Dictionary = {}      # tab name -> Array of setting keys currently built
var _entries: Dictionary = {}       # setting key -> row entry
var _rebuild_queued: bool = false
var _dirty: bool = false
var _fit_margin: int = -1           # the scene's own outer margin, the starting point of every fit


func _ready() -> void:
	_set_titles()
	_apply_tabs()
	if Engine.is_editor_hint():
		return
	super._ready()
	_collect_builtin_tabs()
	_keep_ring_room()
	_build_settings_rows()
	var tabs := _tabs()
	if tabs != null:
		tabs.tab_changed.connect(_on_tab_changed)
	var back := get_node_or_null("%Back") as Button
	if back != null:
		back.pressed.connect(close)
	BevelUI.settings.setting_changed.connect(_on_setting_changed)
	_apply_tabs()
	_update_wraps()
	_update_default_focus()
	_fit_to_viewport.call_deferred()


func _notification(what: int) -> void:
	# The language was switched (maybe by this very screen): the texts built in code are rebuilt in the new language.
	if what == NOTIFICATION_TRANSLATION_CHANGED and not Engine.is_editor_hint() and is_node_ready():
		_retranslate.call_deferred()


func _retranslate() -> void:
	if not is_inside_tree():
		return
	_set_titles()
	var tabs := _tabs()
	if tabs != null:
		for tab in _tab_ctl:
			if not BUILTIN_TABS.has(tab) and tab != "controls":
				tabs.set_tab_title(tabs.get_tab_idx_from_control(_tab_ctl[tab] as Control), tr(str(tab).capitalize()))
	for tab in BevelUI.settings.tabs():
		if tab != "controls":
			_build_tab(tab)
	_update_wraps()
	_update_default_focus()
	_fit_to_viewport.call_deferred()


func _on_open(_opts: Dictionary) -> void:
	for key in _entries:
		SettingRow.set_control_value(_entries[key], BevelUI.settings.get_value(key))
	_rebuild_if_changed()
	_apply_tabs()
	_update_wraps()
	_update_default_focus()
	_fit_to_viewport.call_deferred()


# Small base resolutions (320x180) with thick-framed kits (Iron Forge's corner screws) can make the Options box wider
# than the screen: its frame and the tab area's frame both add their padding. Tighten in steps until it fits: smaller
# outer margins, then no outer frame (the tab area keeps its own) with the margins tried again. A step fits only when
# every tab's scroll area also shows its first row (_fits). Every fit starts from the scene's own values, so a bigger
# window or another language gets the roomy layout back. The editor preview (screenpreview.ts settings) takes the same
# steps (it draws drop-downs at one width, so the last resort below has no counterpart there).

func _fit_to_viewport() -> void:
	if Engine.is_editor_hint() or not is_inside_tree():
		return
	var margin := get_node_or_null("%Margin") as MarginContainer
	var panel := get_node_or_null("%Panel") as PanelContainer
	if margin == null:
		return
	if not get_viewport().size_changed.is_connected(_fit_to_viewport):
		get_viewport().size_changed.connect(_fit_to_viewport)
	if _fit_margin < 0:
		_fit_margin = margin.get_theme_constant("margin_left")
	# The tab area is as wide as its widest tab, not just the open one: a tab opened later (the Gameplay tab with its
	# language names) must fit the step chosen here too, and the frame must not change when the player switches tabs.
	var tabs := _tabs()
	if tabs != null:
		tabs.use_hidden_tabs_for_min_size = true
	var available := get_viewport_rect().size
	# The last step keeps the focus frame's reach (not 0): with the outer frame gone, Back and the tabs would otherwise
	# touch the screen's edge and their focus frame would be cut by it.
	var ring: Array = BevelUI.focus.ring_room(margin)
	var edge := int(maxf(maxf(float(ring[0]), float(ring[1])), maxf(float(ring[2]), float(ring[3]))))
	var margins: Array[int] = [_fit_margin, mini(_fit_margin, int(BevelUI.px(4))), mini(_fit_margin, edge)]
	# Last resort, tried after every margin step: drop-downs stop growing to their longest entry (a long language name
	# or German text size) and cut their shown text instead; their list still shows every entry in full.
	for compact in [false, true]:
		_set_compact_options(compact)
		for outer in [true, false]:
			if panel != null:
				if outer:
					panel.remove_theme_stylebox_override("panel")
				else:
					panel.add_theme_stylebox_override("panel", StyleBoxEmpty.new())
			for m in margins:
				_set_outer_margin(margin, m)
				if _fits(margin, available):
					margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
					_reveal_focus()
					return
			if panel == null:
				break
	# Nothing fits: keep the smallest layout.
	margin.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_reveal_focus()


# The scroll areas changed size: the focused row (taken while the screen was still at its scene size, when a scroll area
# may have been a few pixels tall and scrolled to show it) shows again with its focus frame.
func _reveal_focus() -> void:
	var f := get_viewport().gui_get_focus_owner()
	if f != null and is_ancestor_of(f):
		BevelUI.focus.reveal_soon(f)


# A layout fits when the whole box fits across and down AND every tab's scroll area shows at least its first row. The
# scroll areas have (almost) no minimum height of their own, so the box's minimum size alone would accept a tab area
# a few pixels tall on a wide, short screen (21:9 with "fill wider screens").
func _fits(margin: MarginContainer, available: Vector2) -> bool:
	var need := margin.get_combined_minimum_size()
	if need.x > available.x or need.y > available.y:
		return false
	var tabs := _tabs()
	if tabs == null:
		return true
	# The tab area takes all the height the rest of the box leaves; the tallest tab's own minimum is part of `need`.
	var tallest := 0.0
	for i in tabs.get_tab_count():
		var ctl := tabs.get_tab_control(i)
		if ctl != null:
			tallest = maxf(tallest, ctl.get_combined_minimum_size().y)
	var area := available.y - (need.y - tallest)
	for i in tabs.get_tab_count():
		if tabs.is_tab_hidden(i):
			continue
		var sc := tabs.get_tab_control(i) as ScrollContainer
		if sc != null and area < first_row_need(sc):
			return false
	return true


## The height a tab's scroll area needs to show its content from the top down to the bottom of the first row that takes
## focus (for Controls: the column header and the first action), with the room the content keeps around its rows, plus
## the scroll area's own frame. The fit and the selftest use it.
func first_row_need(sc: ScrollContainer) -> float:
	var frame := 0.0
	var box := sc.get_theme_stylebox("panel")
	if box != null:
		frame = box.get_margin(SIDE_TOP) + box.get_margin(SIDE_BOTTOM)
	var content: Control = null
	for c in sc.get_children():
		if c is Control and not (c is ScrollBar) and (c as Control).visible:
			content = c
			break
	if content == null:
		return frame
	var inset := 0.0
	var holder: Control = content
	if content is MarginContainer:
		inset = content.get_theme_constant("margin_top") + content.get_theme_constant("margin_bottom")
		holder = null
		for c in content.get_children():
			if c is Control and (c as Control).visible:
				holder = c
				break
		if holder == null:
			return frame + inset
	return frame + inset + minf(holder.get_combined_minimum_size().y, _down_to_first_focus(holder))


# The minimum height from the top of a column of rows down to the bottom of its first row with a focusable control
# (nested columns are followed down); the whole column when it has none.
func _down_to_first_focus(column: Control) -> float:
	if not (column is VBoxContainer):
		return column.get_combined_minimum_size().y
	var sep := float(column.get_theme_constant("separation"))
	var y := 0.0
	var first := true
	for c in column.get_children():
		var row := c as Control
		if row == null or not row.visible:
			continue
		if not first:
			y += sep
		first = false
		if _takes_focus(row):
			return y + (_down_to_first_focus(row) if row is VBoxContainer else row.get_combined_minimum_size().y)
		y += row.get_combined_minimum_size().y
	return column.get_combined_minimum_size().y


# Like _can_focus, but for tabs that are not open (hidden by the tab container): only the nodes' own visibility counts.
func _takes_focus(node: Control) -> bool:
	if not node.visible:
		return false
	if node.focus_mode == Control.FOCUS_ALL and not (node is BaseButton and (node as BaseButton).disabled):
		return true
	for c in node.get_children():
		if c is Control and _takes_focus(c):
			return true
	return false


# The scroll areas clip: the margin around each tab's rows is as wide as the theme's focus frame, so the frame of the
# focused row is drawn in full (the scene's margins are a starting value for the editor).
func _keep_ring_room() -> void:
	var tabs := _tabs()
	if tabs == null:
		return
	for i in tabs.get_tab_count():
		var sc := tabs.get_tab_control(i)
		if sc == null:
			continue
		for c in sc.get_children():
			if c is MarginContainer:
				BevelUI.focus.keep_ring_room(c)


func _set_compact_options(on: bool) -> void:
	for key in _entries:
		var control := _entries[key]["control"] as OptionButton
		if control != null:
			control.fit_to_longest_item = not on
			control.clip_text = on


func _set_outer_margin(margin: MarginContainer, value: int) -> void:
	for side in ["margin_left", "margin_top", "margin_right", "margin_bottom"]:
		margin.add_theme_constant_override(side, value)


func _on_close() -> void:
	if _dirty:
		_dirty = false
		BevelUI.settings.save()


# ---------------------------------------------------------------- tabs

func _tabs() -> TabContainer:
	return get_node_or_null("%Tabs") as TabContainer


func _tab_control_of(node: Node) -> Control:
	var tabs := _tabs()
	if tabs == null or node == null:
		return null
	var n := node
	while n != null and n.get_parent() != tabs:
		n = n.get_parent()
	return n as Control


func _collect_builtin_tabs() -> void:
	for t in BUILTIN_TABS:
		var rows := get_node_or_null("%" + t.capitalize() + "Rows") as VBoxContainer
		if rows != null:
			_tab_rows[t] = rows
			_tab_ctl[t] = _tab_control_of(rows)


func _set_titles() -> void:
	var tabs := _tabs()
	if tabs == null:
		return
	var titles := {
		"VideoRows": tr("Video"),
		"AudioRows": tr("Audio"),
		"GameplayRows": tr("Gameplay"),
	}
	for n in titles:
		var ctl := _tab_control_of(get_node_or_null("%" + n))
		if ctl != null:
			var idx := tabs.get_tab_idx_from_control(ctl)
			if idx >= 0:
				tabs.set_tab_title(idx, titles[n])
	_set_label_text("Title", tr("Options"))


func _tab_wanted(ctl: Control) -> bool:
	var video := _tab_control_of(get_node_or_null("%VideoRows"))
	var audio := _tab_control_of(get_node_or_null("%AudioRows"))
	var gameplay := _tab_control_of(get_node_or_null("%GameplayRows"))
	var editor := Engine.is_editor_hint()
	if ctl == video:
		return show_video and (editor or (_tab_rows.has("video") and (_tab_rows["video"] as Control).get_child_count() > 0))
	if ctl == audio:
		return show_audio and (editor or (_tab_rows.has("audio") and (_tab_rows["audio"] as Control).get_child_count() > 0))
	if ctl == gameplay:
		return show_gameplay and (editor or (_tab_rows.has("gameplay") and (_tab_rows["gameplay"] as Control).get_child_count() > 0))
	if not editor:
		for t in _tab_ctl:
			if _tab_ctl[t] == ctl:
				return (_tab_rows[t] as Control).get_child_count() > 0
	return true


func _apply_tabs() -> void:
	if not is_node_ready():
		return
	var tabs := _tabs()
	if tabs == null:
		return
	var first_visible := -1
	for i in tabs.get_tab_count():
		var wanted := _tab_wanted(tabs.get_tab_control(i))
		tabs.set_tab_hidden(i, not wanted)
		if wanted and first_visible < 0:
			first_visible = i
	# current_tab is -1 until the TabContainer has picked one (e.g. while the screen is being built).
	if first_visible >= 0 and (tabs.current_tab < 0 or tabs.is_tab_hidden(tabs.current_tab)):
		tabs.current_tab = first_visible


func _on_tab_changed(_i: int) -> void:
	_update_wraps()
	_update_default_focus()


func _on_tab_switched(_index: int) -> void:
	_update_wraps()
	_update_default_focus()
	if not BevelUI.focus.using_mouse and default_focus != null:
		default_focus.grab_focus()


# ---------------------------------------------------------------- setting rows

func _rows_for(tab: String) -> VBoxContainer:
	if _tab_rows.has(tab):
		return _tab_rows[tab]
	var tabs := _tabs()
	if tabs == null:
		return null
	var sc := ScrollContainer.new()
	sc.name = tab.capitalize()
	sc.follow_focus = true
	sc.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	sc.process_mode = Node.PROCESS_MODE_ALWAYS
	# Room for the focus frame around the rows, as in the scene's own tabs (the scroll area clips).
	var room := MarginContainer.new()
	room.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	BevelUI.focus.keep_ring_room(room)
	var vb := VBoxContainer.new()
	vb.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	vb.add_theme_constant_override("separation", _row_separation())
	room.add_child(vb)
	sc.add_child(room)
	tabs.add_child(sc)
	tabs.set_tab_title(tabs.get_tab_idx_from_control(sc), tr(tab.capitalize()))
	_tab_rows[tab] = vb
	_tab_ctl[tab] = sc
	return vb


func _row_separation() -> int:
	for rows in _tab_rows.values():
		return (rows as Control).get_theme_constant("separation", "VBoxContainer")
	return int(BevelUI.px(4))


func _build_settings_rows() -> void:
	for tab in BevelUI.settings.tabs():
		if tab == "controls":
			continue
		_build_tab(tab)


func _build_tab(tab: String) -> void:
	var rows := _rows_for(tab)
	if rows == null:
		return
	var focused_key := ""
	for e in _tab_entries.get(tab, []):
		if (e["control"] as Control).has_focus():
			focused_key = e["key"]
		_entries.erase(e["key"])
	for c in rows.get_children():
		rows.remove_child(c)
		c.queue_free()
	var entries: Array = []
	var keys: Array = []
	for def in BevelUI.settings.definitions(tab):
		var entry: Dictionary = SettingRow.build(def, BevelUI.px(88))
		if entry.is_empty():
			continue
		_hook_entry(entry)
		rows.add_child(entry["row"])
		entries.append(entry)
		keys.append(entry["key"])
		_entries[entry["key"]] = entry
	_tab_entries[tab] = entries
	_tab_keys[tab] = keys
	if focused_key != "" and _entries.has(focused_key):
		(_entries[focused_key]["control"] as Control).grab_focus.call_deferred()


func _hook_entry(entry: Dictionary) -> void:
	var key: String = entry["key"]
	var control := entry["control"] as Control
	if control is CheckButton:
		(control as CheckButton).toggled.connect(func(on: bool) -> void: BevelUI.settings.set_value(key, on))
	elif control is HSlider:
		var s := control as HSlider
		s.value_changed.connect(func(v: float) -> void:
			var vl := entry["value_label"] as Label
			if vl != null:
				vl.text = SettingRow.format_number(v)
			_dirty = true
			BevelUI.settings.set_value(key, v, false))
		s.drag_ended.connect(func(_changed: bool) -> void: _save_if_dirty())
		s.focus_exited.connect(_save_if_dirty)
	elif control is OptionButton:
		(control as OptionButton).item_selected.connect(func(index: int) -> void:
			var opts: Array = (entry["def"] as Dictionary).get("options", [])
			if index >= 0 and index < opts.size():
				BevelUI.settings.set_value(key, opts[index]))


func _save_if_dirty() -> void:
	if _dirty:
		_dirty = false
		BevelUI.settings.save()


func _on_setting_changed(key: String, _value: Variant) -> void:
	if key.begins_with("input/"):
		return
	if _entries.has(key):
		SettingRow.set_control_value(_entries[key], BevelUI.settings.get_value(key))
	if not _rebuild_queued:
		_rebuild_queued = true
		_rebuild_if_changed.call_deferred()


func _rebuild_if_changed() -> void:
	_rebuild_queued = false
	if not is_inside_tree():
		return
	var changed := false
	var current_tabs: PackedStringArray = BevelUI.settings.tabs()
	for tab in current_tabs:
		if tab == "controls":
			continue
		var keys: Array = []
		for def in BevelUI.settings.definitions(tab):
			keys.append(str(def.get("key", "")))
		if not _tab_keys.has(tab) or _tab_keys[tab] != keys:
			_build_tab(tab)
			changed = true
	for tab in _tab_keys.keys():
		if not current_tabs.has(tab) and not (_tab_keys[tab] as Array).is_empty():
			_build_tab(tab)
			changed = true
	if changed:
		_apply_tabs()
		_update_wraps()
		_update_default_focus()
		_fit_to_viewport.call_deferred()




# ---------------------------------------------------------------- focus

func focus_default() -> void:
	_update_default_focus()
	super.focus_default()


func _update_default_focus() -> void:
	var tabs := _tabs()
	if tabs == null:
		return
	var ctl := tabs.get_current_tab_control()
	var f: Control = null
	if ctl != null:
		f = _find_focusable(ctl)
	if f == null:
		f = get_node_or_null("%Back") as Control
	default_focus = f


func _update_wraps() -> void:
	if Engine.is_editor_hint():
		return
	var tabs := _tabs()
	if tabs == null:
		return
	var ctl := tabs.get_current_tab_control()
	var list: Array = []
	for tab in _tab_ctl:
		if _tab_ctl[tab] == ctl:
			for e in _tab_entries.get(tab, []):
				list.append(e["control"])
	var back := get_node_or_null("%Back") as Control
	for c in _all_wrap_controls():
		c.focus_neighbor_top = NodePath()
		c.focus_neighbor_bottom = NodePath()
	if back != null:
		list.append(back)
	if list.size() < 2:
		return
	BevelUI.focus.wrap_vertical(list)
	if back != null:
		var prev := list[list.size() - 2] as Control
		back.focus_neighbor_top = back.get_path_to(prev)
		prev.focus_neighbor_bottom = prev.get_path_to(back)


func _all_wrap_controls() -> Array:
	var out: Array = []
	for tab in _tab_entries:
		for e in _tab_entries[tab]:
			out.append(e["control"])
	var back := get_node_or_null("%Back")
	if back != null:
		out.append(back)
	return out
