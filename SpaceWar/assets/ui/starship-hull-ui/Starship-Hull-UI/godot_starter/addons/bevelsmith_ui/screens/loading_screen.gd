@tool
extends "res://addons/bevelsmith_ui/screens/bevel_screen.gd"
## Loading screen shown by BevelUI.screens.change_scene for slow loads.


func _init() -> void:
	super()
	pauses_game = false
	closes_on_cancel = false


func _ready() -> void:
	if Engine.is_editor_hint():
		return
	process_mode = Node.PROCESS_MODE_ALWAYS
	# Not a stack screen: no focus attach, no root registration.
	set_progress(0.0)


func set_progress(p: float) -> void:
	var bar := get_node_or_null("%Bar") as ProgressBar
	if bar != null:
		bar.value = clampf(p, 0.0, 1.0) * bar.max_value
