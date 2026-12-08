Starship Hull - Unity setup (tested with Unity 6.3)

Quick start (about a minute, nothing to configure):

1. In Unity, open or create a project (the UI package and TextMeshPro that come with a new project are enough).
   Double-click "Bevelsmith - Starship Hull.unitypackage" (or Assets > Import Package > Custom Package) and press Import.
   Prefer folders? Copy the "Bevelsmith" folder from this ZIP into your project's Assets folder instead.
   Unity imports the PNGs as pixel-perfect sprites with their 9-slice borders set, then builds the prefabs,
   a pixel font for TextMeshPro and a sample scene by itself (this happens once per kit).

2. Open Assets/Bevelsmith/Starship Hull/Starship Hull Sample.unity and press Play: every control of the kit on one screen.
   Buttons, sliders, toggles, tabs, the dropdown and the text field all work.

3. Drag prefabs from Assets/Bevelsmith/Starship Hull/Prefabs into the Canvas of your own scene: Window, Panel, Button,
   Slider, Toggle, Checkbox, Radio Group, Tabs, Progress Bar, Scrollbar, Scroll View, Input Field, Dropdown,
   Tooltip, Inventory Slot, Dialogue Box. Add the Bevelsmith Pixel Scaler component to your Canvas to keep pixels
   square (it picks a whole-number scale for the window size).

Good to know:
- Your own edits are safe: the prefabs are only built when the kit has no Prefabs folder yet. To rebuild them on
  purpose use Tools > Bevelsmith > Build prefabs and sample scene (this overwrites the generated prefabs).
- Updating a kit you imported with Bevelsmith 1.2: its prefabs stay as they were. To get the 1.3 fixes in them (tab labels),
  copy any prefab you changed, then use Tools > Bevelsmith > Build prefabs and sample scene.
- If sprites look blurry or have no borders, run Tools > Bevelsmith > Reimport UI kits.
- Without the Unity UI or TextMeshPro packages only the sprites import (a message in the Console says so). Add the packages, then use the Build prefabs and sample scene menu item.
- The project's Active Input Handling can be the new Input System or the old Input Manager: the sample scene's
  EventSystem is made for the one the project uses. Only Unity 6.3 was tested.

Using UI Toolkit (UXML / USS; needs Unity 6, tested with 6.3; look only):

The kit also comes as a UI Toolkit theme in Assets/Bevelsmith/Starship Hull/UI Toolkit: Starship Hull.uss styles Unity's own controls
(Button, Toggle, RadioButton, Slider, ProgressBar, TextField, DropdownField, ScrollView scroll bars, TabView, Foldout)
with the kit's sliced sprites and text colours. After import Unity also makes the pixel font for it (Font/Starship Hull Pixel Font UITK.asset)
and "Starship Hull Panel Settings".
1. GameObject > UI Toolkit > UI Document.
2. On the UI Document set Panel Settings = "Starship Hull Panel Settings" (in the UI Toolkit folder) and
   Source Asset = "Starship Hull Sample.uxml" (or your own UXML).
3. Press Play. Your own UXML gets the look with no code: the theme styles the built-in controls by their Unity class names.
   Extra classes for your own elements: bevel-panel, bevel-inset, bevel-tooltip, bevel-slot (+ bevel-slot--selected),
   bevel-separator, bevel-header, bevel-hint, and bevel-switch on a Toggle for the switch art.
4. Using your own Panel Settings instead? Set its Theme Style Sheet to "Starship Hull Theme.tss", Scale Mode to Constant Pixel Size
   and Scale to a whole number (1, 2, 3...) so pixels stay square.
Good to know: the theme sets font-size to the pixel font's own size (7 px); use whole multiples of it.
UI Toolkit has no runtime tooltips (bevel-tooltip is a look for your own element) and no focus frame: focused buttons
show the hover art, as the uGUI prefabs do.

