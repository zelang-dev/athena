/*
 * css.h
 */

#ifndef __CSS_H__
#define __CSS_H__ 1

#include <stdbool.h>
#include <stddef.h>

typedef struct CSSPropertyP *CSSProperty;
typedef struct CSSSelectorP *CSSSelector;
typedef struct CSSRuleP *CSSRule;
typedef struct CSSContextP *CSSContext;

typedef enum {
	CSS_DISPLAY_INLINE = 0,
	CSS_DISPLAY_BLOCK,
	CSS_DISPLAY_INLINE_BLOCK,
	CSS_DISPLAY_FLEX,
	CSS_DISPLAY_INLINE_FLEX,
	CSS_DISPLAY_GRID,
	CSS_DISPLAY_INLINE_GRID,
	CSS_DISPLAY_NONE
} CSSDisplayType;

typedef enum {
	CSS_FLEX_ROW = 0,
	CSS_FLEX_ROW_REVERSE,
	CSS_FLEX_COLUMN,
	CSS_FLEX_COLUMN_REVERSE
} CSSFlexDirection;

typedef enum {
	CSS_JUSTIFY_START = 0,
	CSS_JUSTIFY_END,
	CSS_JUSTIFY_CENTER,
	CSS_JUSTIFY_SPACE_BETWEEN,
	CSS_JUSTIFY_SPACE_AROUND,
	CSS_JUSTIFY_SPACE_EVENLY
} CSSJustifyContent;

typedef struct {
	CSSDisplayType    display;
	CSSFlexDirection  flex_direction;
	CSSJustifyContent justify_content;
	bool              flex_wrap;
	int               flex_grow;
	int               flex_shrink;
	int               flex_basis_px;   /* -1 = auto */
	int               gap_px;
	int               grid_cols;       /* >0 when grid-template-columns has N tracks */
	int               col_widths[16];  /* resolved px widths or -1 for 1fr/auto */
	int               col_fr[16];      /* fr weights (default 1 for auto/fr) */
	int               width_px;        /* >0 if explicit px width */
	int               width_pct;       /* >0 if explicit % width */
	int               min_width_px;
	int               max_width_px;
	int               order;
} CSSLayoutMetrics;

typedef void(*CSSProc)(void *);
void CSSDestroyContext(CSSContext);
CSSContext CSSParseBuffer(BowContext, char *, size_t, CSSProc, void *);
void CSSAppendBuffer(CSSContext, char *, size_t);
CSSSelector CSSCreateSelector(MemPool);
void CSSSetSelector(CSSSelector, char *, char *, char *, char *);
void CSSSetSelectorAttrs(CSSSelector, const char *);
char *CSSFindProperty(CSSContext, GList, char *);
char *CSSGetInlineProperty(const char *, const char *);
void CSSResolveLayoutMetrics(CSSContext, GList, const char *, unsigned int avail_w, CSSLayoutMetrics *out);
void CSSPrintSelectorList(GList);
void CSSPrint(CSSContext);

#endif /* __CSS_H__ */
