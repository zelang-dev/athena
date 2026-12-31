#include <X11/Intrinsic.h>
#include "xrCanvasP.h"
#include <X11/StringDefs.h>
#include <X11/keysym.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <Xaw95/Traversal.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Compact 8x12 ASCII (32..126) 1-bit bitmap font for zero-dependency XRender GlyphSet.
 * Uploaded to the X server as 8-bit anti-aliased (A8) alpha masks so sub-pixel/alpha
 * blending works identically to modern font engines without Xft/FreeType. */
static const uint8_t font8x12_ascii[95][12] = {
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* ' ' */
	{0x00,0x18,0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x18,0x00,0x00}, /* '!' */
	{0x00,0x36,0x36,0x24,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* '"' */
	{0x00,0x36,0x36,0x7F,0x36,0x36,0x7F,0x36,0x36,0x00,0x00,0x00}, /* '#' */
	{0x0C,0x3E,0x63,0x60,0x3C,0x0E,0x63,0x63,0x3E,0x0C,0x00,0x00}, /* '$' */
	{0x00,0x62,0x66,0x0C,0x18,0x30,0x66,0x46,0x00,0x00,0x00,0x00}, /* '%' */
	{0x00,0x1C,0x36,0x36,0x1C,0x3B,0x6E,0x66,0x3B,0x00,0x00,0x00}, /* '&' */
	{0x00,0x18,0x18,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* ''' */
	{0x00,0x0E,0x18,0x30,0x30,0x30,0x30,0x18,0x0E,0x00,0x00,0x00}, /* '(' */
	{0x00,0x38,0x0C,0x06,0x06,0x06,0x06,0x0C,0x38,0x00,0x00,0x00}, /* ')' */
	{0x00,0x00,0x36,0x1C,0x7F,0x1C,0x36,0x00,0x00,0x00,0x00,0x00}, /* '*' */
	{0x00,0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00,0x00,0x00,0x00}, /* '+' */
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30,0x00,0x00}, /* ',' */
	{0x00,0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* '-' */
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00}, /* '.' */
	{0x00,0x02,0x06,0x0C,0x18,0x30,0x60,0x40,0x00,0x00,0x00,0x00}, /* '/' */
	{0x00,0x3C,0x66,0x6E,0x76,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* '0' */
	{0x00,0x18,0x38,0x78,0x18,0x18,0x18,0x18,0x7E,0x00,0x00,0x00}, /* '1' */
	{0x00,0x3C,0x66,0x06,0x0C,0x18,0x30,0x60,0x7E,0x00,0x00,0x00}, /* '2' */
	{0x00,0x3C,0x66,0x06,0x1C,0x06,0x06,0x66,0x3C,0x00,0x00,0x00}, /* '3' */
	{0x00,0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0x0C,0x00,0x00,0x00}, /* '4' */
	{0x00,0x7E,0x60,0x7C,0x06,0x06,0x06,0x66,0x3C,0x00,0x00,0x00}, /* '5' */
	{0x00,0x1C,0x30,0x60,0x7C,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* '6' */
	{0x00,0x7E,0x66,0x06,0x0C,0x18,0x18,0x18,0x18,0x00,0x00,0x00}, /* '7' */
	{0x00,0x3C,0x66,0x66,0x3C,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* '8' */
	{0x00,0x3C,0x66,0x66,0x3E,0x06,0x0C,0x18,0x38,0x00,0x00,0x00}, /* '9' */
	{0x00,0x00,0x00,0x18,0x18,0x00,0x18,0x18,0x00,0x00,0x00,0x00}, /* ':' */
	{0x00,0x00,0x00,0x18,0x18,0x00,0x18,0x18,0x30,0x00,0x00,0x00}, /* ';' */
	{0x00,0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00,0x00,0x00,0x00}, /* '<' */
	{0x00,0x00,0x00,0x7E,0x00,0x7E,0x00,0x00,0x00,0x00,0x00,0x00}, /* '=' */
	{0x00,0x30,0x18,0x0C,0x06,0x0C,0x18,0x30,0x00,0x00,0x00,0x00}, /* '>' */
	{0x00,0x3C,0x66,0x06,0x0C,0x18,0x18,0x00,0x18,0x00,0x00,0x00}, /* '?' */
	{0x00,0x3C,0x66,0x6E,0x6A,0x6E,0x60,0x62,0x3C,0x00,0x00,0x00}, /* '@' */
	{0x00,0x18,0x3C,0x66,0x66,0x7E,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'A' */
	{0x00,0x7C,0x66,0x66,0x7C,0x66,0x66,0x66,0x7C,0x00,0x00,0x00}, /* 'B' */
	{0x00,0x3C,0x66,0x60,0x60,0x60,0x60,0x66,0x3C,0x00,0x00,0x00}, /* 'C' */
	{0x00,0x78,0x6C,0x66,0x66,0x66,0x66,0x6C,0x78,0x00,0x00,0x00}, /* 'D' */
	{0x00,0x7E,0x60,0x60,0x7C,0x60,0x60,0x60,0x7E,0x00,0x00,0x00}, /* 'E' */
	{0x00,0x7E,0x60,0x60,0x7C,0x60,0x60,0x60,0x60,0x00,0x00,0x00}, /* 'F' */
	{0x00,0x3C,0x66,0x60,0x60,0x6E,0x66,0x66,0x3E,0x00,0x00,0x00}, /* 'G' */
	{0x00,0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'H' */
	{0x00,0x3C,0x18,0x18,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00}, /* 'I' */
	{0x00,0x1E,0x06,0x06,0x06,0x06,0x66,0x66,0x3C,0x00,0x00,0x00}, /* 'J' */
	{0x00,0x66,0x6C,0x78,0x70,0x78,0x6C,0x66,0x66,0x00,0x00,0x00}, /* 'K' */
	{0x00,0x60,0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0x00,0x00,0x00}, /* 'L' */
	{0x00,0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x63,0x00,0x00,0x00}, /* 'M' */
	{0x00,0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'N' */
	{0x00,0x3C,0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* 'O' */
	{0x00,0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0x60,0x00,0x00,0x00}, /* 'P' */
	{0x00,0x3C,0x66,0x66,0x66,0x66,0x6E,0x3C,0x0E,0x00,0x00,0x00}, /* 'Q' */
	{0x00,0x7C,0x66,0x66,0x7C,0x6C,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'R' */
	{0x00,0x3C,0x66,0x60,0x3C,0x06,0x06,0x66,0x3C,0x00,0x00,0x00}, /* 'S' */
	{0x00,0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00,0x00,0x00}, /* 'T' */
	{0x00,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* 'U' */
	{0x00,0x66,0x66,0x66,0x66,0x66,0x3C,0x3C,0x18,0x00,0x00,0x00}, /* 'V' */
	{0x00,0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x63,0x00,0x00,0x00}, /* 'W' */
	{0x00,0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'X' */
	{0x00,0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x18,0x00,0x00,0x00}, /* 'Y' */
	{0x00,0x7E,0x06,0x0C,0x18,0x30,0x60,0x60,0x7E,0x00,0x00,0x00}, /* 'Z' */
	{0x00,0x3C,0x30,0x30,0x30,0x30,0x30,0x30,0x3C,0x00,0x00,0x00}, /* '[' */
	{0x00,0x40,0x60,0x30,0x18,0x0C,0x06,0x02,0x00,0x00,0x00,0x00}, /* '\' */
	{0x00,0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00,0x00,0x00}, /* ']' */
	{0x00,0x18,0x3C,0x66,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* '^' */
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00,0x00}, /* '_' */
	{0x00,0x30,0x18,0x0C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* '`' */
	{0x00,0x00,0x00,0x3C,0x06,0x3E,0x66,0x66,0x3E,0x00,0x00,0x00}, /* 'a' */
	{0x00,0x60,0x60,0x7C,0x66,0x66,0x66,0x66,0x7C,0x00,0x00,0x00}, /* 'b' */
	{0x00,0x00,0x00,0x3C,0x66,0x60,0x60,0x66,0x3C,0x00,0x00,0x00}, /* 'c' */
	{0x00,0x06,0x06,0x3E,0x66,0x66,0x66,0x66,0x3E,0x00,0x00,0x00}, /* 'd' */
	{0x00,0x00,0x00,0x3C,0x66,0x7E,0x60,0x66,0x3C,0x00,0x00,0x00}, /* 'e' */
	{0x00,0x1C,0x36,0x30,0x7C,0x30,0x30,0x30,0x30,0x00,0x00,0x00}, /* 'f' */
	{0x00,0x00,0x00,0x3E,0x66,0x66,0x66,0x3E,0x06,0x66,0x3C,0x00}, /* 'g' */
	{0x00,0x60,0x60,0x7C,0x66,0x66,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'h' */
	{0x00,0x18,0x00,0x38,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00}, /* 'i' */
	{0x00,0x0C,0x00,0x1C,0x0C,0x0C,0x0C,0x0C,0x6C,0x6C,0x38,0x00}, /* 'j' */
	{0x00,0x60,0x60,0x66,0x6C,0x78,0x6C,0x66,0x66,0x00,0x00,0x00}, /* 'k' */
	{0x00,0x38,0x18,0x18,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00}, /* 'l' */
	{0x00,0x00,0x00,0x66,0x7F,0x7F,0x6B,0x63,0x63,0x00,0x00,0x00}, /* 'm' */
	{0x00,0x00,0x00,0x7C,0x66,0x66,0x66,0x66,0x66,0x00,0x00,0x00}, /* 'n' */
	{0x00,0x00,0x00,0x3C,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00}, /* 'o' */
	{0x00,0x00,0x00,0x7C,0x66,0x66,0x66,0x7C,0x60,0x60,0x60,0x00}, /* 'p' */
	{0x00,0x00,0x00,0x3E,0x66,0x66,0x66,0x3E,0x06,0x06,0x06,0x00}, /* 'q' */
	{0x00,0x00,0x00,0x6E,0x76,0x60,0x60,0x60,0x60,0x00,0x00,0x00}, /* 'r' */
	{0x00,0x00,0x00,0x3E,0x60,0x3C,0x06,0x66,0x3C,0x00,0x00,0x00}, /* 's' */
	{0x00,0x30,0x30,0x7C,0x30,0x30,0x30,0x36,0x1C,0x00,0x00,0x00}, /* 't' */
	{0x00,0x00,0x00,0x66,0x66,0x66,0x66,0x66,0x3E,0x00,0x00,0x00}, /* 'u' */
	{0x00,0x00,0x00,0x66,0x66,0x66,0x66,0x3C,0x18,0x00,0x00,0x00}, /* 'v' */
	{0x00,0x00,0x00,0x63,0x63,0x6B,0x7F,0x36,0x36,0x00,0x00,0x00}, /* 'w' */
	{0x00,0x00,0x00,0x66,0x3C,0x18,0x3C,0x66,0x66,0x00,0x00,0x00}, /* 'x' */
	{0x00,0x00,0x00,0x66,0x66,0x66,0x66,0x3E,0x06,0x66,0x3C,0x00}, /* 'y' */
	{0x00,0x00,0x00,0x7E,0x0C,0x18,0x30,0x60,0x7E,0x00,0x00,0x00}, /* 'z' */
	{0x00,0x0E,0x18,0x18,0x70,0x18,0x18,0x18,0x0E,0x00,0x00,0x00}, /* '{' */
	{0x00,0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x18,0x00,0x00,0x00}, /* '|' */
	{0x00,0x70,0x18,0x18,0x0E,0x18,0x18,0x18,0x70,0x00,0x00,0x00}, /* '}' */
	{0x00,0x32,0x4C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}  /* '~' */
};

/* Upload built-in 8x12 ASCII glyphs into an XRenderFont (Pure XRender, Zero Xft) */
void InitBuiltinFont(Display *dpy, XRenderPictFormat *a8_fmt, XRenderFont *out_font) {
	memset(out_font, 0, sizeof(XRenderFont));
	out_font->dpy = dpy;
	out_font->glyphset = XRenderCreateGlyphSet(dpy, a8_fmt);
	out_font->ascent = 9;
	out_font->descent = 3;

	Glyph gids[95];
	XGlyphInfo ginfos[95];
	uint8_t *alpha_buf = calloc(95, 8 * 12);
	int i, row, col;

	for (i = 0; i < 95; i++) {
		int code = 32 + i;
		gids[i] = (Glyph)code;
		ginfos[i].width = 8;
		ginfos[i].height = 12;
		ginfos[i].x = 0;
		ginfos[i].y = 9; /* Baseline offset */
		ginfos[i].xOff = 8; /* Horizontal advance */
		ginfos[i].yOff = 0;
		out_font->advances[code] = 8;

		uint8_t *dst = alpha_buf + (i * 8 * 12);
		for (row = 0; row < 12; row++) {
			uint8_t bits = font8x12_ascii[i][row];
			for (col = 0; col < 8; col++) {
				dst[row * 8 + col] = (bits & (0x80 >> col)) ? 0xFF : 0x00;
			}
		}
	}

	XRenderAddGlyphs(dpy, out_font->glyphset, gids, ginfos, 95, (const char *)alpha_buf, 95 * 8 * 12);
	free(alpha_buf);
}

/* ============================================================================
 * Zero-Dependency X11 .bdf (Glyph Bitmap Distribution Format) Loader
 * ============================================================================ */
static int HexNibble(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

XRenderFont *XrLoadBDFFont(Display *dpy, const char *bdf_path) {
	if (!dpy || !bdf_path) return NULL;
	FILE *fp = fopen(bdf_path, "r");
	if (!fp) return NULL;

	XRenderPictFormat *a8_fmt = XRenderFindStandardFormat(dpy, PictStandardA8);
	if (!a8_fmt) {
		fclose(fp);
		return NULL;
	}

	XRenderFont *font = calloc(1, sizeof(XRenderFont));
	if (!font) {
		fclose(fp);
		return NULL;
	}
	font->dpy = dpy;
	font->glyphset = XRenderCreateGlyphSet(dpy, a8_fmt);
	font->ascent = 12;
	font->descent = 3;

	char line[512];
	int fbb_h = 12, fbb_yoff = -3;
	int has_ascent = 0, has_descent = 0;
	int in_char = 0, encoding = -1, dwidth_x = 0, dwidth_y = 0;
	int bbw = 0, bbh = 0, bbxoff = 0, bbyoff = 0;

	while (fgets(line, sizeof(line), fp)) {
		size_t len = strlen(line);
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
			line[--len] = '\0';
		}

		if (!in_char) {
			if (strncmp(line, "FONTBOUNDINGBOX ", 16) == 0) {
				int fbb_w, fbb_xoff;
				if (sscanf(line + 16, "%d %d %d %d", &fbb_w, &fbb_h, &fbb_xoff, &fbb_yoff) == 4) {
					if (!has_ascent)  font->ascent = fbb_h + fbb_yoff;
					if (!has_descent) font->descent = -fbb_yoff;
				}
			} else if (strncmp(line, "FONT_ASCENT ", 12) == 0) {
				font->ascent = atoi(line + 12);
				has_ascent = 1;
			} else if (strncmp(line, "FONT_DESCENT ", 13) == 0) {
				font->descent = atoi(line + 13);
				has_descent = 1;
			} else if (strncmp(line, "STARTCHAR ", 10) == 0) {
				in_char = 1;
				encoding = -1;
				dwidth_x = dwidth_y = 0;
				bbw = bbh = bbxoff = bbyoff = 0;
			}
		} else {
			if (strncmp(line, "ENCODING ", 9) == 0) {
				encoding = atoi(line + 9);
			} else if (strncmp(line, "DWIDTH ", 7) == 0) {
				sscanf(line + 7, "%d %d", &dwidth_x, &dwidth_y);
			} else if (strncmp(line, "BBX ", 4) == 0) {
				sscanf(line + 4, "%d %d %d %d", &bbw, &bbh, &bbxoff, &bbyoff);
			} else if (strcmp(line, "BITMAP") == 0) {
				int upload = (encoding >= 0 && encoding < 256);
				int upload_w = (bbw > 0) ? bbw : 1;
				int upload_h = (bbh > 0) ? bbh : 1;
				int stride = (upload_w + 3) & ~3; /* XRender requires 4-byte padded rows */
				size_t buf_size = (size_t)stride * (size_t)upload_h;
				uint8_t *alpha_buf = upload ? calloc(1, buf_size) : NULL;
				int row, col;

				for (row = 0; row < bbh; row++) {
					if (!fgets(line, sizeof(line), fp)) break;
					if (!upload || !alpha_buf) continue;

					const char *p = line;
					while (*p && isspace((unsigned char)*p)) p++;

					for (col = 0; col < bbw; col++) {
						int hex_idx = col / 4;
						int bit_idx = 3 - (col % 4);
						int nib = (p[hex_idx] != '\0') ? HexNibble(p[hex_idx]) : 0;
						if (nib < 0) nib = 0;
						alpha_buf[row * stride + col] = (nib & (1 << bit_idx)) ? 0xFF : 0x00;
					}
				}

				if (upload && alpha_buf) {
					int adv_x = dwidth_x;
					if (adv_x <= 0) {
						adv_x = (encoding == 32) ? (font->ascent > 0 ? font->ascent / 2 : 4)
							: (bbw > 0 ? bbw + 1 : 6);
					}
					Glyph gid = (Glyph)encoding;
					XGlyphInfo gi;
					gi.width = (unsigned short)upload_w;
					gi.height = (unsigned short)upload_h;
					gi.x = (short)(-bbxoff);
					gi.y = (short)(bbh + bbyoff);
					gi.xOff = (short)adv_x;
					gi.yOff = (short)dwidth_y;

					XRenderAddGlyphs(dpy, font->glyphset, &gid, &gi, 1,
						(const char *)alpha_buf, (int)buf_size);
					font->advances[encoding] = (uint16_t)adv_x;
					free(alpha_buf);
				}
			} else if (strcmp(line, "ENDCHAR") == 0) {
				in_char = 0;
			}
		}
	}

	fclose(fp);
	return font;
}

void XrFreeFont(XRenderFont *font) {
	if (!font) return;
	if (font->dpy && font->glyphset) {
		XRenderFreeGlyphSet(font->dpy, font->glyphset);
	}
	free(font);
}

void XrSetFont(XRenderDrawContext *ctx, XRenderFont *font) {
	if (ctx && font) {
		ctx->font = font;
	}
}

/* Create a 1x1 repeating solid color Picture brush */
Picture CreateSolidBrush(Display *dpy, Drawable draw, XRenderColor *color) {
	Pixmap pm = XCreatePixmap(dpy, draw, 1, 1, 32);
	XRenderPictFormat *fmt = XRenderFindStandardFormat(dpy, PictStandardARGB32);
	XRenderPictureAttributes pa;
	pa.repeat = RepeatNormal;
	Picture pic = XRenderCreatePicture(dpy, pm, fmt, CPRepeat, &pa);
	XRenderFillRectangle(dpy, PictOpSrc, pic, color, 0, 0, 1, 1);
	XFreePixmap(dpy, pm);
	return pic;
}

/* Forward declarations of Xt Class Methods & Interactive Actions */
static void Initialize(Widget req, Widget new_w, ArgList args, Cardinal *num_args);
static void Realize(Widget w, XtValueMask *value_mask, XSetWindowAttributes *attrs);
static void Resize(Widget w);
static void Redisplay(Widget w, XEvent *event, Region region);
static void Destroy(Widget w);
static Boolean SetValues(Widget current, Widget request, Widget new_w, ArgList args, Cardinal *num_args);
static Boolean AcceptFocus(Widget w, Time *time);

static void ActionEnter(Widget w, XEvent *event, String *params, Cardinal *num_params);
static void ActionLeave(Widget w, XEvent *event, String *params, Cardinal *num_params);
static void ActionPress(Widget w, XEvent *event, String *params, Cardinal *num_params);
static void ActionRelease(Widget w, XEvent *event, String *params, Cardinal *num_params);
static void ActionFocusIn(Widget w, XEvent *event, String *params, Cardinal *num_params);
static void ActionFocusOut(Widget w, XEvent *event, String *params, Cardinal *num_params);
static void ActionKeyActivate(Widget w, XEvent *event, String *params, Cardinal *num_params);
static void ActionInput(Widget w, XEvent *event, String *params, Cardinal *num_params);
static void ActionTabNext(Widget w, XEvent *event, String *params, Cardinal *num_params);
static void ActionTabPrev(Widget w, XEvent *event, String *params, Cardinal *num_params);

/* Default Translation Table (Supports Button/Toggle/Radio hover, press, keyboard focus & custom input) */
static char defaultTranslations[] =
"<EnterWindow>:       enter()\n\
     <LeaveWindow>:       leave()\n\
     <Btn1Down>:          press() input()\n\
     <Btn1Up>:            release() input()\n\
     <BtnDown>:           input()\n\
     <BtnUp>:             input()\n\
     <BtnMotion>:         input()\n\
     <FocusIn>:           focusIn()\n\
     <FocusOut>:          focusOut()\n\
     <KeyDown>space:      keyActivate() input()\n\
     <KeyDown>Return:     keyActivate() input()\n\
     Shift<KeyDown>Tab:   tabPrev()\n\
     <KeyDown>Tab:        tabNext()\n\
     <KeyDown>:           input()\n\
     <KeyUp>:             input()";

static XtActionsRec actionsList[] = {
	{"enter",       ActionEnter},
	{"leave",       ActionLeave},
	{"press",       ActionPress},
	{"release",     ActionRelease},
	{"focusIn",     ActionFocusIn},
	{"focusOut",    ActionFocusOut},
	{"keyActivate", ActionKeyActivate},
	{"tabNext",     ActionTabNext},
	{"tabPrev",     ActionTabPrev},
	{"input",       ActionInput}
};

/* Widget Resources (Includes full XtRPixel theme colors configurable via C or Xresources) */
#define offset(field) XtOffsetOf(XRenderCanvasRec, canvas.field)
static XtResource resources[] = {
	{XtNdoubleBuffer, XtCDoubleBuffer, XtRBoolean, sizeof(Boolean),
	  offset(double_buffer), XtRImmediate, (XtPointer)True},
	{XtNalpha, XtCAlpha, XtRUnsignedChar, sizeof(unsigned char),
	  offset(alpha), XtRImmediate, (XtPointer)255},
	{XtNforeground, XtCForeground, XtRPixel, sizeof(Pixel),
	  offset(foreground), XtRString, "rgb:1c/22/2e"},
	{XtNsurfaceColor, XtCSurfaceColor, XtRPixel, sizeof(Pixel),
	  offset(surface_color), XtRString, "rgb:e0/e5/ee"},
	{XtNhoverColor, XtCHoverColor, XtRPixel, sizeof(Pixel),
	  offset(hover_color), XtRString, "rgb:ec/f2/fc"},
	{XtNpressedColor, XtCPressedColor, XtRPixel, sizeof(Pixel),
	  offset(pressed_color), XtRString, "rgb:24/56/a8"},
	{XtNaccentColor, XtCAccentColor, XtRPixel, sizeof(Pixel),
	  offset(accent_color), XtRString, "rgb:30/70/d0"},
	{XtNborderColor, XtCBorderColor, XtRPixel, sizeof(Pixel),
	  offset(border_color), XtRString, "rgb:94/9e/af"},
	{XtNfocusColor, XtCFocusColor, XtRPixel, sizeof(Pixel),
	  offset(focus_color), XtRString, "rgb:38/84/f4"},
	{XtNactiveTextColor, XtCActiveTextColor, XtRPixel, sizeof(Pixel),
	  offset(active_text_color), XtRString, "rgb:ff/ff/ff"},
	{XtNlabel, XtCLabel, XtRString, sizeof(String),
	  offset(label), XtRString, NULL},
	{XtNtoggleMode, XtCToggleMode, XtRBoolean, sizeof(Boolean),
	  offset(toggle_mode), XtRImmediate, (XtPointer)False},
	{XtNstate, XtCState, XtRBoolean, sizeof(Boolean),
	  offset(state), XtRImmediate, (XtPointer)False},
	{XtNhighlightThickness, XtCHighlightThickness, XtRDimension, sizeof(Dimension),
	  offset(highlight_thickness), XtRImmediate, (XtPointer)2},
	{XtNcornerRadius, XtCCornerRadius, XtRDimension, sizeof(Dimension),
	  offset(corner_radius), XtRImmediate, (XtPointer)6},
	{XtNradioGroup, XtCRadioGroup, XtRWidget, sizeof(Widget),
	  offset(radio_group), XtRWidget, NULL},
	{XtNradioData, XtCRadioData, XtRPointer, sizeof(XtPointer),
	  offset(radio_data), XtRPointer, NULL},
	{XtNexposeCallback, XtCCallback, XtRCallback, sizeof(XtCallbackList),
	  offset(expose_callbacks), XtRCallback, NULL},
	{XtNinputCallback, XtCCallback, XtRCallback, sizeof(XtCallbackList),
	  offset(input_callbacks), XtRCallback, NULL},
	{XtNresizeCallback, XtCCallback, XtRCallback, sizeof(XtCallbackList),
	  offset(resize_callbacks), XtRCallback, NULL},
	{XtNcallback, XtCCallback, XtRCallback, sizeof(XtCallbackList),
	  offset(activate_callbacks), XtRCallback, NULL},
};
#undef offset

XRenderCanvasClassRec xrCanvasClassRec = {
	{ /* Core Class Part */
		/* superclass            */ (WidgetClass)&coreClassRec,
		/* class_name            */ "XRenderCanvas",
		/* widget_size           */ sizeof(XRenderCanvasRec),
		/* class_initialize      */ NULL,
		/* class_part_initialize */ NULL,
		/* class_inited          */ False,
		/* initialize            */ Initialize,
		/* initialize_hook       */ NULL,
		/* realize               */ Realize,
		/* actions               */ actionsList,
		/* num_actions           */ XtNumber(actionsList),
		/* resources             */ resources,
		/* num_resources         */ XtNumber(resources),
		/* xrm_class             */ NULLQUARK,
		/* compress_motion       */ True,
		/* compress_exposure     */ XtExposeCompressMultiple,
		/* compress_enterleave   */ True,
		/* visible_interest      */ False,
		/* destroy               */ Destroy,
		/* resize                */ Resize,
		/* expose                */ Redisplay,
		/* set_values            */ SetValues,
		/* set_values_hook       */ NULL,
		/* set_values_almost     */ XtInheritSetValuesAlmost,
		/* get_values_hook       */ NULL,
		/* accept_focus          */ AcceptFocus,
		/* version               */ XtVersion,
		/* callback_private      */ NULL,
		/* tm_table              */ defaultTranslations,
		/* query_geometry        */ XtInheritQueryGeometry,
		/* display_accelerator   */ XtInheritDisplayAccelerator,
		/* extension             */ NULL
	  },
	  { /* XRenderCanvas Class Part */
		  /* extension             */ NULL
		}
};

WidgetClass xrCanvasWidgetClass = (WidgetClass)&xrCanvasClassRec;

static void RequestRedraw(Widget w) {
	if (XtIsRealized(w)) {
		Redisplay(w, NULL, NULL);
	}
}

/* ============================================================================
 * Circular Doubly-Linked Radio Group Helpers (Athena XawToggle-Compatible)
 * ============================================================================ */
static Boolean IsInRadioGroup(XRenderCanvasWidget cw) {
	return (cw->canvas.radio_prev != (Widget)cw ||
		cw->canvas.radio_next != (Widget)cw ||
		cw->canvas.radio_group != NULL);
}

static void RemoveFromRadioGroup(Widget w) {
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	XRenderCanvasWidget prev = (XRenderCanvasWidget)cw->canvas.radio_prev;
	XRenderCanvasWidget next = (XRenderCanvasWidget)cw->canvas.radio_next;

	if (prev && prev != cw) prev->canvas.radio_next = (Widget)next;
	if (next && next != cw) next->canvas.radio_prev = (Widget)prev;

	cw->canvas.radio_prev = w;
	cw->canvas.radio_next = w;
	cw->canvas.radio_group = NULL;
}

static void AddToRadioGroup(Widget w, Widget group_peer) {
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	RemoveFromRadioGroup(w);

	if (!group_peer || group_peer == w) {
		cw->canvas.radio_group = group_peer;
		return;
	}
	if (!XtIsSubclass(group_peer, xrCanvasWidgetClass)) {
		XtAppWarning(XtWidgetToApplicationContext(w),
			"XRenderCanvas: XtNradioGroup must be an XRenderCanvas widget.");
		return;
	}

	XRenderCanvasWidget peer = (XRenderCanvasWidget)group_peer;
	XRenderCanvasWidget peer_next = (XRenderCanvasWidget)peer->canvas.radio_next;

	cw->canvas.radio_prev = (Widget)peer;
	cw->canvas.radio_next = (Widget)peer_next;
	peer->canvas.radio_next = w;
	peer_next->canvas.radio_prev = w;
	cw->canvas.radio_group = group_peer;
	cw->canvas.toggle_mode = True;
	peer->canvas.toggle_mode = True;
}

/* Deselect all other peers in the circular radio ring when 'selected_w' turns ON */
static void EnforceRadioExclusion(Widget selected_w, Boolean notify_peers) {
	XRenderCanvasWidget sel = (XRenderCanvasWidget)selected_w;
	if (!IsInRadioGroup(sel) || !sel->canvas.state) return;

	Widget cur = sel->canvas.radio_next;
	while (cur && cur != selected_w) {
		XRenderCanvasWidget peer = (XRenderCanvasWidget)cur;
		if (peer->canvas.state) {
			peer->canvas.state = False;
			RequestRedraw(cur);
			if (notify_peers && XtHasCallbacks(cur, XtNcallback) == XtCallbackHasSome) {
				XRenderCanvasCallbackStruct cb = {
					XRENDER_CR_ACTIVATE, NULL, NULL, peer->core.width, peer->core.height,
					False, XRenderCanvasGetStateFlags(cur), peer->canvas.radio_data
				};
				XtCallCallbackList(cur, peer->canvas.activate_callbacks, &cb);
			}
		}
		cur = peer->canvas.radio_next;
	}
}

static void AllocateBackingStore(XRenderCanvasWidget cw) {
	Display *dpy = XtDisplay((Widget)cw);
	if (!cw->canvas.double_buffer || !XtIsRealized((Widget)cw)) return;

	if (cw->canvas.back_picture) {
		XRenderFreePicture(dpy, cw->canvas.back_picture);
		cw->canvas.back_picture = None;
	}
	if (cw->canvas.back_pixmap) {
		XFreePixmap(dpy, cw->canvas.back_pixmap);
		cw->canvas.back_pixmap = None;
	}

	Dimension w = cw->core.width > 0 ? cw->core.width : 1;
	Dimension h = cw->core.height > 0 ? cw->core.height : 1;

	if (w == 0 || h == 0) return;
	cw->canvas.back_pixmap = XCreatePixmap(dpy, XtWindow((Widget)cw), w, h, cw->core.depth);
	if (cw->canvas.back_pixmap == None) return;
	XRenderPictureAttributes pa;
	pa.poly_edge = PolyEdgeSmooth;
	pa.poly_mode = PolyModeImprecise;
	cw->canvas.back_picture = XRenderCreatePicture(
		dpy, cw->canvas.back_pixmap, cw->canvas.win_format,
		CPPolyEdge | CPPolyMode, &pa
	);
	cw->canvas.draw_ctx.target = cw->canvas.back_picture;
}

static Boolean IsInteractiveCanvas(Widget w) {
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	const char *nm = XtName(w);
	if (nm && (strcmp(nm, "menubarSep") == 0 ||
		strcmp(nm, "Image") == 0 ||
		strcmp(nm, "XpmImage") == 0 ||
		strcmp(nm, "Anyimage") == 0)) {
		return False;
	}
	return (cw->canvas.label != NULL ||
		cw->canvas.toggle_mode ||
		IsInRadioGroup(cw) ||
		XtHasCallbacks(w, XtNcallback) == XtCallbackHasSome ||
		XtHasCallbacks(w, XtNinputCallback) == XtCallbackHasSome);
}

static Boolean AcceptFocus(Widget w, Time *time) {
	if (!XtIsRealized(w) || !XtIsSensitive(w) || !XtIsManaged(w) || !w->core.visible)
		return False;
	if (!IsInteractiveCanvas(w))
		return False;

	XWindowAttributes xwa;
	if (!XGetWindowAttributes(XtDisplay(w), XtWindow(w), &xwa) || xwa.map_state != IsViewable)
		return False;

	Widget shell = w;
	while (shell && !XtIsShell(shell))
		shell = XtParent(shell);
	if (shell)
		XtSetKeyboardFocus(shell, w);
	XSetInputFocus(XtDisplay(w), XtWindow(w), RevertToParent, *time);
	return True;
}

static void ActionTabNext(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	Time tm = (event && event->type == KeyPress) ? event->xkey.time : CurrentTime;
	(void)params; (void)num_params;
	XawFocusNext(w, tm);
}

static void ActionTabPrev(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	Time tm = (event && event->type == KeyPress) ? event->xkey.time : CurrentTime;
	(void)params; (void)num_params;
	XawFocusPrevious(w, tm);
}

static void Initialize(Widget req, Widget new_w, ArgList args, Cardinal *num_args) {
	(void)req; (void)args; (void)num_args;
	XRenderCanvasWidget cw = (XRenderCanvasWidget)new_w;
	Display *dpy = XtDisplay(new_w);
	int event_base, error_base;

	if (cw->core.width == 0)  cw->core.width = 160;
	if (cw->core.height == 0) cw->core.height = 36;

	if (cw->canvas.label) {
		cw->canvas.label = XtNewString(cw->canvas.label);
	}

	/* Default radio_data to widget pointer if unset (matches XawToggle behavior) */
	if (cw->canvas.radio_data == NULL) {
		cw->canvas.radio_data = (XtPointer)new_w;
	}

	cw->canvas.radio_prev = new_w;
	cw->canvas.radio_next = new_w;
	if (cw->canvas.radio_group != NULL) {
		AddToRadioGroup(new_w, cw->canvas.radio_group);
		if (cw->canvas.state) {
			EnforceRadioExclusion(new_w, False);
		}
	}

	cw->canvas.hovered = False;
	cw->canvas.pressed = False;
	cw->canvas.focused = False;
	cw->canvas.win_picture = None;
	cw->canvas.back_pixmap = None;
	cw->canvas.back_picture = None;

	cw->canvas.xrender_supported = XRenderQueryExtension(dpy, &event_base, &error_base);
	if (!cw->canvas.xrender_supported) {
		XtAppWarning(XtWidgetToApplicationContext(new_w),
			"XRenderCanvas: XRender extension unavailable on display.");
		return;
	}

	cw->canvas.alpha_format = XRenderFindStandardFormat(dpy, PictStandardA8);
	InitBuiltinFont(dpy, cw->canvas.alpha_format, &cw->canvas.builtin_font);

	memset(&cw->canvas.draw_ctx, 0, sizeof(XRenderDrawContext));
	cw->canvas.draw_ctx.dpy = dpy;
	cw->canvas.draw_ctx.font = &cw->canvas.builtin_font;
	cw->canvas.draw_ctx.op = PictOpOver;
}

static void Realize(Widget w, XtValueMask *value_mask, XSetWindowAttributes *attrs) {
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	Display *dpy = XtDisplay(w);

	/* Disable X11 background auto-clearing when double-buffered to eliminate flicker */
	if (cw->canvas.double_buffer) {
		*value_mask &= ~CWBackPixel;
		attrs->background_pixmap = None;
		*value_mask |= CWBackPixmap;
	}

	(*coreClassRec.core_class.realize)(w, value_mask, attrs);

	if (!cw->canvas.xrender_supported) return;

	/* CorePart does not store Visual directly; query it from the realized Window */
	XWindowAttributes xwa;
	XGetWindowAttributes(dpy, XtWindow(w), &xwa);
	cw->canvas.win_format = XRenderFindVisualFormat(dpy, xwa.visual);

	XRenderPictureAttributes pa;
	pa.poly_edge = PolyEdgeSmooth;
	pa.poly_mode = PolyModeImprecise;
	cw->canvas.win_picture = XRenderCreatePicture(
		dpy, XtWindow(w), cw->canvas.win_format, CPPolyEdge | CPPolyMode, &pa
	);

	XRenderColor init_col = {0, 0, 0, 0xFFFF};
	cw->canvas.draw_ctx.color = init_col;
	cw->canvas.draw_ctx.brush = CreateSolidBrush(dpy, XtWindow(w), &init_col);
	cw->canvas.draw_ctx.target = cw->canvas.win_picture;

	if (cw->canvas.double_buffer) {
		AllocateBackingStore(cw);
	}
}

static void Resize(Widget w) {
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (!cw->canvas.xrender_supported) return;

	if (cw->canvas.double_buffer) {
		AllocateBackingStore(cw);
	}
	if (XtHasCallbacks(w, XtNresizeCallback) == XtCallbackHasSome) {
		XRenderCanvasCallbackStruct cb = {
			XRENDER_CR_RESIZE, NULL, NULL, cw->core.width, cw->core.height,
			cw->canvas.state, XRenderCanvasGetStateFlags(w), cw->canvas.radio_data
		};
		XtCallCallbackList(w, cw->canvas.resize_callbacks, &cb);
	}
}

/* Default Athena-modernized Button / Toggle / Radio Chrome Renderer driven by theme Pixel resources */
static void PaintDefaultButtonChrome(XRenderCanvasWidget cw) {
	XRenderDrawContext *ctx = &cw->canvas.draw_ctx;
	Colormap            cmap = cw->core.colormap;
	double pad = (double)cw->canvas.highlight_thickness + 1.0;
	double w = (double)cw->core.width - 2.0 * pad;
	double h = (double)cw->core.height - 2.0 * pad;
	double r = (double)cw->canvas.corner_radius;
	if (w <= 2.0 || h <= 2.0) return;

	Boolean is_radio = IsInRadioGroup(cw);
	Boolean active = (cw->canvas.pressed || ((cw->canvas.toggle_mode || is_radio) && cw->canvas.state));

	/* 1. Surface fill driven by theme resources */
	if (!XtIsSensitive((Widget)cw)) {
		XrSetColorPixel(ctx, cmap, cw->canvas.surface_color, (uint8_t)(cw->canvas.alpha / 2));
	} else if (cw->canvas.pressed) {
		XrSetColorPixel(ctx, cmap, cw->canvas.pressed_color, cw->canvas.alpha);
	} else if ((cw->canvas.toggle_mode || is_radio) && cw->canvas.state) {
		XrSetColorPixel(ctx, cmap, cw->canvas.accent_color, cw->canvas.alpha);
	} else if (cw->canvas.hovered) {
		XrSetColorPixel(ctx, cmap, cw->canvas.hover_color, cw->canvas.alpha);
	} else {
		XrSetColorPixel(ctx, cmap, cw->canvas.surface_color, cw->canvas.alpha);
	}
	XrFillRoundedRect(ctx, pad, pad, w, h, r);

	/* 2. Crisp 1.5px border */
	if (active) {
		XrSetColorPixel(ctx, cmap, cw->canvas.pressed_color, 255);
	} else if (cw->canvas.hovered) {
		XrSetColorPixel(ctx, cmap, cw->canvas.accent_color, 255);
	} else {
		XrSetColorPixel(ctx, cmap, cw->canvas.border_color, 255);
	}

	if (active || cw->canvas.hovered || cw->canvas.border_color != cw->canvas.surface_color) {
	/* draw XrDrawRoundedRect(...) */
		XrDrawRoundedRect(ctx, pad, pad, w, h, r, 1.5);
	}


	/* 3. Keyboard focus outline ring */
	if (cw->canvas.focused && cw->canvas.highlight_thickness > 0) {
		XrSetColorPixel(ctx, cmap, cw->canvas.focus_color, 230);
		XrDrawRoundedRect(ctx, 0.5, 0.5,
			(double)cw->core.width - 1.0,
			(double)cw->core.height - 1.0,
			r + 2.0, (double)cw->canvas.highlight_thickness);
	}

	/* 4. Circular radio indicator or square toggle LED + centered label */
	int text_offset_x = 0;
	if (is_radio) {
		double outer_d = 12.0;
		double outer_x = pad + 10.0;
		double outer_y = ((double)cw->core.height - outer_d) * 0.5;
		if (cw->canvas.state) {
			XrSetColorPixel(ctx, cmap, cw->canvas.active_text_color, 255);
			XrFillRoundedRect(ctx, outer_x, outer_y, outer_d, outer_d, outer_d * 0.5);
			XrSetColorPixel(ctx, cmap, cw->canvas.pressed_color, 255);
			XrFillRoundedRect(ctx, outer_x + 3.0, outer_y + 3.0, outer_d - 6.0, outer_d - 6.0, (outer_d - 6.0) * 0.5);
		} else {
			XrSetColorPixel(ctx, cmap, cw->canvas.hover_color, 255);
			XrFillRoundedRect(ctx, outer_x, outer_y, outer_d, outer_d, outer_d * 0.5);
			XrSetColorPixel(ctx, cmap, cw->canvas.border_color, 255);
			XrDrawRoundedRect(ctx, outer_x, outer_y, outer_d, outer_d, outer_d * 0.5, 1.2);
		}
		text_offset_x = 18;
	} else if (cw->canvas.toggle_mode) {
		double ind_sz = 10.0;
		double ind_x = pad + 10.0;
		double ind_y = ((double)cw->core.height - ind_sz) * 0.5;
		if (cw->canvas.state) {
			XrSetColorPixel(ctx, cmap, cw->canvas.active_text_color, 255);
		} else {
			XrSetColorPixel(ctx, cmap, cw->canvas.border_color, 255);
		}
		XrFillRoundedRect(ctx, ind_x, ind_y, ind_sz, ind_sz, 3.0);
		text_offset_x = 16;
	}

	if (cw->canvas.label && ctx->font) {
		int len = (int)strlen(cw->canvas.label);
		int tw = XrTextWidth(ctx, cw->canvas.label, len);
		int tx = text_offset_x + ((int)cw->core.width - text_offset_x - tw) / 2;
		int ty = ((int)cw->core.height + ctx->font->ascent - ctx->font->descent) / 2;
		if (cw->canvas.pressed) {
			tx += 1;
			ty += 1;
		}
		if (!XtIsSensitive((Widget)cw)) {
			XrSetColorPixel(ctx, cmap, cw->canvas.foreground, 128);
		} else if (active) {
			XrSetColorPixel(ctx, cmap, cw->canvas.active_text_color, 255);
		} else {
			XrSetColorPixel(ctx, cmap, cw->canvas.foreground, 255);
		}
		XrDrawText(ctx, tx, ty, cw->canvas.label, len);
	}
}

static void Redisplay(Widget w, XEvent *event, Region region) {
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (!cw->canvas.xrender_supported || !XtIsRealized(w)) return;

	/* Clear canvas with parent's background pixel so rounded corners & margins never show garbage */
	Pixel clear_px = cw->core.background_pixel;
	if ((cw->canvas.label != NULL || cw->canvas.toggle_mode || IsInRadioGroup(cw)) && XtParent(w)) {
		XtVaGetValues(XtParent(w), XtNbackground, &clear_px, NULL);
	}
	XrSetColorPixel(&cw->canvas.draw_ctx, cw->core.colormap, clear_px, cw->canvas.alpha);
	XrClear(&cw->canvas.draw_ctx, 0, 0, cw->core.width, cw->core.height);

	/* Render built-in button/toggle/radio chrome only when no custom expose callback overrides it */
	if (XtHasCallbacks(w, XtNexposeCallback) != XtCallbackHasSome
		&& (cw->canvas.label != NULL || cw->canvas.toggle_mode || IsInRadioGroup(cw))) {
		PaintDefaultButtonChrome(cw);
	}

	/* Allow application expose callbacks to render custom content or override chrome */
	if (XtHasCallbacks(w, XtNexposeCallback) == XtCallbackHasSome) {
		XRenderCanvasCallbackStruct cb = {
			XRENDER_CR_EXPOSE, event, region, cw->core.width, cw->core.height,
			cw->canvas.state, XRenderCanvasGetStateFlags(w), cw->canvas.radio_data
		};
		XtCallCallbackList(w, cw->canvas.expose_callbacks, &cb);
	}

	/* Atomic swap from backing Picture to Window Picture */
	if (cw->canvas.double_buffer && cw->canvas.back_picture) {
		XRenderComposite(
			XtDisplay(w), PictOpSrc,
			cw->canvas.back_picture, None, cw->canvas.win_picture,
			0, 0, 0, 0, 0, 0, cw->core.width, cw->core.height
		);
	}
}

static Boolean SetValues(Widget current, Widget request, Widget new_w, ArgList args, Cardinal *num_args) {
	(void)request; (void)args; (void)num_args;
	XRenderCanvasWidget cur = (XRenderCanvasWidget)current;
	XRenderCanvasWidget nw = (XRenderCanvasWidget)new_w;
	Boolean redraw = False;

	if (cur->canvas.label != nw->canvas.label) {
		XtFree(cur->canvas.label);
		nw->canvas.label = nw->canvas.label ? XtNewString(nw->canvas.label) : NULL;
		redraw = True;
	}
	if (cur->canvas.radio_group != nw->canvas.radio_group) {
		AddToRadioGroup(new_w, nw->canvas.radio_group);
		if (nw->canvas.state) {
			EnforceRadioExclusion(new_w, False);
		}
		redraw = True;
	}
	if (cur->canvas.state != nw->canvas.state) {
		if (nw->canvas.state && IsInRadioGroup(nw)) {
			EnforceRadioExclusion(new_w, False);
		}
		redraw = True;
	}
	if (cur->canvas.foreground != nw->canvas.foreground ||
		cur->canvas.surface_color != nw->canvas.surface_color ||
		cur->canvas.hover_color != nw->canvas.hover_color ||
		cur->canvas.pressed_color != nw->canvas.pressed_color ||
		cur->canvas.accent_color != nw->canvas.accent_color ||
		cur->canvas.border_color != nw->canvas.border_color ||
		cur->canvas.focus_color != nw->canvas.focus_color ||
		cur->canvas.active_text_color != nw->canvas.active_text_color ||
		cur->canvas.toggle_mode != nw->canvas.toggle_mode ||
		cur->canvas.highlight_thickness != nw->canvas.highlight_thickness ||
		cur->canvas.corner_radius != nw->canvas.corner_radius ||
		cur->canvas.alpha != nw->canvas.alpha ||
		cur->core.background_pixel != nw->core.background_pixel ||
		XtIsSensitive(current) != XtIsSensitive(new_w)) {
		redraw = True;
	}
	if (cur->canvas.double_buffer != nw->canvas.double_buffer && XtIsRealized(new_w)) {
		if (nw->canvas.double_buffer) {
			AllocateBackingStore(nw);
		} else {
			nw->canvas.draw_ctx.target = nw->canvas.win_picture;
		}
		redraw = True;
	}
	return redraw;
}

static int IgnoreRenderError(Display *dpy, XErrorEvent *err) {
	(void)dpy; (void)err;
	return 0;
}

static void Destroy(Widget w) {
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	Display *dpy = XtDisplay(w);

	RemoveFromRadioGroup(w);
	if (cw->canvas.label) {
		XtFree(cw->canvas.label);
		cw->canvas.label = NULL;
	}

	XSync(dpy, False);
	int (*old_handler)(Display *, XErrorEvent *) = XSetErrorHandler(IgnoreRenderError);

	if (cw->canvas.draw_ctx.brush) {
		XRenderFreePicture(dpy, cw->canvas.draw_ctx.brush);
		cw->canvas.draw_ctx.brush = None;
	}
	if (cw->canvas.back_picture) {
		XRenderFreePicture(dpy, cw->canvas.back_picture);
		cw->canvas.back_picture = None;
	}
	if (cw->canvas.back_pixmap) {
		XFreePixmap(dpy, cw->canvas.back_pixmap);
		cw->canvas.back_pixmap = None;
	}
	if (cw->canvas.win_picture) {
		XRenderFreePicture(dpy, cw->canvas.win_picture);
		cw->canvas.win_picture = None;
	}
	if (cw->canvas.builtin_font.glyphset) {
		XRenderFreeGlyphSet(dpy, cw->canvas.builtin_font.glyphset);
		cw->canvas.builtin_font.glyphset = 0;
	}

	XSync(dpy, False);
	XSetErrorHandler(old_handler);
}

/* ============================================================================
 * Interactive State Action Handlers (Hover, Press, Focus, Toggle, Radio, Activate)
 * ============================================================================ */
static void FireActivateCallback(XRenderCanvasWidget cw, XEvent *event) {
	Widget w = (Widget)cw;
	if (XtHasCallbacks(w, XtNcallback) == XtCallbackHasSome) {
		XRenderCanvasCallbackStruct cb = {
			XRENDER_CR_ACTIVATE, event, NULL, cw->core.width, cw->core.height,
			cw->canvas.state, XRenderCanvasGetStateFlags(w), cw->canvas.radio_data
		};
		XtCallCallbackList(w, cw->canvas.activate_callbacks, &cb);
	}
}

static void ActivateSelection(XRenderCanvasWidget cw, XEvent *event) {
	Widget w = (Widget)cw;
	if (IsInRadioGroup(cw)) {
		if (!cw->canvas.state) {
			cw->canvas.state = True;
			EnforceRadioExclusion(w, True);
			RequestRedraw(w);
			FireActivateCallback(cw, event);
		} else {
			RequestRedraw(w);
		}
	} else if (cw->canvas.toggle_mode) {
		cw->canvas.state = !cw->canvas.state;
		RequestRedraw(w);
		FireActivateCallback(cw, event);
	} else {
		RequestRedraw(w);
		FireActivateCallback(cw, event);
	}
}

static void ActionEnter(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	(void)event; (void)params; (void)num_params;
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (!XtIsSensitive(w)) return;
	if (!cw->canvas.hovered) {
		cw->canvas.hovered = True;
		RequestRedraw(w);
	}
}

static void ActionLeave(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	(void)event; (void)params; (void)num_params;
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (cw->canvas.hovered || cw->canvas.pressed) {
		cw->canvas.hovered = False;
		cw->canvas.pressed = False;
		RequestRedraw(w);
	}
}

static void ActionPress(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	(void)params; (void)num_params;
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (!XtIsSensitive(w)) return;

	cw->canvas.pressed = True;
	RequestRedraw(w);
}

static void ActionRelease(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	(void)params; (void)num_params;
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (!XtIsSensitive(w)) return;

	Boolean inside = True;
	if (event && event->type == ButtonRelease) {
		int bx = event->xbutton.x;
		int by = event->xbutton.y;
		inside = (bx >= -4 && by >= -4 && bx <= (int)cw->core.width + 4 && by <= (int)cw->core.height + 4);
	}

	cw->canvas.pressed = False;
	if (inside) {
		if (event && event->type == ButtonRelease && XtIsRealized(w)) {
			Widget shell = w;
			while (shell && !XtIsShell(shell))
				shell = XtParent(shell);
			if (shell)
				XtSetKeyboardFocus(shell, w);
			XSetInputFocus(XtDisplay(w), XtWindow(w), RevertToParent, event->xbutton.time);
		}
		ActivateSelection(cw, event);
	} else {
		RequestRedraw(w);
	}
}

static void ActionFocusIn(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	(void)event; (void)params; (void)num_params;
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (!cw->canvas.focused) {
		cw->canvas.focused = True;
		RequestRedraw(w);
	}
}

static void ActionFocusOut(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	(void)event; (void)params; (void)num_params;
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (cw->canvas.focused) {
		cw->canvas.focused = False;
		RequestRedraw(w);
	}
}

static void ActionKeyActivate(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	(void)params; (void)num_params;
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (!XtIsSensitive(w)) return;
	ActivateSelection(cw, event);
}

static void ActionInput(Widget w, XEvent *event, String *params, Cardinal *num_params) {
	(void)params; (void)num_params;
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (XtHasCallbacks(w, XtNinputCallback) == XtCallbackHasSome) {
		XRenderCanvasCallbackStruct cb = {
			XRENDER_CR_INPUT, event, NULL, cw->core.width, cw->core.height,
			cw->canvas.state, XRenderCanvasGetStateFlags(w), cw->canvas.radio_data
		};
		XtCallCallbackList(w, cw->canvas.input_callbacks, &cb);
	}
}

/* ============================================================================
 * PART 4: Drop-In XRender Drawing, State, Radio-Group & Text API Implementation
 * ============================================================================ */

XRenderDrawContext *XRenderCanvasGetContext(Widget w) {
	return &((XRenderCanvasWidget)w)->canvas.draw_ctx;
}

unsigned int XRenderCanvasGetStateFlags(Widget w) {
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	unsigned int flags = XRENDER_STATE_NORMAL;
	if (cw->canvas.hovered) flags |= XRENDER_STATE_HOVER;
	if (cw->canvas.pressed) flags |= XRENDER_STATE_PRESSED;
	if (cw->canvas.focused) flags |= XRENDER_STATE_FOCUSED;
	if (cw->canvas.state)   flags |= XRENDER_STATE_CHECKED;
	return flags;
}

Boolean XRenderCanvasGetToggleState(Widget w) {
	return ((XRenderCanvasWidget)w)->canvas.state;
}

void XRenderCanvasSetToggleState(Widget w, Boolean state, Boolean notify) {
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	if (cw->canvas.state != state) {
		cw->canvas.state = state;
		if (state && IsInRadioGroup(cw)) {
			EnforceRadioExclusion(w, notify);
		}
		RequestRedraw(w);
		if (notify) {
			FireActivateCallback(cw, NULL);
		}
	}
}

void XRenderCanvasChangeRadioGroup(Widget w, Widget radio_group) {
	XRenderCanvasWidget cw = (XRenderCanvasWidget)w;
	AddToRadioGroup(w, radio_group);
	if (cw->canvas.state) {
		EnforceRadioExclusion(w, False);
	}
	RequestRedraw(w);
}

XtPointer XRenderCanvasGetCurrentRadio(Widget w) {
	XRenderCanvasWidget start = (XRenderCanvasWidget)w;
	if (!start) return NULL;
	if (start->canvas.state) return start->canvas.radio_data;

	Widget cur = start->canvas.radio_next;
	while (cur && cur != w) {
		XRenderCanvasWidget peer = (XRenderCanvasWidget)cur;
		if (peer->canvas.state) return peer->canvas.radio_data;
		cur = peer->canvas.radio_next;
	}
	return NULL;
}

void XRenderCanvasSetCurrentRadio(Widget w, XtPointer radio_data) {
	if (!w) return;
	Widget cur = w;
	do {
		XRenderCanvasWidget peer = (XRenderCanvasWidget)cur;
		if (peer->canvas.radio_data == radio_data) {
			XRenderCanvasSetToggleState(cur, True, False);
			return;
		}
		cur = peer->canvas.radio_next;
	} while (cur && cur != w);
}

void XRenderCanvasUnsetCurrentRadio(Widget w) {
	if (!w) return;
	Widget cur = w;
	do {
		XRenderCanvasWidget peer = (XRenderCanvasWidget)cur;
		if (peer->canvas.state) {
			peer->canvas.state = False;
			RequestRedraw(cur);
		}
		cur = peer->canvas.radio_next;
	} while (cur && cur != w);
}

void XrSetColorRGBA(XRenderDrawContext *ctx, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
	/* XRender requires premultiplied 16-bit color channels */
	uint32_t alpha16 = (uint32_t)a * 257U;
	ctx->color.alpha = (uint16_t)alpha16;
	ctx->color.red = (uint16_t)(((uint32_t)r * 257U * alpha16) / 65535U);
	ctx->color.green = (uint16_t)(((uint32_t)g * 257U * alpha16) / 65535U);
	ctx->color.blue = (uint16_t)(((uint32_t)b * 257U * alpha16) / 65535U);
	if (ctx->brush) {
		XRenderFillRectangle(ctx->dpy, PictOpSrc, ctx->brush, &ctx->color, 0, 0, 1, 1);
	}
}

void XrSetColorPixel(XRenderDrawContext *ctx, Colormap cmap, Pixel pixel, uint8_t alpha) {
	XColor xc;
	xc.pixel = pixel & 0x00FFFFFFUL;
	XQueryColor(ctx->dpy, cmap, &xc);
	uint32_t alpha16 = (uint32_t)alpha * 257U;
	ctx->color.alpha = (uint16_t)alpha16;
	ctx->color.red = (uint16_t)(((uint32_t)xc.red * alpha16) / 65535U);
	ctx->color.green = (uint16_t)(((uint32_t)xc.green * alpha16) / 65535U);
	ctx->color.blue = (uint16_t)(((uint32_t)xc.blue * alpha16) / 65535U);
	if (ctx->brush) {
		XRenderFillRectangle(ctx->dpy, PictOpSrc, ctx->brush, &ctx->color, 0, 0, 1, 1);
	}
}

void XrClear(XRenderDrawContext *ctx, int x, int y, unsigned int w, unsigned int h) {
	XRenderFillRectangle(ctx->dpy, PictOpSrc, ctx->target, &ctx->color, x, y, w, h);
}

void XrFillRect(XRenderDrawContext *ctx, int x, int y, unsigned int w, unsigned int h) {
	XRenderFillRectangle(ctx->dpy, ctx->op, ctx->target, &ctx->color, x, y, w, h);
}

void XrDrawRect(XRenderDrawContext *ctx, int x, int y, unsigned int w, unsigned int h, unsigned int lw) {
	if (w == 0 || h == 0 || lw == 0) return;
	XrFillRect(ctx, x, y, w, lw);                         /* Top */
	XrFillRect(ctx, x, y + (int)h - (int)lw, w, lw);      /* Bottom */
	XrFillRect(ctx, x, y + (int)lw, lw, h - 2 * lw);      /* Left */
	XrFillRect(ctx, x + (int)w - (int)lw, y + (int)lw, lw, h - 2 * lw); /* Right */
}

/* Anti-aliased rounded rectangle via XRenderCompositeDoublePoly */
static int BuildRoundedRectPoints(double x, double y, double w, double h, double radius, XPointDouble *out, int max_pts) {
	if (radius <= 0.5) {
		if (max_pts < 4) return 0;
		out[0] = (XPointDouble) {x,     y};
		out[1] = (XPointDouble) {x + w, y};
		out[2] = (XPointDouble) {x + w, y + h};
		out[3] = (XPointDouble) {x,     y + h};
		return 4;
	}
	double r = radius;
	if (r > w * 0.5) r = w * 0.5;
	if (r > h * 0.5) r = h * 0.5;

	const int segs = 6;
	int n = 0;
	double cx[4] = {x + w - r, x + w - r, x + r,     x + r};
	double cy[4] = {y + r,     y + h - r, y + h - r, y + r};
	double a0[4] = {-M_PI * 0.5, 0.0, M_PI * 0.5, M_PI};
	int s, corner;


	for (corner = 0; corner < 4; corner++) {
		for (s = 0; s <= segs && n < max_pts; s++) {
			double theta = a0[corner] + (M_PI * 0.5) * ((double)s / (double)segs);
			out[n].x = cx[corner] + cos(theta) * r;
			out[n].y = cy[corner] + sin(theta) * r;
			n++;
		}
	}
	return n;
}

void XrFillRoundedRect(XRenderDrawContext *ctx, double x, double y, double w, double h, double radius) {
	XPointDouble pts[32];
	int n = BuildRoundedRectPoints(x, y, w, h, radius, pts, 32);
	if (n >= 3) {
		XrFillPolygon(ctx, pts, n);
	}
}

void XrDrawRoundedRect(XRenderDrawContext *ctx, double x, double y, double w, double h, double radius, double lw) {
	XPointDouble pts[32];
	int i, n = BuildRoundedRectPoints(x, y, w, h, radius, pts, 32);
	for (i = 0; i < n; i++) {
		int next = (i + 1) % n;
		XrDrawLine(ctx, pts[i].x, pts[i].y, pts[next].x, pts[next].y, lw);
	}
}

/* Anti-aliased line rendered as an oriented quad via XRenderCompositeDoublePoly */
void XrDrawLine(XRenderDrawContext *ctx, double x1, double y1, double x2, double y2, double thickness) {
	double dx = x2 - x1;
	double dy = y2 - y1;
	double len = hypot(dx, dy);
	if (len < 1e-4) return;

	double nx = (-dy / len) * (thickness * 0.5);
	double ny = (dx / len) * (thickness * 0.5);

	XPointDouble quad[4] = {
		{x1 + nx, y1 + ny},
		{x2 + nx, y2 + ny},
		{x2 - nx, y2 - ny},
		{x1 - nx, y1 - ny}
	};
	XRenderPictFormat *a8 = XRenderFindStandardFormat(ctx->dpy, PictStandardA8);
	XRenderCompositeDoublePoly(ctx->dpy, ctx->op, ctx->brush, ctx->target,
		a8, 0, 0, 0, 0, quad, 4, EvenOddRule);
}

void XrFillPolygon(XRenderDrawContext *ctx, XPointDouble *pts, int npts) {
	if (npts < 3) return;
	XRenderPictFormat *a8 = XRenderFindStandardFormat(ctx->dpy, PictStandardA8);
	XRenderCompositeDoublePoly(ctx->dpy, ctx->op, ctx->brush, ctx->target,
		a8, 0, 0, 0, 0, pts, npts, WindingRule);
}

void XrDrawText(XRenderDrawContext *ctx, int x, int y, const char *str, int len) {
	if (!ctx || !ctx->font || !str || len <= 0) return;
	XRenderPictFormat *a8 = XRenderFindStandardFormat(ctx->dpy, PictStandardA8);
	XRenderCompositeString8(
		ctx->dpy, ctx->op, ctx->brush, ctx->target,
		a8, ctx->font->glyphset, 0, 0, x, y, str, len
	);
}

int XrTextWidth(XRenderDrawContext *ctx, const char *str, int len) {
	if (!ctx || !ctx->font || !str || len <= 0) return 0;
	int i, total = 0;
	for (i = 0; i < len; i++) {
		total += ctx->font->advances[(unsigned char)str[i]];
	}
	return total;
}

void XRenderCanvasRedraw(Widget w) {
	if (w && XtIsSubclass(w, xrCanvasWidgetClass)) {
		RequestRedraw(w);
	}
}
