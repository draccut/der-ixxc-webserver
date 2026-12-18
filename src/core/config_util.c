#include "../../header/prod/config_util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define ANSI_RED   "\033[31m"
#define ANSI_BOLD  "\033[1m"
#define ANSI_RESET "\033[0m"

/*
 * Remove leading and trailing whitespace from a string in place.
 */
char *config_trim(char *s)
{
    while (*s && isspace((unsigned char)*s)) {
        s++;
    }
    if (*s == 0) {
        return s;
    }
    char *e = s + strlen(s) - 1;
    while (e > s && isspace((unsigned char)*e)) {
        *e = 0;
        e--;
    }
    return s;
}

/*
 * Return non-zero when s begins with the given prefix.
 */
int config_starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

/*
 * Extract the next non-empty comma-separated token.
 * Empty fields produced by trailing commas are skipped.
 */
char *config_next_list_item(char **pp)
{
    char *p = *pp;
    if (!p) {
        return NULL;
    }
    while (1) {
        while (*p && isspace((unsigned char)*p)) {
            p++;
        }
        if (!*p) {
            *pp = p;
            return NULL;
        }
        char *start = p;
        while (*p && *p != ',') {
            p++;
        }
        if (*p == ',') {
            *p = 0;
            *pp = p + 1;
        } else {
            *pp = p;
        }
        char *item = config_trim(start);
        if (*item) {
            return item;
        }
    }
}

/*
 * Safely copy a string into a fixed-size buffer, guaranteeing null-termination.
 */
void config_safe_copy(char *dst, size_t dst_sz, const char *src)
{
    if (dst_sz == 0) {
        return;
    }
    strncpy(dst, src, dst_sz - 1);
    dst[dst_sz - 1] = '\0';
}

/*
 * Print a syntax error with ANSI colour and terminate the process.
 */
void config_die_syntax(const char *file, int line, const char *msg)
{
    fprintf(stderr, ANSI_RED ANSI_BOLD "syntax error" ANSI_RESET
    " in %s:%d: %s\n", file, line, msg);
    exit(1);
}

/*
 * Print a generic fatal error and terminate the process.
 */
void config_die_error(const char *msg)
{
    fprintf(stderr, ANSI_RED ANSI_BOLD "error" ANSI_RESET " %s\n", msg);
    exit(1);
}
