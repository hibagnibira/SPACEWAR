Starship Hull - GameMaker setup (GameMaker 2.3.2 or newer)

Sample project (sample_project/BevelsmithSample.yyp)
  Open it in GameMaker and press Run. It shows a main menu (four buttons with normal, hover and pressed states;
  Up/Down, W/S, a gamepad's d-pad or left stick to choose, Enter/Space/Z or pad A to press, or the mouse) and a
  dialogue box (the speaker's name on a tag, text that types itself out, Enter or a click for the next line).
  Everything is drawn with this kit's nine-slice sprites and its pixel font. In the project:
    obj_bevelsmith_demo   Create: sizes, colours and texts. Step: input. Draw: the menu and the dialogue box.
    scr_bevelsmith_starship_hull the setup script below (the project's sprites already have their margins).
    scr_font_bevelsmith   the kit's pixel font: bevelsmith_text_draw(x, y, text, colour) and helpers.
  Copy the object and the two scripts into your game, or just the parts you need. The room is 480x270 pixels,
  shown 3x bigger in the window (the room's Viewports). Made for GameMaker LTS 2026 (2026.0.0.16).
  Tested: built and run with GameMaker LTS 2026 (runtime 2026.0.0.23, Windows) for three styles at 1x, 2x and 3x;
  screenshots checked for margins and sharp pixels. Not yet tried: opening it in the GameMaker editor, and real
  key, mouse and gamepad presses (the test drove the menu from code). If anything fails, please tell us.

Your own project:
1. Drag all PNGs from the sprites folder into GameMaker's Asset Browser. Each becomes a sprite named
   after its file (spr_panel, spr_button_normal, ...). Keep those names: the script finds sprites by name.
2. Create a Script asset, replace its contents with scr_bevelsmith_starship_hull.gml, and call bevelsmith_starship_hull_setup() once at game start
   (for example in the Create event of a controller object in your first room).
3. Draw pieces at any size with draw_sprite_stretched(spr_panel, 0, x, y, width, height).
   Textured pieces repeat their middle instead of stretching, so patterns and rivets stay crisp.
4. Keep pixels sharp: Game Options > (your platform) > Graphics > untick "Interpolate colours between pixels"
   (more below).
5. Mouse cursor: window_set_cursor(cr_none); cursor_sprite = spr_cursor_normal;
   Switch to spr_cursor_hover over buttons and spr_cursor_pressed while the mouse button is down.
   The script sets each cursor's origin to its click point:
     spr_cursor_normal: click point x=0, y=0
     spr_cursor_hover: click point x=2, y=0
     spr_cursor_pressed: click point x=2, y=0

If a build says a sprite is "not found": newer GameMaker versions can remove assets that are only looked
up by name. Untick Game Options > General > "Automatically remove unused assets when compiling", or give
the kit's sprites the asset tag "keep".

Keep it sharp (pixel UI over a zoomed or high-resolution game). These sprites were exported at 1x.
- Game Options > (your platform) > Graphics: untick "Interpolate colours between pixels". It is on by default and
  smooths (blurs) pixels. gpu_set_texfilter(false) turns the same filtering off from code.
- GUI layer: call display_set_gui_size(384, 216) once (e.g. in the same Create event). Draw GUI then works in a
  384x216 screen and GameMaker stretches it to the window. Give the window the same shape at a whole multiple
  (768x432, 1152x648...), otherwise kit pixels come out uneven.
- 9-slice: draw_sprite_stretched keeps the corners and borders of a Nine Slice sprite at their real size. The script
  sets Repeat instead of Stretch on these pieces, so their pattern is not smeared:
    panel, button_normal, button_hover, button_pressed, button_disabled, scroll_thumb_normal,
    scroll_thumb_hover, scroll_thumb_pressed
- Scaling a sprite or text yourself: use whole numbers (2, 3), not 1.5.

Prefer the IDE? Open a sprite, tick Activate Nine Slice and type these margins (Tile modes: "repeat" pieces use Repeat):
  piece                     size   left  top  right  bottom  centre
  panel.png                 76x76  7     7    9      9       repeat
  button_normal.png         20x22  4     5    4      5       repeat
  button_hover.png          20x22  4     5    4      5       repeat
  button_pressed.png        20x22  4     5    4      5       repeat
  button_disabled.png       20x22  4     5    4      5       repeat
  inset.png                 16x16  2     2    2      2       stretch
  bar_fill.png              16x4   2     0    2      0       stretch
  tab_selected.png          24x16  6     8    6      0       stretch
  tab_unselected.png        24x16  6     8    6      0       stretch
  tab_hover.png             24x16  6     8    6      0       stretch
  tab_disabled.png          24x16  6     8    6      0       stretch
  tooltip.png               21x21  4     4    5      5       stretch
  scroll_thumb_normal.png   20x20  4     4    4      4       repeat
  scroll_thumb_hover.png    20x20  4     4    4      4       repeat
  scroll_thumb_pressed.png  20x20  4     4    4      4       repeat
  separator_h.png           8x2    0     0    0      0       stretch
  separator_v.png           2x8    0     0    0      0       stretch
  focus_frame.png           8x8    3     3    3      3       stretch
