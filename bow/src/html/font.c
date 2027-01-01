/*
 * font.c
 *
 * libhtml - HTML->X renderer
 */

#include <sys/stat.h>
#include <stdio.h>
#include "html.h"

/*
 *
 * You really don't want to look in here.
 *
 */

#define FONT_SCALE_COUNT 6

#define XLFD_FOUNDRY 0
#define XLFD_FAMILY 1
#define XLFD_WEIGHT_NAME 2
#define XLFD_SLANT 3
#define XLFD_SETWIDTH_NAME 4
#define XLFD_STYLE_NAME 5
#define XLFD_PIXEL_SIZE 6
#define XLFD_POINT_SIZE 7
#define XLFD_RES_X 8
#define XLFD_RES_Y 9
#define XLFD_SPACING 9
#define XLFD_AVERAGE_WIDTH 10
#define XLFD_REGISTRY 11
#define XLFD_ENCODING 12
#define XLFD_COUNT 13

/* Silly font information */
struct HTMLFontP {
	bool        fixed;            /* fixed width? */
	int         weight;           /* bold, medium, ... */
	int         slant;            /* italic, regular, ... */
	int         scale;            /* scale of font */
	int         size;             /* size of font */
	XFontStruct *xfi;             /* real font info */
};

struct HTMLFontListP {
	HTMLFont       fontInfo;
	int            count;
	int            scale[FONT_SCALE_COUNT];
	char **names;
};

static void ParseXLFD(MemPool, char *, HTMLFont);
static HTMLFontList GetFontList(HTMLClass, char *);
static void FreeFontList(HTMLClass, HTMLFontList);
static XFontStruct *GetFont(HTMLClass, HTMLFontList, int);

extern XRenderFont *XrLoadBDFFont(Display *dpy, const char *bdf_path);
extern void XrFreeFont(XRenderFont *font);
extern void InitBuiltinFont(Display *dpy, XRenderPictFormat *a8_fmt, XRenderFont *out_font);

static XRenderFont *LoadBundledBDF(Display *dpy, const char *filename) {
	const char *env_dir = getenv("ATHENA_DATA");
	const char *dirs[] = {
		ATHENA_DATA,
		"/usr/local/share/athena",
		"../share",
		"./share",
		env_dir,
		NULL
	};
	char path[1024];
	int i;

	if (!dpy || !filename)
		return NULL;

	for (i = 0; dirs[i] != NULL; i++) {
		if (!dirs[i] || !*dirs[i])
			continue;
		snprintf(path, sizeof(path), "%s/fonts/%s", dirs[i], filename);
		XRenderFont *xf = XrLoadBDFFont(dpy, path);
		if (xf != NULL)
			return xf;
	}
	return NULL;
}

static XRenderFont *CreateBuiltinXRFont(Display *dpy) {
	XRenderPictFormat *a8 = XRenderFindStandardFormat(dpy, PictStandardA8);
	if (!a8)
		return NULL;
	XRenderFont *xf = (XRenderFont *)calloc(1, sizeof(XRenderFont));
	if (!xf)
		return NULL;
	InitBuiltinFont(dpy, a8, xf);
	return xf;
}

static const char *PickPropBDFName(int scale, int style) {
	/* style: 0 = regular, 1 = bold, 2 = italic, 3 = bold+italic */
	if (scale >= 4) {
		if (style == 3) return "timBI24.bdf";
		if (style == 1) return "timB24.bdf";
		if (style == 2) return "timI24.bdf";
		return "timR24.bdf";
	}
	if (scale == 3) {
		if (style == 3) return "helvBO14.bdf";
		if (style == 1) return "helvB14.bdf";
		if (style == 2) return "helvO14.bdf";
		return "tahoma-16.bdf";
	}
	if (scale == 2) {
		if (style == 3) return "helvBO12.bdf";
		if (style == 1) return "helvB12.bdf";
		if (style == 2) return "helvO12.bdf";
		return "helvR12.bdf";
	}
	if (scale == 1) {
		if (style == 3) return "helvBO10.bdf";
		if (style == 1) return "helvB10.bdf";
		if (style == 2) return "helvO10.bdf";
		return "helvR10.bdf";
	}
	/* scale == 0 (small/subscript) */
	if (style == 1 || style == 3) return "timB08.bdf";
	if (style == 2) return "timI08.bdf";
	return "tahoma-9.bdf";
}

