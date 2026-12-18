#ifndef FRONTEND_RES_H
#define FRONTEND_RES_H

#include <stddef.h>

extern const char CSS_BLOB_DATA[];
extern const char JS_BLOB_DATA[];
extern const char * const CSS_BLOB;
extern const char * const JS_BLOB;
extern const char * const FRONTEND_RES[2];
size_t frontend_css_len(void);
size_t frontend_js_len(void);

#endif
