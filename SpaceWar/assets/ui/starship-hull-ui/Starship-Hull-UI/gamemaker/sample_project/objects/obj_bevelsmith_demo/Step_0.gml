// Input: keyboard, gamepad 0 and the mouse
var _up = keyboard_check_pressed(vk_up) || keyboard_check_pressed(ord("W")) || gamepad_button_check_pressed(0, gp_padu);
var _down = keyboard_check_pressed(vk_down) || keyboard_check_pressed(ord("S")) || gamepad_button_check_pressed(0, gp_padd);
var _ok = keyboard_check_pressed(vk_enter) || keyboard_check_pressed(vk_space) || keyboard_check_pressed(ord("Z")) || gamepad_button_check_pressed(0, gp_face1);
var _ok_held = keyboard_check(vk_enter) || keyboard_check(vk_space) || keyboard_check(ord("Z")) || gamepad_button_check(0, gp_face1);
var _back = keyboard_check_pressed(vk_escape) || gamepad_button_check_pressed(0, gp_face2);

// The left stick: one step per push
var _stick = gamepad_axis_value(0, gp_axislv);
if (abs(_stick) < 0.3) {
	stick_ready = true;
} else if (stick_ready) {
	stick_ready = false;
	if (_stick < 0) _up = true; else _down = true;
}

var _mouse_moved = mouse_x != mouse_last_x || mouse_y != mouse_last_y;
mouse_last_x = mouse_x;
mouse_last_y = mouse_y;

if (state == "menu") {
	var _n = array_length(menu_items);
	if (_up || _down) {
		menu_index = (menu_index + (_down ? 1 : -1) + _n) mod _n;
		show_focus = true;
	}

	// Which button the mouse is over
	mouse_hover = -1;
	for (var _i = 0; _i < _n; _i++) {
		var _r = button_rect(_i);
		if (point_in_rectangle(mouse_x, mouse_y, _r[0], _r[1], _r[0] + _r[2] - 1, _r[1] + _r[3] - 1)) mouse_hover = _i;
	}
	if (_mouse_moved && mouse_hover >= 0) {
		menu_index = mouse_hover;
		show_focus = false;
	}

	// A button acts when it is let go, like most menus: press shows the pressed sprite first.
	if (_ok && menu_pressed < 0) {
		menu_pressed = menu_index;
		pressed_by_key = true;
		show_focus = true;
	}
	if (pressed_by_key && !_ok_held) {
		var _b = menu_pressed;
		menu_pressed = -1;
		pressed_by_key = false;
		press_button(_b);
	}
	if (mouse_check_button_pressed(mb_left) && mouse_hover >= 0 && menu_pressed < 0) {
		menu_index = mouse_hover;
		menu_pressed = mouse_hover;
		show_focus = false;
	}
	if (mouse_check_button_released(mb_left) && !pressed_by_key && menu_pressed >= 0) {
		var _b = menu_pressed;
		menu_pressed = -1;
		if (_b == mouse_hover) press_button(_b); // let go outside the button: nothing happens
	}
} else {
	// Dialogue: the line types itself out; the first press shows it all, the next goes on.
	mouse_hover = -1;
	var _now = talk[talk_line];
	var _len = string_length(_now[1]);
	talk_shown = min(_len, talk_shown + talk_speed);
	if (_ok || mouse_check_button_pressed(mb_left)) {
		if (talk_shown < _len) {
			talk_shown = _len;
		} else if (talk_line + 1 < array_length(talk)) {
			talk_line++;
			talk_shown = 0;
		} else {
			state = "menu";
		}
	}
	if (_back) state = "menu";
}

// Mouse cursor sprites (their click points are set by the setup script)
if (mouse_check_button(mb_left)) cursor_sprite = spr_cursor_pressed;
else cursor_sprite = (mouse_hover >= 0) ? spr_cursor_hover : spr_cursor_normal;