static const char *PickFixedBDFName(int scale, int style) {
	if (scale >= 3) {
		if (style & 1) return "courB14.bdf";
		if (style & 2) return "courO14.bdf";
		return "courR14.bdf";
	}
	if (scale == 2) {
		if (style & 1) return "courB12.bdf";
		if (style & 2) return "courO12.bdf";
		return "courR12.bdf";
	}
	if (style & 1) return "courB10.bdf";
	if (style & 2) return "courO10.bdf";
	return "courR10.bdf";
}

XRenderFont *HTMLGetXRFont(HTMLInfo li, HTMLEnv env) {
	HTMLClass lc = li->lc;
	HTMLFont lfi = env->fi;
	int ev_base = 0, err_base = 0;

	if (!lc || !lc->dpy || !XRenderQueryExtension(lc->dpy, &ev_base, &err_base))
		return NULL;

	if (lfi == NULL) {
		lfi = HTMLDupFont(li, li->cfi);
		env->fi = lfi;
	}

	int scale = lfi->scale;
	if (scale < 0) scale = 0;
	if (scale >= FONT_SCALE_COUNT) scale = FONT_SCALE_COUNT - 1;

	int style = ((lfi->weight > 0) ? 1 : 0) | ((lfi->slant > 0) ? 2 : 0);
	XRenderFont **slot = lfi->fixed ? &lc->xr_fixed[scale][style] : &lc->xr_prop[scale][style];

	if (*slot != NULL)
		return *slot;

	const char *bdf = lfi->fixed ? PickFixedBDFName(scale, style) : PickPropBDFName(scale, style);
	XRenderFont *xf = LoadBundledBDF(lc->dpy, bdf);
	if (xf == NULL)
		xf = LoadBundledBDF(lc->dpy, (scale >= 3) ? "tahoma-16.bdf" : "tahoma-9.bdf");
	if (xf == NULL) {
		if (lc->xr_default == NULL)
			lc->xr_default = CreateBuiltinXRFont(lc->dpy);
		xf = lc->xr_default;
	}

	*slot = xf;
	return xf;
}

int HTMLXRTextWidth(XRenderFont *xf, const char *s, size_t len) {
	size_t i;
	int total = 0;
	if (!xf || !s)
		return 0;
	for (i = 0; i < len; i++) {
		unsigned char ch = (unsigned char)s[i];
		int adv = xf->advances[ch];
		total += (adv > 0) ? adv : 8;
	}
	return total;
}

static void ParseXLFD(MemPool mp, char *xlfd, HTMLFont lfi) {
	char *fields[XLFD_COUNT];
	int i;
	char *t;

	t = MPStrDup(mp, xlfd);
	t++;
	fields[0] = t;
	for (i = 1; i < XLFD_COUNT; t++) {
		if (*t == '-') {
			*t = '\0';
			fields[i++] = t + 1;
		}
	}

	if (strcmp(fields[XLFD_WEIGHT_NAME], "bold") == 0 ||
		strcmp(fields[XLFD_WEIGHT_NAME], "demi") == 0 ||
		strcmp(fields[XLFD_WEIGHT_NAME], "demibold") == 0) {
		lfi->weight = 1;
	} else lfi->weight = 0;

	lfi->size = atoi(fields[XLFD_PIXEL_SIZE]);

	if (strcmp(fields[XLFD_SLANT], "i") == 0 ||
		strcmp(fields[XLFD_SLANT], "o") == 0) {
		lfi->slant = 1;
	} else lfi->slant = 0;
}

static XFontStruct *GetFont(HTMLClass lc, HTMLFontList fl, int i) {
	if (fl->fontInfo[i].xfi == NULL) {
		fl->fontInfo[i].xfi = XLoadQueryFont(lc->dpy, fl->names[i]);
		if (fl->fontInfo[i].xfi == NULL) return(lc->defaultFont);
	}
	return(fl->fontInfo[i].xfi);
}

