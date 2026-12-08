if (state == "menu") {
	draw_sprite_stretched(spr_panel, 0, panel_x, panel_y, panel_w, panel_h);
	bevelsmith_text_draw(panel_x + snap((panel_w - bevelsmith_text_width(title)) / 2), panel_y + panel_pad, title, col_panel);

	for (var _i = 0; _i < array_length(menu_items); _i++) {
		var _r = button_rect(_i);
		// pressed while held (and, for the mouse, still over it), hover when selected
		var _pressed = menu_pressed == _i && (pressed_by_key || mouse_hover == _i);
		var _st = _pressed ? 2 : (menu_index == _i ? 1 : 0);
		var _sprites = [spr_button_normal, spr_button_hover, spr_button_pressed];
		var _spr = _sprites[_st];
		draw_sprite_stretched(_spr, 0, _r[0], _r[1], _r[2], _r[3]);
		var _label = menu_items[_i];
		var _tx = _r[0] + snap((_r[2] - bevelsmith_text_width(_label)) / 2);
		var _ty = bevelsmith_text_centre_y(_r[1], _r[3] - press_sink) + (_pressed ? press_sink : 0);
		bevelsmith_text_draw(_tx, _ty, _label, col_button[_st]);
		if (show_focus && menu_index == _i) draw_sprite_stretched(spr_focus_frame, 0, _r[0] - focus_out, _r[1] - focus_out, _r[2] + 2 * focus_out, _r[3] + 2 * focus_out);
	}
	draw_hint("Up/Down: choose   Enter: press   or use the mouse");
} else {
	// The dialogue box: a panel along the bottom, the speaker's name on a button sprite over its top edge
	var _line = talk[talk_line];
	var _bx = 8 * k;
	var _bw = room_width - 16 * k;
	var _bh = 2 * panel_pad + 3 * BEVELSMITH_LINE_HEIGHT + snap(button_h / 2);
	var _by = room_height - _bh - tip_h - 14 * k;
	draw_sprite_stretched(spr_panel, 0, _bx, _by, _bw, _bh);

	var _tag_w = max(sprite_get_width(spr_button_normal), bevelsmith_text_width(_line[0]) + 14 * k);
	var _tag_y = _by - snap(button_h / 2);
	draw_sprite_stretched(spr_button_normal, 0, _bx + 6 * k, _tag_y, _tag_w, button_h);
	bevelsmith_text_draw(_bx + 6 * k + snap((_tag_w - bevelsmith_text_width(_line[0])) / 2), bevelsmith_text_centre_y(_tag_y, button_h - press_sink), _line[0], col_tag);

	// Typewriter: wrap the whole line first so words don't jump to the next line while typing
	var _tx = _bx + panel_pad;
	var _ty = _by + snap(button_h / 2) + panel_pad;
	var _lines = bevelsmith_text_wrap(_line[1], _bw - 2 * panel_pad);
	var _left = floor(talk_shown);
	for (var _i = 0; _i < array_length(_lines) && _left > 0; _i++) {
		bevelsmith_text_draw(_tx, _ty + _i * BEVELSMITH_LINE_HEIGHT, string_copy(_lines[_i], 1, _left), col_panel);
		_left -= string_length(_lines[_i]) + 1; // + the space the wrap took out
	}

	// A bobbing arrow once the whole line is shown
	if (talk_shown >= string_length(_line[1])) {
		var _ax = _bx + _bw - panel_pad - sprite_get_width(spr_arrow_down);
		var _ay = _by + _bh - panel_pad - sprite_get_height(spr_arrow_down) + ((current_time div 400) mod 2) * k;
		draw_sprite(spr_arrow_down, 0, _ax, _ay);
	}
	draw_hint("Enter or click: next   Esc: back to the menu");
}
