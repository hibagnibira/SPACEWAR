extends RefCounted
## Builds one settings row: [Label, control]. Static helpers used by settings_menu.gd.


static func make_label(text: String, min_width: float) -> Label:
	var l := Label.new()
	l.text = text
	l.custom_minimum_size.x = min_width
	l.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	l.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	l.clip_text = true
	return l


## Returns { "row": HBoxContainer, "control": Control, "value_label": Label or null, "key": String }.
static func build(def: Dictionary, label_width: float) -> Dictionary:
	var key := str(def.get("key", ""))
	var type := str(def.get("type", ""))
	var row := HBoxContainer.new()
	row.process_mode = Node.PROCESS_MODE_ALWAYS
	row.add_theme_constant_override("separation", 4)
	row.add_child(make_label(row.tr(str(def.get("label", key))), label_width))
	var control: Control
	var value_label: Label = null
	var value: Variant = def.get("value")
	match type:
		"bool":
			var cb := CheckButton.new()
			cb.button_pressed = bool(value)
			control = cb
		"range":
			var s := HSlider.new()
			s.min_value = float(def.get("min", 0))
			s.max_value = float(def.get("max", 100))
			s.step = float(def.get("step", 1))
			s.value = float(value)
			s.size_flags_vertical = Control.SIZE_SHRINK_CENTER
			s.focus_mode = Control.FOCUS_ALL
			control = s
			value_label = Label.new()
			value_label.custom_minimum_size.x = BevelUI.px(24)
			value_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
			value_label.text = format_number(float(value))
		"option":
			var ob := OptionButton.new()
			var labels: Array = def.get("option_labels", [])
			var opts: Array = def.get("options", [])
			for i in opts.size():
				ob.add_item(row.tr(str(labels[i])) if i < labels.size() else str(opts[i]), i)
			ob.selected = maxi(opts.find(value), 0) if not opts.is_empty() else -1
			control = ob
		_:
			return {}
	control.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	control.process_mode = Node.PROCESS_MODE_ALWAYS
	row.add_child(control)
	if value_label != null:
		row.add_child(value_label)
	return {"row": row, "control": control, "value_label": value_label, "key": key, "def": def}


static func format_number(v: float) -> String:
	if is_equal_approx(v, roundf(v)):
		return str(int(roundf(v)))
	return str(snappedf(v, 0.01))


## Pushes a setting value into an existing control without triggering its change signals.
static func set_control_value(entry: Dictionary, value: Variant) -> void:
	var control := entry["control"] as Control
	var def: Dictionary = entry["def"]
	if control is CheckButton:
		(control as CheckButton).set_pressed_no_signal(bool(value))
	elif control is HSlider:
		(control as HSlider).set_value_no_signal(float(value))
		var vl := entry["value_label"] as Label
		if vl != null:
			vl.text = format_number(float(value))
	elif control is OptionButton:
		var opts: Array = def.get("options", [])
		var idx := opts.find(value)
		if idx >= 0:
			(control as OptionButton).selected = idx
