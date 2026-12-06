extends Node2D
## Free Pixel Hits demo. Open demo.tscn and press F6 (Run Current Scene).
## Left: all 9 effects one at a time, with the file name.
##   Space, Enter or a click: next. Left and Right: back and forth.
## Right, at 3x: a fighter lands hits on a dummy (a hit spark, then a
##   blunt hit, on the point of impact), and every few hits the dummy
##   lands from a hop with a dust puff at its feet. Offsets are the README's.

const SIZE := 4.0  # the gallery is 4x; the stage on the right is 3x

var pack_dir := ""
var effects: PackedStringArray = []
var index := 0
var current: AnimatedSprite2D
var name_label := Label.new()
var stage := Node2D.new()
var dummy: ColorRect
var hits := 0


func _ready() -> void:
	texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	pack_dir = get_script().resource_path.get_base_dir().get_base_dir()
	for folder in ["spark", "punch", "dust"]:
		for file in DirAccess.get_files_at(pack_dir + "/" + folder):
			file = file.trim_suffix(".remap")
			if file.ends_with(".tres"):
				effects.append(folder + "/" + file)

	_rect(Color("16171e"), Vector2.ZERO, Vector2(1152, 648), self)
	_rect(Color("34353f"), Vector2(0, 470), Vector2(1152, 4), self)
	name_label.position = Vector2(60, 520)
	add_child(name_label)
	_label("Space or click: next effect    Left / Right: back and forth", Vector2(60, 560))
	_label("Hit spark, blunt hit, and a dust puff when it lands", Vector2(660, 520))

	stage.position = Vector2(680, 470)
	stage.scale = Vector2(3, 3)
	add_child(stage)
	_rect(Color("6f7591"), Vector2(20, -26), Vector2(12, 26), stage)   # the fighter
	dummy = _rect(Color("a08a6a"), Vector2(60, -26), Vector2(12, 26), stage)

	var timer := Timer.new()
	timer.wait_time = 0.7
	timer.autostart = true
	timer.timeout.connect(_hit)
	add_child(timer)
	_show(0)


func _rect(color: Color, at: Vector2, size: Vector2, parent: Node) -> ColorRect:
	var r := ColorRect.new()
	r.color = color
	r.position = at
	r.size = size
	r.mouse_filter = Control.MOUSE_FILTER_IGNORE
	parent.add_child(r)
	return r


func _label(text: String, at: Vector2) -> void:
	var l := Label.new()
	l.text = text
	l.position = at
	l.modulate = Color(1, 1, 1, 0.6)
	add_child(l)


# The README's pattern: one node per hit, freed when it ends.
func _play(file: String, spot: Vector2, offset_y: float) -> void:
	var fx := AnimatedSprite2D.new()
	fx.sprite_frames = load(pack_dir + "/" + file)
	fx.offset.y = offset_y
	fx.position = spot
	fx.animation_finished.connect(fx.queue_free)
	stage.add_child(fx)
	fx.play()


func _hit() -> void:
	hits += 1
	var impact := Vector2(dummy.position.x, dummy.position.y + 10)   # the dummy's near side, chest high
	if hits % 5 == 0:
		# a hop, then the landing: the dust sits on the floor under the feet
		var tween := create_tween()
		tween.tween_property(dummy, "position:y", -40.0, 0.15)
		tween.tween_property(dummy, "position:y", -26.0, 0.15)
		tween.tween_callback(_play.bind("dust/dust-tan-48.tres", Vector2(66, 0), -24))
	elif hits % 2 == 0:
		_play("punch/punch-gold-48.tres", impact, 0)
	else:
		_play("spark/spark-white-48.tres", impact, 0)


func _show(i: int) -> void:
	if effects.is_empty():
		name_label.text = "No .tres files found next to demo/. Keep demo/ inside the pack folder."
		return
	index = wrapi(i, 0, effects.size())
	if is_instance_valid(current):
		current.queue_free()
	current = AnimatedSprite2D.new()
	current.sprite_frames = load(pack_dir + "/" + effects[index])
	current.scale = Vector2(SIZE, SIZE)
	current.position = Vector2(300, 300)
	current.animation_finished.connect(_replay.bind(current))
	add_child(current)
	current.play("default")
	name_label.text = "%s   (%d of %d)" % [effects[index].trim_suffix(".tres"), index + 1, effects.size()]


func _replay(sprite: AnimatedSprite2D) -> void:
	# The gallery replays each one so you can watch it; in a game you'd free it.
	sprite.visible = false
	var pause := sprite.create_tween()   # goes away with the sprite, so nothing is left waiting
	pause.tween_interval(0.5)
	pause.tween_callback(_restart.bind(sprite))


func _restart(sprite: AnimatedSprite2D) -> void:
	if sprite == current:
		sprite.frame = 0
		sprite.visible = true
		sprite.play("default")


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		_show(index + 1)
	elif event.is_action_pressed("ui_accept") or event.is_action_pressed("ui_right"):
		_show(index + 1)
	elif event.is_action_pressed("ui_left"):
		_show(index - 1)
