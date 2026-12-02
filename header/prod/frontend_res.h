#ifndef FRONTEND_RES_H
#define FRONTEND_RES_H

#include <stddef.h>

/*
 * lengths of the two payloads excluding
 * their terminating 0x0 byte
 */
#define CSS_LEN 1787
#define JS_LEN  5453

/*
 * full merged size including both
 * zero string terminations
 */
#define MERGED_LEN  (CSS_LEN + 1 + JS_LEN + 1)

#define CSS_OFF  0
#define JS_OFF   (CSS_LEN + 1)

extern const char MERGED_BUFF[MERGED_LEN];
extern const char * const FRONTED_RES[2];
extern const char * const CSS_BLOB;
extern const char * const JS_BLOB;

#endif