XFontStruct *HTMLGetFont(HTMLInfo li, HTMLEnv env) {
	int i;
	HTMLClass lc = li->lc;
	HTMLFont lfi;
	HTMLFontList fl;

	lfi = env->fi;
	if (lfi == NULL) {
		lfi = HTMLDupFont(li, li->cfi);
		env->fi = lfi;
	}

	/*
	 * Check spacing
	 */
	if (lfi->fixed) fl = lc->fixed;
	else fl = lc->prop;

	/*
	 * Check slant, size, and weight
	 */
	for (i = 0; i < fl->count; i++) {
		if (((lfi->weight > 0) == (fl->fontInfo[i].weight > 0)) &&
			((lfi->slant > 0) == (fl->fontInfo[i].slant > 0)) &&
			fl->scale[lfi->scale] == fl->fontInfo[i].size) {
			return(GetFont(lc, fl, i));
		}
	}

	/*
	 * Check slant and size
	 */
	for (i = 0; i < fl->count; i++) {
		if (((lfi->slant > 0) == (fl->fontInfo[i].slant > 0)) &&
			fl->scale[lfi->scale] == fl->fontInfo[i].size) {
			return(GetFont(lc, fl, i));
		}
	}

	/*
	 * Check weight and size
	 */
	for (i = 0; i < fl->count; i++) {
		if (((lfi->weight > 0) == (fl->fontInfo[i].weight > 0)) &&
			fl->scale[lfi->scale] == fl->fontInfo[i].size) {
			return(GetFont(lc, fl, i));
		}
	}

	/*
	 * Check size
	 */
	for (i = 0; i < fl->count; i++) {
		if (fl->scale[lfi->scale] == fl->fontInfo[i].size) {
			return(GetFont(lc, fl, i));
		}
	}

	return(lc->defaultFont);
}


static HTMLFontList GetFontList(HTMLClass lc, char *pattern) {
	int count;
	int scale_count;
	int i, j, k;
	MemPool mp;
	HTMLFontList fl;

	fl = (HTMLFontList)MPCGet(lc->mp, sizeof(struct HTMLFontListP));

	fl->names = XListFonts(lc->dpy, pattern, 999, &count);
	if (fl->names == NULL || count == 0) {
		fl->names = XListFonts(lc->dpy, "-*-*-*-*-*-*-*-*-*-*-*-*-iso8859-1", 999, &count);
	}

	if (fl->names == NULL || count == 0) {
		fl->names = XListFonts(lc->dpy, "*", 64, &count);
	}

	if (fl->names == NULL || count == 0) {
		fl->count = 0;
		for (i = 0; i < FONT_SCALE_COUNT; i++)
			fl->scale[i] = lc->defaultFont->ascent + lc->defaultFont->descent;
		return fl;
	}

	fl->fontInfo = (HTMLFont)MPCGet(lc->mp, sizeof(struct HTMLFontP) * count);

	/*
	 * Extract simple information from the XLFD strings.
	 */
	mp = MPCreate();
	for (i = 0; i < count; i++) {
		ParseXLFD(mp, fl->names[i], &(fl->fontInfo[i]));
	}
	MPDestroy(mp);

	/*
	 * Find sizes for each of the font scales.  There must be a better way.
	 * This should probably not take
	 */
	scale_count = 0;
	for (i = 0; i < count && scale_count < FONT_SCALE_COUNT; i++) {
		if (fl->fontInfo[i].size > 0) {
			for (j = 0; j < scale_count; j++) {
				if (fl->fontInfo[i].size == fl->scale[j]) break;
				if (fl->fontInfo[i].size < fl->scale[j]) {
					for (k = scale_count - 1; k >= j; k--) {
						fl->scale[k + 1] = fl->scale[k];
					}
					fl->scale[j] = fl->fontInfo[i].size;
					scale_count++;
					break;
				}
			}
			if (j == scale_count) {
				fl->scale[j] = fl->fontInfo[i].size;
				scale_count++;
			}
		}
	}

	/*
	 * This will probably never happen.
	 */
	if (scale_count == 0) {
		fl->scale[0] = fl->fontInfo[0].size;
		scale_count++;
	}

	/*
	 * Fill out the rest if there aren't FONT_SCALE_COUNT
	 */
	if (scale_count < FONT_SCALE_COUNT) {
		for (i = scale_count; i < FONT_SCALE_COUNT; i++) {
			fl->scale[i] = fl->scale[i - 1];
		}
		scale_count = FONT_SCALE_COUNT;
	}

	/*
	 * Set miscellaneous information.
	 */
	fl->count = count;

	return(fl);
}

