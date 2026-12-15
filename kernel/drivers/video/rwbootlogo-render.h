/* Ravarage boot artwork shared by the framebuffer helper and host preview. */
#ifndef RWBOOTLOGO_RENDER_H
#define RWBOOTLOGO_RENDER_H

static const unsigned char boot_font[][7] = {
	{14,17,17,31,17,17,17}, {30,17,17,30,17,17,30},
	{14,17,16,16,16,17,14}, {30,17,17,17,17,17,30},
	{31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
	{14,17,16,23,17,17,15}, {17,17,17,31,17,17,17},
	{14,4,4,4,4,4,14}, {7,2,2,2,18,18,12},
	{17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
	{17,27,21,21,17,17,17}, {17,25,21,19,17,17,17},
	{14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
	{14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
	{15,16,16,14,1,1,30}, {31,4,4,4,4,4,4},
	{17,17,17,17,17,17,14}, {17,17,17,17,17,10,4},
	{17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
	{17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
	{14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},
	{14,17,1,2,4,8,31}, {30,1,1,14,1,1,30},
	{2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
	{14,16,16,30,17,17,14}, {31,1,2,4,8,8,8},
	{14,17,17,14,17,17,14}, {14,17,17,15,1,1,14},
};

static void boot_rect(unsigned int *pix, int stride, int w, int h,
		      int x, int y, int rw, int rh, unsigned int color)
{
	for (int j = y < 0 ? 0 : y; j < y + rh && j < h; j++)
		for (int i = x < 0 ? 0 : x; i < x + rw && i < w; i++)
			pix[j * stride + i] = color;
}

static void boot_text(unsigned int *pix, int stride, int w, int h,
		      const char *text, int y, int scale, unsigned int color)
{
	int n = 0;
	while (text[n] && n < 48)
		n++;
	int x = (w - (n * 6 - 1) * scale) / 2;
	for (int k = 0; k < n; k++) {
		char c = text[k];
		int index = c >= 'A' && c <= 'Z' ? c - 'A' :
			c >= '0' && c <= '9' ? c - '0' + 26 : -1;
		if (index >= 0) {
			for (int row = 0; row < 7; row++)
				for (int col = 0; col < 5; col++)
					if (boot_font[index][row] & (16 >> col))
						boot_rect(pix, stride, w, h,
							x + (k * 6 + col) * scale,
							y + row * scale, scale, scale, color);
		} else if (c == '.' || c == '-') {
			boot_rect(pix, stride, w, h, x + (k * 6 + 2) * scale,
				y + (c == '.' ? 6 : 3) * scale,
				(c == '.' ? 1 : 3) * scale, scale, color);
		}
	}
}

static void boot_art(unsigned int *pix, int stride, int w, int h,
		     const char *state, int step)
{
	const unsigned int bg = 0x080d19, teal = 0x4ce0c5, white = 0xeaf3ff;
	int unit = w / 108;
	if (unit < 1)
		unit = 1;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < stride; x++)
			pix[y * stride + x] = bg;
	int cx = w / 2, top = h * 31 / 100;
	/* An angular R monogram. */
	boot_rect(pix, stride, w, h, cx - 12 * unit, top, 4 * unit, 28 * unit, teal);
	boot_rect(pix, stride, w, h, cx - 8 * unit, top, 17 * unit, 4 * unit, teal);
	boot_rect(pix, stride, w, h, cx + 9 * unit, top + 4 * unit,
		4 * unit, 9 * unit, teal);
	boot_rect(pix, stride, w, h, cx - 8 * unit, top + 13 * unit,
		17 * unit, 4 * unit, teal);
	for (int y = 0; y < 11 * unit; y++)
		boot_rect(pix, stride, w, h, cx + y - 2 * unit,
			top + 17 * unit + y, 5 * unit, 1, teal);
	boot_text(pix, stride, w, h, "RAVARAGE", top + 37 * unit, unit + 3, white);
	boot_text(pix, stride, w, h, "LINUX 6.18", top + 50 * unit, unit / 2, 0x7f95b0);
	int panel = top + 64 * unit;
	boot_rect(pix, stride, w, h, w / 8, panel, w * 3 / 4, 8 * unit, 0x122238);
	boot_text(pix, stride, w, h, state, panel + 2 * unit, unit / 2, white);
	for (int i = 0; i < 5; i++)
		boot_rect(pix, stride, w, h, cx - 24 * unit + i * 10 * unit,
			panel + 13 * unit, 8 * unit, unit / 2,
			i < step ? teal : 0x23334b);
	boot_text(pix, stride, w, h, "RAM TEST BOOT", h * 83 / 100,
		unit / 2, 0x7f95b0);
}

/* Redraw only the progress marks: finished ones solid, the active one carries a moving light (tick = 100 ms).
 * Same geometry as boot_art(); used while a stage waits so the screen never looks frozen. */
static void boot_progress(unsigned int *pix, int stride, int w, int h, int step, long tick)
{
	const unsigned int teal = 0x4ce0c5, dim = 0x23334b;
	int unit = w / 108;
	if (unit < 1)
		unit = 1;
	int cx = w / 2, panel = h * 31 / 100 + 64 * unit;
	int y = panel + 13 * unit, mh = unit / 2 ? unit / 2 : 1, mw = 8 * unit;
	for (int i = 0; i < 5; i++) {
		int x = cx - 24 * unit + i * 10 * unit;
		boot_rect(pix, stride, w, h, x, y, mw, mh, i < step ? teal : dim);
		if (i == step) {
			int seg = 3 * unit, pos = (int)(tick % 12) * (mw - seg) / 11;
			boot_rect(pix, stride, w, h, x + pos, y, seg, mh, teal);
		}
	}
}
#endif
