

#include <athena.h>

#define W 400
#define H 400

static void fenster_rect(ats_t *f, int x, int y, int w, int h,
	uint32_t c) {
	int row, col;
	for (row = 0; row < h; row++) {
		for (col = 0; col < w; col++) {
			ats_pixel(f, x + col, y + row) = c;
		}
	}
}

// clang-format off
static uint16_t font5x3[] = {0x0000,0x2092,0x002d,0x5f7d,0x279e,0x52a5,0x7ad6,0x0012,0x4494,0x1491,0x017a,0x05d0,0x1400,0x01c0,0x0400,0x12a4,0x2b6a,0x749a,0x752a,0x38a3,0x4f4a,0x38cf,0x3bce,0x12a7,0x3aae,0x49ae,0x0410,0x1410,0x4454,0x0e38,0x1511,0x10e3,0x73ee,0x5f7a,0x3beb,0x624e,0x3b6b,0x73cf,0x13cf,0x6b4e,0x5bed,0x7497,0x2b27,0x5add,0x7249,0x5b7d,0x5b6b,0x3b6e,0x12eb,0x4f6b,0x5aeb,0x388e,0x2497,0x6b6d,0x256d,0x5f6d,0x5aad,0x24ad,0x72a7,0x6496,0x4889,0x3493,0x002a,0xf000,0x0011,0x6b98,0x3b79,0x7270,0x7b74,0x6750,0x95d6,0xb9ee,0x5b59,0x6410,0xb482,0x56e8,0x6492,0x5be8,0x5b58,0x3b70,0x976a,0xcd6a,0x1370,0x38f0,0x64ba,0x3b68,0x2568,0x5f68,0x54a8,0xb9ad,0x73b8,0x64d6,0x2492,0x3593,0x03e0};
// clang-format on
static void fenster_text(ats_t *f, int x, int y, char *s, int scale,
	uint32_t c) {
	while (*s) {
		int dy, dx;
		char chr = *s++;
		if (chr > 32) {
			uint16_t bmp = font5x3[chr - 32];
			for (dy = 0; dy < 5; dy++) {
				for (dx = 0; dx < 3; dx++) {
					if (bmp >> (dy * 3 + dx) & 1) {
						fenster_rect(f, x + dx * scale, y + dy * scale, scale, scale, c);
					}
				}
			}
		}
		x = x + 4 * scale;
	}
}

/* ============================================================
 * 2D XRender Tilemap + Sprite Batch Demo:
 * - Procedural 4-tile RGBA tileset (ats_xrsprite_from_rgba + ats_win_sprite_draw_tilemap)
 * - Arrow keys / WASD camera scrolling with frustum culling
 * - Batched flipped & animated entities (ats_win_sprite_draw_batch)
 * - Embedded XPM & disk sprite loading (ats_xrsprite_from_xpm / ats_xrsprite_load)
 * ============================================================ */
