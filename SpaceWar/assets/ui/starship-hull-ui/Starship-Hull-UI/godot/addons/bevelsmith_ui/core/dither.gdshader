shader_type canvas_item;

// Ordered dither: draws `progress` of the pixels in 4x4 Bayer order. Used by the screen transition and by the
// dim behind popups. 0 draws nothing, 1 draws everything, 0.5 draws a checkerboard.
// The pattern is laid out in canvas coordinates (the game's own pixels), not screen pixels, so one dither cell is
// one kit pixel in every stretch mode ("viewport" and "canvas_items") and at any window size.
uniform float progress : hint_range(0.0, 1.0) = 0.5;
uniform float pixel_size = 1.0;
uniform vec4 color : source_color = vec4(0.0, 0.0, 0.0, 1.0);

const float BAYER[16] = float[16](
	0.0, 8.0, 2.0, 10.0,
	12.0, 4.0, 14.0, 6.0,
	3.0, 11.0, 1.0, 9.0,
	15.0, 7.0, 13.0, 5.0
);

varying vec2 canvas_pos;

void vertex() {
	canvas_pos = (MODEL_MATRIX * vec4(VERTEX, 0.0, 1.0)).xy;
}

void fragment() {
	ivec2 cell = ivec2(floor(canvas_pos / max(pixel_size, 1.0)));
	int index = (cell.y & 3) * 4 + (cell.x & 3);
	float threshold = (BAYER[index] + 0.5) / 16.0;
	if (threshold < progress) {
		COLOR = color;
	} else {
		discard;
	}
}