Using the sprites by hand (uGUI / Canvas):
   - Panel: add UI > Image, Source Image = panel, Image Type = Tiled (the texture repeats instead of stretching).
   - Button: Image = button_normal (Image Type = Tiled), Transition = Sprite Swap:
     Highlighted = button_hover, Pressed = button_pressed, Selected = button_hover, Disabled = button_disabled.
   - Toggle: Background = checkbox_off, Checkmark = checkbox_on (or radio_off / radio_on).
   - Slider: Background = inset, Fill = bar_fill, Handle = slider_grabber_normal
     (Transition = Sprite Swap, Highlighted = slider_grabber_hover).
   - Scrollbar: Background = inset, Handle = scroll_thumb_normal (Sprite Swap: scroll_thumb_hover / _pressed).
   - Input prompts (Prompts folder next to Sprites): gamepad buttons, mouse buttons and key_cap (a 9-slice sprite to put
     behind a key's name; its borders are set). Names: xbox_a, playstation_triangle, nintendo_zr, mouse_left...
   - Tabs: tab_selected, tab_unselected, tab_hover, tab_disabled. Tooltips: tooltip. Inventory: slot.
   Use Image Type = Tiled for these pieces so textures and ornaments repeat cleanly:
     panel, button_normal, button_hover, button_pressed, button_disabled, scroll_thumb_normal, scroll_thumb_hover, scroll_thumb_pressed
   All other resizable pieces: Image Type = Sliced.

Keep it sharp (pixel UI over a zoomed or high-resolution game). This kit was exported at 1x.
- One texture pixel = one canvas unit: the sprites import at 100 Pixels Per Unit, and the Canvas Scaler's
  Reference Pixels Per Unit is 100 (Unity's default). Keep it at 100 on your Canvas: another value makes every
  border bigger or smaller. The prefabs leave each Image's Pixels Per Unit Multiplier at 1.
- Add the Bevelsmith Pixel Scaler to your Canvas. It fills in its Reference Width / Height from the kit by itself
  (384 x 216 for this kit: its screen at 1x). With kits at different scales in one project, add it once a
  kit prefab is under the Canvas, or right-click it > Match the kit under this Canvas. It sets the Canvas
  Scaler to Constant Pixel Size and picks the biggest whole Scale Factor that fits the window, so every kit pixel covers the same number of
  screen pixels. Scale With Screen Size mostly ends up between two whole numbers: uneven pixels.
- The sample scene's Canvas is Screen Space - Overlay with Pixel Perfect on. An Overlay Canvas is drawn on top of
  the screen, not through your camera, so zooming the game camera does not scale or blur the UI.
- Imported textures: Filter Mode = Point (no filter), Compression = None, no mipmaps. The kit's importer sets all
  three (see Good to know above if a sprite still looks blurry).
- 9-slice: Image Type = Sliced keeps the corners and stretches the middle. Patterned pieces need Image Type =
  Tiled, which repeats the middle instead (see the list above), or the pattern smears.
- Bigger borders without re-exporting: lower the Image's Pixels Per Unit Multiplier (0.5 = twice as big,
  0.25 = four times). Values above 1 make borders smaller (on a 1x export that splits kit pixels).
  Stay with steps like these: 0.7 gives uneven pixels.
- Text: the kit's pixel font is a TextMeshPro font asset in Assets/Bevelsmith/Starship Hull/Font, 7px at this
  scale. Keep the prefabs' Font Size or use another whole multiple: 7, 14, 21, 28...

Mouse cursor: the sample scene's Canvas has a Bevelsmith Cursor component. It shows cursor_normal, cursor_hover
over clickable controls and cursor_pressed while one is held down, drawn sharp at the UI's pixel scale. The prefabs'
controls carry a Bevelsmith Cursor Target; add one to your own buttons to give them the hover cursor too.
For your own Cursor.SetCursor calls, the click points are:
     cursor_normal.png: click point x=0, y=0
     cursor_hover.png: click point x=2, y=0
     cursor_pressed.png: click point x=2, y=0

9-slice margins in pixels (Unity reads these from bevelsmith_slices.json automatically):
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
