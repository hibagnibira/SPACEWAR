/// Bevelsmith sample: a main menu and a dialogue box drawn with the kit's nine-slice sprites.
/// Up/Down (W/S, d-pad, left stick) choose, Enter/Space/Z (pad A) press, Esc (pad B) leaves a dialogue.
/// The mouse hovers and clicks. draw_sprite_stretched() draws a sprite at any size using its nine-slice margins.

bevelsmith_starship_hull_setup(); // nine-slice margins (already set on this project's sprites) and the mouse cursor click points
bevelsmith_font_init();
window_set_cursor(cr_none);
cursor_sprite = spr_cursor_normal;

// Sizes in pixels, at the kit's export scale (1x)
k = 1;                  // the kit's export scale: spacing below is multiplied by it
button_h = 22;          // button height: fits the label inside the button's borders
focus_out = 2;          // the focus frame sits this far outside the focused button
press_sink = 1;         // a pressed button sinks into its shadow, so its label moves down this far
panel_pad = 13;          // space between the panel's edge and what is inside it
tip_pad_x = 8;          // space left and right of the text in the hint box
tip_h = 21;             // height of the hint box

// Text colours the kit picked for each surface
col_button = [make_colour_rgb(8, 9, 13), make_colour_rgb(8, 9, 13), make_colour_rgb(8, 9, 13)]; // normal, hover, pressed
col_panel = make_colour_rgb(188, 208, 220);
col_tooltip = make_colour_rgb(188, 208, 220);
col_tag = make_colour_rgb(8, 9, 13); // the speaker's name, on a button sprite

// Main menu
title = "Starship Hull";
menu_items = ["Start", "Talk to the elder", "Credits", "Quit"];
menu_index = 0;          // the selected button
menu_pressed = -1;       // the button held down right now (-1: none)
pressed_by_key = false;  // held by Enter/Space/Z or pad A (not the mouse)
mouse_hover = -1;        // the button under the mouse (-1: none)
show_focus = true;       // keyboard or pad used last: show the focus frame
stick_ready = true;      // the left stick moves one button per push
mouse_last_x = mouse_x;
mouse_last_y = mouse_y;

menu_w = 0;
for (var _i = 0; _i < array_length(menu_items); _i++) menu_w = max(menu_w, bevelsmith_text_width(menu_items[_i]));
menu_w = max(menu_w + 24 * k, bevelsmith_text_width(title), 96 * k);
gap = 4 * k;
panel_w = menu_w + 2 * panel_pad;
panel_h = 2 * panel_pad + BEVELSMITH_LINE_HEIGHT + gap + array_length(menu_items) * (button_h + gap);
/// Rounds down to whole kit pixels, so everything lines up with the pixels of the art.
snap = function(_v) {
	return floor(_v / k) * k;
};
panel_x = snap((room_width - panel_w) / 2);
panel_y = snap((room_height - panel_h) / 2);

/// Where button _i of the menu is: [x, y, width, height]
button_rect = function(_i) {
	return [panel_x + panel_pad, panel_y + panel_pad + BEVELSMITH_LINE_HEIGHT + gap + _i * (button_h + gap), menu_w, button_h];
};

// Dialogue: lists of [speaker, line]
talks = [
	[["Elder", "Welcome, traveller. These windows are nine-slice sprites, so they fit any size."],
	 ["Elder", "Press Enter or click to see the next line. Esc goes back to the menu."]],
	[["Elder", "The text types itself out one letter at a time. Press once to show it all, again for the next line."],
	 ["Elder", "Copy obj_bevelsmith_demo into your game, or just the parts you need."]],
	[["Credits", "UI art and pixel font made with Bevelsmith. Code: use it however you like."]],
];
state = "menu";   // "menu" or "dialogue"
talk = [];
talk_line = 0;
talk_shown = 0;   // letters of the line shown so far
talk_speed = 0.5; // letters per step

open_talk = function(_lines) {
	talk = _lines;
	talk_line = 0;
	talk_shown = 0;
	state = "dialogue";
};

/// What each menu button does
press_button = function(_i) {
	switch (_i) {
		case 0: open_talk(talks[0]); break;
		case 1: open_talk(talks[1]); break;
		case 2: open_talk(talks[2]); break;
		case 3: game_end(); break;
	}
};

/// Draws a hint in the kit's tooltip box, centred at the bottom of the screen.
draw_hint = function(_text) {
	var _w = bevelsmith_text_width(_text) + 2 * tip_pad_x;
	var _x = snap((room_width - _w) / 2);
	var _y = room_height - tip_h - 6 * k;
	draw_sprite_stretched(spr_tooltip, 0, _x, _y, _w, tip_h);
	bevelsmith_text_draw(_x + tip_pad_x, bevelsmith_text_centre_y(_y, tip_h), _text, col_tooltip);
};