void sprite_box(__ATS_MENU__) {
	ats_t f = {0};
	if (!ats_window(&f, "2D Tilemap + Sprite Batch (Arrows/WASD, ESC)", W, H, true))
		return;

	/* 1. Build a 64x16 procedural RGBA tileset (4 tiles of 16x16: 1=Grass, 2=Brick, 3=Water, 4=Gem) */
	const int tw = 16, th = 16, num_tiles = 4;
	const int sheet_w = tw * num_tiles, sheet_h = th;
	unsigned char sheet_rgba[64 * 16 * 4];
	memset(sheet_rgba, 0, sizeof(sheet_rgba));

	int tx, ty, tid;
	for (tid = 0; num_tiles > tid; tid++) {
		for (ty = 0; th > ty; ty++) {
			for (tx = 0; tw > tx; tx++) {
				int px = tid * tw + tx;
				size_t idx = ((size_t)ty * sheet_w + (size_t)px) * 4;
				uint8_t r = 0, g = 0, b = 0, a = 255;

				if (tid == 0) {
					/* Tile 1: Grass with subtle blades */
					bool blade = ((tx * 7 + ty * 13) % 11) == 0;
					r = blade ? 72 : 46;
					g = blade ? 168 : 132;
					b = blade ? 68 : 54;
				} else if (tid == 1) {
					/* Tile 2: Stone brick with mortar lines */
					bool mortar = (ty == 0 || ty == 8 || (tx == 0 && 8 > ty) || (tx == 8 && ty > 7));
					r = mortar ? 62 : 122;
					g = mortar ? 68 : 130;
					b = mortar ? 82 : 146;
				} else if (tid == 2) {
					/* Tile 3: Water with wave highlights */
					bool wave = ((ty == 4 || ty == 12) && ((tx + ty) % 6) > 2);
					r = wave ? 110 : 32;
					g = wave ? 195 : 108;
					b = wave ? 245 : 196;
				} else {
					/* Tile 4: Transparent Gem / Pickup sprite */
					double dx = (tx - 7.5) / 6.5;
					double dy = (ty - 7.5) / 6.5;
					double manhattan = fabs(dx) + fabs(dy);
					if (manhattan > 1.0) {
						a = 0;
					} else {
						r = 255;
						g = (uint8_t)(180 + 70 * (1.0 - manhattan));
						b = (uint8_t)(40 + 140 * (1.0 - manhattan));
					}
				}
				sheet_rgba[idx + 0] = r;
				sheet_rgba[idx + 1] = g;
				sheet_rgba[idx + 2] = b;
				sheet_rgba[idx + 3] = a;
			}
		}
	}
	ats_xrsprite tileset = ats_xrsprite_from_rgba(NULL, sheet_rgba, sheet_w, sheet_h);

	/* 2. Build a 32x24 level map (0=empty, 1=grass, 2=brick border/pillars, 3=water moat) */
	enum { MAP_COLS = 32, MAP_ROWS = 24 };
	int level_map[MAP_COLS * MAP_ROWS];
	int r, c;
	for (r = 0; MAP_ROWS > r; r++) {
		for (c = 0; MAP_COLS > c; c++) {
			if (r == 0 || c == 0 || r == MAP_ROWS - 1 || c == MAP_COLS - 1) {
				level_map[r * MAP_COLS + c] = 2; /* Border walls */
			} else if ((r == 6 || r == 17) && c > 4 && 27 > c) {
				level_map[r * MAP_COLS + c] = 3; /* Water channels */
			} else if ((c % 6 == 0) && (r % 5 == 0)) {
				level_map[r * MAP_COLS + c] = 2; /* Stone pillars */
			} else {
				level_map[r * MAP_COLS + c] = 1; /* Grass floor */
			}
		}
	}

	/* 3. Load XPM + Disk sprites */
	ats_xrsprite sp_xpm = ats_xrsprite_from_xpm(NULL, icon_32x32);
	int xpm_w = 32, xpm_h = 32;
	ats_xrsprite_size(sp_xpm, &xpm_w, &xpm_h);

	ats_xrsprite sp_disk = ats_xrsprite_load(NULL, "../share/pixmaps/athena.xpm");
	if (!sp_disk)
		sp_disk = ats_xrsprite_load(NULL, "./share/pixmaps/athena.xpm");
	int disk_w = 0, disk_h = 0;
	ats_xrsprite_size(sp_disk, &disk_w, &disk_h);

	const int dst_tile = 32; /* 2x scaled 16x16 tiles */
	const int world_w = MAP_COLS * dst_tile;
	const int world_h = MAP_ROWS * dst_tile;
	int cam_x = 0, cam_y = 0;
	double tick = 0.0;
	int64_t now = ats_time();

	while (ats_graphics_loop(&f) == 0) {
		if (f.keys[27]) /* ESC */
			break;

		/* Scroll camera with Arrow keys (17=Up, 18=Down, 19=Right, 20=Left) or WASD */
		int speed = 5;
		if (f.keys[20] || f.keys['A'] || f.keys['a']) cam_x -= speed;
		if (f.keys[19] || f.keys['D'] || f.keys['d']) cam_x += speed;
		if (f.keys[17] || f.keys['W'] || f.keys['w']) cam_y -= speed;
		if (f.keys[18] || f.keys['S'] || f.keys['s']) cam_y += speed;

		if (0 > cam_x) cam_x = 0;
		if (0 > cam_y) cam_y = 0;
		if (cam_x > world_w - f.buf_w) cam_x = world_w - f.buf_w;
		if (cam_y > world_h - f.buf_h) cam_y = world_h - f.buf_h;

		/* Clear CPU base buffer & draw HUD */
		fenster_rect(&f, 0, 0, f.buf_w, f.buf_h, 0x111827);

		/* 1. Render scrolling 2D tilemap with frustum culling */
		ats_win_sprite_draw_tilemap(&f, tileset,
			tw, th, dst_tile, dst_tile,
			level_map, MAP_COLS, MAP_ROWS,
			cam_x, cam_y, 0, 0, f.buf_w, f.buf_h);

		/* 2. Build & batch-draw 12 patrolling/flipped/pulsing gem & brick entities */
		ats_xrsprite_item batch[12];
		int i;
		for (i = 0; 12 > i; i++) {
			double phase = tick * 0.05 + i * 0.55;
			int wx = 96 + (i % 4) * 210 + (int)(sin(phase) * 48.0);
			int wy = 96 + (i / 4) * 210 + (int)(cos(phase * 0.8) * 18.0);
			bool moving_left = 0.0 > cos(phase);

			batch[i].src_x = 3 * tw; /* Tile 4 (Gem) from tileset atlas */
			batch[i].src_y = 0;
			batch[i].src_w = tw;
			batch[i].src_h = th;
			batch[i].dst_x = wx - cam_x;
			batch[i].dst_y = wy - cam_y;
			batch[i].dst_w = 28;
			batch[i].dst_h = 28;
			batch[i].angle_deg = sin(phase) * 20.0;
			batch[i].alpha = (uint8_t)(190 + 65 * sin(phase * 2.0));
			batch[i].flags = moving_left ? ATS_SPRITE_FLIP_H : ATS_SPRITE_FLIP_NONE;
		}
		ats_win_sprite_draw_batch(&f, tileset, batch, 12);

		/* 3. Draw XPM & disk sprites in world/cursor space */
		if (sp_xpm) {
			ats_win_sprite_draw_ex(&f, sp_xpm,
				0, 0, xpm_w, xpm_h,
				160 - cam_x, 160 - cam_y, xpm_w * 2, xpm_h * 2,
				sin(tick * 0.04) * 15.0, 255);
		}
		if (sp_disk && disk_w > 0 && disk_h > 0) {
			int mx = (f.x > 0) ? f.x - disk_w / 2 : f.buf_w - disk_w - 12;
			int my = (f.y > 0) ? f.y - disk_h / 2 : 36;
			ats_win_sprite_draw(&f, sp_disk, mx, my);
		}

		/* Translucent GPU XRender HUD bar + drop-shadowed text on top of sprites */
		char hud[96];
		snprintf(hud, sizeof(hud), "ARROWS/WASD: SCROLL (%d, %d) | ESC: QUIT", cam_x, cam_y);
		ats_win_xr_rect(&f, 0, 0, f.buf_w, 22, 0x0F172ACC);
		ats_win_xr_text(&f, NULL, 9, 16, hud, 0x000000AA);
		ats_win_xr_text(&f, NULL, 8, 15, hud, 0xF8FAFCFF);

		tick += 1.0;
		int64_t time = ats_time();
		if (1000 / 60 > time - now)
			ats_sleep((1000 / 60) - (time - now));
		now = time;
	}

	ats_xrsprite_free(sp_disk);
	ats_xrsprite_free(sp_xpm);
	ats_xrsprite_free(tileset);
	ats_close(&f);
}

