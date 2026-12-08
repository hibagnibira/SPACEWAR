@tool
class_name BevelPrompt
extends HBoxContainer
## An input prompt for an action, in the kit's art: the gamepad button, mouse button or stick glyph, or a key cap with
## the key's name. Follows the device the player used last (BevelUI.input.device_changed) and rebinding.

## The action to show (an Input Map action, e.g. "ui_accept" or "jump").
@export var action: StringName = &"ui_accept":
	set(v):
		action = v
		_refresh()

## The glyph shown right now (null when the prompt is a key cap or empty).
var texture: Texture2D = null
## The key name shown right now ("" when the prompt is a glyph or empty).
var key_text: String = ""


func _init() -> void:
	alignment = BoxContainer.ALIGNMENT_CENTER
	mouse_filter = Control.MOUSE_FILTER_IGNORE


func _ready() -> void:
	if not Engine.is_editor_hint():
		var input: Node = BevelUI.input
		if input != null:
			input.device_changed.connect(_on_device_changed)
			input.bindings_changed.connect(_refresh)
	_refresh()


## True when the action has something to show (a glyph or a key name).
func has_prompt() -> bool:
	return texture != null or key_text != ""


func _notification(what: int) -> void:
	if what == NOTIFICATION_TRANSLATION_CHANGED and not Engine.is_editor_hint() and is_node_ready():
		_refresh.call_deferred()


func _on_device_changed(_pad: bool) -> void:
	_refresh()


func _refresh() -> void:
	if not is_node_ready():
		return
	for c in get_children():
		remove_child(c)
		c.queue_free()
	texture = null
	key_text = ""
	if Engine.is_editor_hint():
		# BevelUI is not running in the editor: show the action's name on a plain label.
		var l := Label.new()
		l.text = str(action)
		l.mouse_filter = Control.MOUSE_FILTER_IGNORE
		add_child(l)
		return
	var input: Node = BevelUI.input
	if input == null:
		return
	var info: Dictionary = input.prompt(action)
	if info.has("texture"):
		texture = info["texture"]
		var rect := TextureRect.new()
		rect.texture = texture
		rect.custom_minimum_size = texture.get_size()
		rect.stretch_mode = TextureRect.STRETCH_KEEP
		rect.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
		rect.mouse_filter = Control.MOUSE_FILTER_IGNORE
		add_child(rect)
	elif info.has("text"):
		key_text = str(info["text"])
		var cap := PanelContainer.new()
		cap.theme_type_variation = &"PromptKey"
		cap.mouse_filter = Control.MOUSE_FILTER_IGNORE
		var l := Label.new()
		l.theme_type_variation = &"PromptKeyLabel"
		l.text = key_text
		l.mouse_filter = Control.MOUSE_FILTER_IGNORE
		cap.add_child(l)
		add_child(cap)
