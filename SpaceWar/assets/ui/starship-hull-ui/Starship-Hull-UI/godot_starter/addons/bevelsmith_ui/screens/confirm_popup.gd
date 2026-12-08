@tool
extends "res://addons/bevelsmith_ui/screens/bevel_screen.gd"
## Confirm popup. Options: title, text, ok_text, cancel_text, danger. Emits answered exactly once.

signal answered(ok: bool)

var _answered: bool = false


func _ready() -> void:
	if Engine.is_editor_hint():
		return
	super._ready()
	var ok := get_node_or_null("%Ok") as Button
	var cancel_b := get_node_or_null("%Cancel") as Button
	if ok != null:
		ok.pressed.connect(_on_ok)
	if cancel_b != null:
		cancel_b.pressed.connect(cancel)


func _on_open(opts: Dictionary) -> void:
	_answered = false
	_set_label_text("Title", tr(str(opts.get("title", ""))))
	var text := str(opts.get("text", ""))
	var t := get_node_or_null("%Text") as Label
	if t != null:
		t.text = tr(text) if text != "" else ""
		t.visible = text != ""
	var danger := bool(opts.get("danger", false))
	var ok := get_node_or_null("%Ok") as Button
	var cancel_b := get_node_or_null("%Cancel") as Button
	if ok != null:
		ok.text = tr(str(opts.get("ok_text", "OK")))
		ok.theme_type_variation = &"DangerButton" if danger else &""
	if cancel_b != null:
		cancel_b.text = tr(str(opts.get("cancel_text", "Cancel")))
	default_focus = cancel_b if danger and cancel_b != null else ok


func _on_ok() -> void:
	_answer(true)


func cancel() -> void:
	_answer(false)


func _answer(value: bool) -> void:
	if _answered:
		return
	_answered = true
	# Close first: whoever awaits the answer runs as soon as it's emitted, and a screen they open then must not be
	# closed together with this popup (closing a screen closes everything above it).
	close()
	answered.emit(value)


func _on_close() -> void:
	# Closed some other way (stack cleared, scene change): still answer once.
	if not _answered:
		_answered = true
		answered.emit(false)