/* ============================================================
 * A small example demonstrating keymaps/keycodes:
 * - On all platforms keys usually correspond to upper-case ASCII
 * - Enter code is 10, Tab is 9, Backspace is 8, Escape is 27
 * - Delete is 127, Space is 32
 * - Modifiers are: Ctrl=1, Shift=2, Ctrl+Shift=3
 *
 * This demo prints currently pressed keys with modifiers.
 * ============================================================ */
void key_box(__ATS_MENU__) {
	ats_t f = {0};
	ats_window(&f, "Press any key...", W, H, true);
	int64_t now = ats_time();
	int i;
	while (ats_graphics_loop(&f) == 0) {
		int has_keys = 0;
		char s[32];
		char *p = s;
		for (i = 0; i < 128; i++) {
			if (f.keys[i]) {
				has_keys = 1;
				*p++ = i;
			}
		}
		*p = '\0';
		fenster_rect(&f, 0, 0, f.buf_w, f.buf_h, 0);
		/* draw mouse "pointer" */
		if (f.x > 5 && f.y > 5 && f.x < f.buf_w - 5 && f.y < f.buf_h - 5) {
			fenster_rect(&f, f.x - 3, f.y - 3, 6, 6, f.mouse ? 0xffffff : 0xff0000);
		}
		fenster_text(&f, 8, 8, s, 4, 0xffffff);
		if (has_keys) {
			if (f.mod & 1) {
				fenster_text(&f, 8, 40, "Ctrl", 4, 0xffffff);
			}
			if (f.mod & 2) {
				fenster_text(&f, 8, 80, "Shift", 4, 0xffffff);
			}
		}
		if (f.keys[27]) {
			break;
		}
		int64_t time = ats_time();
		if (time - now < 1000 / 60) {
			ats_sleep(time - now);
		}
		now = time;
	}
	ats_close(&f);
}

/* ============================================================
 * A very minimal example of a Fenster app:
 * - Opens a window
 * - Starts a loop
 * - Changes pixel colours based on some "shader" formula
 * - Sleeps if needed to maintain a frame rate of 60 FPS
 * - Closes a window
 * ============================================================ */