void HTMLSetupFonts(HTMLInfo li) {
	char *name;
	HTMLClass lc = li->lc;

	/*
	 * Default HTML font.
	 */
	li->cfi = (HTMLFont)MPCGet(li->mp, sizeof(struct HTMLFontP));
	HTMLSetFontProp(li->cfi);
	HTMLSetFontScale(li->cfi, 2);

	/*
	 * Only need to do HTML font information setup once.
	 */
	if (lc->font_setup_done) return;

	lc->dpy = li->dpy;

	/*
	 * Font to use if all else fails
	 */
	name = ResourceGetString(li->cres, "html.defaultFont");
	if (name == NULL) name = "variable";
	lc->defaultFont = XLoadQueryFont(li->dpy, name);
	if (lc->defaultFont == NULL)
		lc->defaultFont = XLoadQueryFont(li->dpy, "fixed");
	if (lc->defaultFont == NULL)
		lc->defaultFont = XLoadQueryFont(li->dpy, "*");
	if (lc->defaultFont == NULL) {
		fprintf(stderr, "Could not get any X11 default font.\n");
		fflush(stderr);
		return;
	}

	/*
	 * Get the font list pattern for the proportional fonts.  Hopefully
	 * a reasonable pattern was selected.
	 */
	name = ResourceGetString(li->cres, "html.propFontPattern");
	if (name == NULL) name = "-adobe-times-*-*-*-*-*-*-*-*-*-*-iso8859-1";
	lc->prop = GetFontList(lc, name);

	/*
	 * Get the font list pattern for the fixed fonts.  Hopefully
	 * a reasonable pattern was selected.
	 */
	name = ResourceGetString(li->cres, "html.fixedFontPattern");
	if (name == NULL) name = "-misc-fixed-*-*-*-*-*-*-*-*-*-*-iso8859-1";
	lc->fixed = GetFontList(lc, name);

	lc->font_setup_done = true;

	return;
}

static void FreeFontList(HTMLClass lc, HTMLFontList fl) {
	int i;

	if (fl->fontInfo != NULL) {
		for (i = 0; i < XLFD_COUNT; i++) {
			if (fl->fontInfo[i].xfi != NULL &&
				fl->fontInfo[i].xfi != lc->defaultFont) {
				XFreeFont(lc->dpy, fl->fontInfo[i].xfi);
			}
		}
	}
	if (fl->names != NULL) XFreeFontNames(fl->names);
}

void HTMLFreeFonts(HTMLClass lc) {
	int s, st;
	if (lc->prop != NULL) FreeFontList(lc, lc->prop);
	if (lc->fixed != NULL) FreeFontList(lc, lc->fixed);

	for (s = 0; s < FONT_SCALE_COUNT; s++) {
		for (st = 0; st < 4; st++) {
			if (lc->xr_prop[s][st] != NULL && lc->xr_prop[s][st] != lc->xr_default) {
				XrFreeFont(lc->xr_prop[s][st]);
				lc->xr_prop[s][st] = NULL;
			}
			if (lc->xr_fixed[s][st] != NULL && lc->xr_fixed[s][st] != lc->xr_default) {
				XrFreeFont(lc->xr_fixed[s][st]);
				lc->xr_fixed[s][st] = NULL;
			}
		}
	}

	if (lc->xr_default != NULL) {
		XrFreeFont(lc->xr_default);
		lc->xr_default = NULL;
	}

	if (lc->defaultFont != NULL)
		XFreeFont(lc->dpy, lc->defaultFont);
}

HTMLFont HTMLDupFont(HTMLInfo li, HTMLFont f) {
	HTMLFont n;
	n = (HTMLFont)MPCGet(li->mp, sizeof(struct HTMLFontP));
	memcpy(n, f, sizeof(struct HTMLFontP));
	return(n);
}

void HTMLAddFontWeight(HTMLFont f) {
	f->weight++;
}

void HTMLAddFontSlant(HTMLFont f) {
	f->slant++;
}

void HTMLAddFontScale(HTMLFont f) {
	f->scale++;
}

void HTMLSetFontScale(HTMLFont f, int scale) {
	f->scale = scale;
}

void HTMLSetFontProp(HTMLFont f) {
	f->fixed = false;
}

void HTMLSetFontFixed(HTMLFont f) {
	f->fixed = true;
}
