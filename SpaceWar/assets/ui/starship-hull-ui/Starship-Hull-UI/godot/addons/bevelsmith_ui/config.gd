@tool
class_name BevelUIConfig
extends Resource

# Per-kit settings for Bevelsmith UI. The exporter writes ui/bevelsmith_ui_config.tres; with no file at all an
# empty config (these defaults) is used, so the addon still runs.

@export var theme: Theme
## Viewport pixels per kit pixel (the export scale).
@export var scale: int = 1
## Game resolution in kit pixels (viewport = base_size * scale).
@export var base_size: Vector2i = Vector2i(384, 216)
@export var game_title: String = ""
@export var subtitle: String = ""
## Screen name -> scene path, e.g. "pause": "res://ui/pause_menu.tscn".
@export var screens: Dictionary = {}
@export var main_menu_scene: String = ""
@export var game_scene: String = ""
@export var auto_pause: bool = true
@export_enum("None", "Fade", "Slide", "Dither") var transition_style: int = 3
@export var transition_duration: float = 0.4
@export var transition_color: Color = Color(0, 0, 0, 1)
@export var dim_color: Color = Color(0, 0, 0, 1)
## Informational: how the exported popup scenes dim the game (the scenes themselves carry the node). Not read at runtime.
@export_enum("Dither", "Light dither", "Shade", "None") var dim_style: int = 0
@export var cursor_normal: Texture2D
@export var cursor_hover: Texture2D
@export var cursor_pressed: Texture2D
@export var cursor_normal_hotspot: Vector2 = Vector2.ZERO
@export var cursor_hover_hotspot: Vector2 = Vector2.ZERO
@export var cursor_pressed_hotspot: Vector2 = Vector2.ZERO
@export var use_kit_cursors: bool = true
@export var focus_follows_mouse: bool = false
## Rebindable actions, in menu order.
@export var actions: PackedStringArray = PackedStringArray()
@export var action_labels: Dictionary = {}
## Action -> PackedStringArray of binding strings ("key:Space", "joy_button:0", ...).
@export var default_bindings: Dictionary = {}
@export var audio_buses: PackedStringArray = PackedStringArray(["Master", "Music", "SFX"])
@export var languages: PackedStringArray = PackedStringArray(["en"])
@export var settings_file: String = "user://settings.cfg"
@export var save_file: String = "user://savegame.save"
@export var toast_seconds: float = 2.5
## Default of the gameplay/text_speed setting: "slow", "normal", "fast" or "instant".
@export var text_speed: String = "normal"
## Action -> screen name: during gameplay the action opens that screen, pressed again it closes it.
@export var screen_hotkeys: Dictionary = {}
## Slots in BevelUI.inventory.
@export var inventory_size: int = 24
## Manual save slots.
@export var save_slots: int = 3
## Slot 0 is the autosave slot.
@export var autosave_slot: bool = true
@export var save_dir: String = "user://saves"