void color_box(__ATS_MENU__) {
	int i, j;
	ats_t f = {0};
	ats_window(&f, "hello", W, H, true);
	uint32_t t = 0;
	int64_t now = ats_time();
	while (ats_graphics_loop(&f) == 0) {
		t++;
		for (i = 0; i < f.buf_w; i++) {
			for (j = 0; j < f.buf_h; j++) {
			  /* White noise: */
				//ats_pixel(&f, i, j) = (rand() << 16) ^ (rand() << 8) ^ rand();

			  /* Colorful and moving: */
				ats_pixel(&f, i, j) = i * j * t;

			  /* Munching squares: */
				//ats_pixel(&f, i, j) = i ^ j ^ t;
			}
		}

		int64_t time = ats_time();
		if (time - now < 1000 / 60) {
			ats_sleep(time - now);
		}

		now = time;
	}

	ats_close(&f);
}

#define IDC_FIELD1	10
#define IDC_FIELD2 	20
#define IDC_FIELD3	30
#define IDC_FIELD4	40

void form_prompt(__ATS_MENU__) {
	ats_t ui = {0};
	ats_dialog_t form[] = {
			{IDC_FIELD1, field_text, "Name", "Free alternative to the Motif XmTextField", 290, 40, 1},
			{IDC_FIELD2, field_secret, "Password", "Fixed Length", 130, 0, 8},
			{IDC_FIELD3, field_text, NULL, "No Echo", 90, 6, 4},
			{IDC_FIELD4, field_text, NULL, "No Pending Delete", 160, 16, 10},
	};

	ats_dialog_box(&ui, "Form Fill", form, 4, (ats_form_cb)data);
	ats_active(&ui);
	ats_destroy(&ui);
}

void message_box(__ATS_MENU__) {
	ats_buttons buttons = {0};
	char lang_bt_eng[] = "English";

	buttons[0].label = lang_bt_eng;
	int res = ats_message_box("Language",
		"Please choose a language.", buttons, 1);
	printf("messageBox return %d\n", res);

	if (res == 1) {
		buttons[0].label = "No";
		buttons[1].label = "Yes";
		buttons[2].label = "Maybe";
		res = ats_message_box("Answer this question",
			"Do you like to program in C language?", buttons, 3);
		printf("messageBox return %d\n", res);
		if (res == 1) {
			buttons[0].label = "Accept";
			res = ats_message_box("Oops",
				"Unfortunately, you are a bad person.\nThere is nothing I can do for you.", buttons, 1);
			printf("messageBox return %d\n", res);
		}
	}
}

void web_box(__ATS_MENU__) {
	ats_t ui = {0};
	if (ats_webview(&ui, "Webview", "https://en.wikipedia.org/wiki/WebView", 800, 400, false)) {
		ats_webactive(&ui);
		ats_webdestroy(&ui);
	}
}

#define ID_FILE_OPEN	1
#define ID_FILE_FORM 	2
#define ID_MODE_ALERT	3
#define ID_MODE_ARCADE	4
#define ID_MODE_KEY 	5
#define ID_FILE_SAVE 	6
#define ID_WEB_BOX		7
#define ID_MODE_SPRITE	8

int main(int argc, char **argv) {
	int error = -1;
	ats_t ui = {0};
	if (ats_window(&ui, "Skeleton", 600, 600, false)
		&& ats_menubar_set(&ui, 2)) {
		menuitem_t items[] = {
			{ID_FILE_OPEN, "Open", (_menu_cb)ats_open_dialog, "O", NULL},
			{ID_FILE_SAVE, "Save", (_menu_cb)ats_save_dialog, "S", NULL},
			{__ATS_SEPERATOR__},
			{ID_FILE_FORM, "Form", form_prompt, "F", NULL},
		};

		menuitem_t items_two[] = {
			{ID_MODE_ALERT, "Alert Box", message_box, "A", NULL},
			{ID_MODE_ARCADE, "Arcade Box", color_box, "B", NULL},
			{ID_MODE_KEY, "Key Box", key_box, "K", NULL},
			{ID_MODE_SPRITE, "Sprite Box", sprite_box, "P", NULL},
			{__ATS_SEPERATOR__},
			{ID_WEB_BOX, "Webview Box", web_box, "W", NULL},
		};

		if (!ats_font_set(&ui, helvetica)
			|| !ats_menu_set(&ui, 0, items, 4, 1, "File")
			|| !ats_menu_set(&ui, 1, items_two, 6, 2, "Mode")) {
			error = -2;
		}

		if (error == -1)
			error = ats_handler(&ui);

		ats_close(&ui);
	}

	return error;
}