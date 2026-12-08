Starship Hull - Godot 4 setup

Quick start (menus that work):
  1. Copy the folders ui_kit, addons and ui into your project (next to project.godot).
  2. Project > Project Settings > Plugins: enable Bevelsmith UI.
  3. Set ui/main_menu.tscn as the main scene (Project Settings > Application > Run), then select the root node of
     ui/main_menu.tscn and set Game Scene in the Inspector to your first level.
Esc opens the pause menu in your game. Options has volume and window settings.

The theme alone:
ui_kit/ is a ready Godot 4 theme. Copy the ui_kit folder into your project, then either
  - Project Settings > GUI > Theme > Custom: ui_kit/theme.tres (whole project), or
  - set it as the Theme of any Control (that node and its children).
Includes a matching pixel font (font.fnt), drawn at 7px. If you override font sizes, use
whole multiples of that size: 7, 14, 21, 28... Godot draws any other
size at the nearest of these (crisp, but bigger or smaller than asked).

Keep it sharp (pixel UI over a zoomed or high-resolution game):
  ../godot_starter/project.godot already has these settings. For your own project, set them in Project Settings:
  - Display > Window > Size: Viewport Width 384, Viewport Height 216 (the screen this kit was laid out for at 1x).
  - Display > Window > Stretch: Mode = viewport, Scale Mode = integer.
    viewport draws the game at the size above, then scales the picture up (made for pixel art games; canvas_items
    suits a game that is not pixel art).
    Scale Mode = integer only scales by whole numbers (2x, 3x, not 2.5x), so every kit pixel covers the same number
    of screen pixels.
  - Rendering > Textures > Canvas Textures > Default Texture Filter = Nearest (Linear blurs pixel art).
  - Zooming your game: BevelUI draws its screens on its own CanvasLayer, which a Camera2D zoom does not scale.
    Put your own HUD under a CanvasLayer too.
  - Text: the kit font is drawn at 7px and only at whole multiples: 7, 14, 21, 28... Another font size is
    drawn at the nearest of these (crisp, but bigger or smaller than you typed).
  9-slice: the theme already sets every piece's Texture Margins and Axis Stretch. These pieces repeat (Tile) their
  middle instead of stretching it, so their pattern is not smeared:
    panel, button_normal, button_hover, button_pressed, button_disabled, scroll_thumb_normal,
    scroll_thumb_hover, scroll_thumb_pressed
  Using a PNG from png/ by hand in a NinePatchRect: set Patch Margin to the numbers in png/nine_slice.json and,
  for the pieces above, Axis Stretch Horizontal and Vertical = Tile.

Styled: buttons, dropdowns and their lists, check boxes, radio buttons, toggles, sliders, spin boxes, progress
bars, text fields and boxes, rich text, lists, trees, tabs, scroll bars, separators, tooltips, panels, and
windows/dialogs (title bar and close button). A focus frame marks the control that keyboard and gamepad input
go to.

Extra looks (type variations): select a control, then pick one under Theme > Theme Type Variation.
  Label:          TitleLabel (twice the size), HeaderLabel (accent colour), HintLabel (softer),
                  CountLabel (item counts on slots), NameTagLabel (text on a NameTagPanel)
  Button:         AccentButton, DangerButton (delete, quit), SlotButton (inventory slot)
  ProgressBar:    HPBar, MPBar, XPBar
  PanelContainer: NameTagPanel, ToastPanel (notifications), HUDPanel (less padding),
                  PromptKey (the key cap behind a key name; its text uses PromptKeyLabel)
  Label:          PromptKeyLabel (the key name on a PromptKey cap)

Input prompts: ui/prompts/ holds button pictures for Xbox, PlayStation and Nintendo pads, the mouse and a key cap.
In the starter, the BevelPrompt node shows the picture (or key cap) for an input action and follows the current
bindings, input device and language; ui/prompts/ is the folder it reads.

../godot_starter/ is a small Godot 4 project with all of this set up. Open project.godot in Godot and press Play.
Its ui_gallery.tscn shows every styled control and look: open it and press F6.