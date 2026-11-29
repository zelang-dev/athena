/*
 * css.h
 */

#ifndef __CSS_H__
#define __CSS_H__ 1

typedef struct CSSPropertyP *CSSProperty;
typedef struct CSSSelectorP *CSSSelector;
typedef struct CSSRuleP *CSSRule;
typedef struct CSSContextP *CSSContext;

typedef void(*CSSProc)(void *);
void CSSDestroyContext(CSSContext);
CSSContext CSSParseBuffer(BowContext, char *, size_t, CSSProc, void *);
void CSSAppendBuffer(CSSContext, char *, size_t);
CSSSelector CSSCreateSelector(MemPool);
void CSSSetSelector(CSSSelector, char *, char *, char *, char *);
char *CSSFindProperty(CSSContext, GList, char *);
char *CSSGetInlineProperty(const char *, const char *);
void CSSPrintSelectorList(GList);
void CSSPrint(CSSContext);

#endif /* __CSS_H__ */
