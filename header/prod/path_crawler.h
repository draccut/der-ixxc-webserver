#ifndef PATH_WALK_H
#define PATH_WALK_H

#include <stdint.h>

#ifndef LSTAT_NOT_ENABLE
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#include <errno.h>
#include <ctype.h>
#include <errno.h>

#define WALK_ENTRY_PATH_MAX 0x1000
#define WALK_ENTRY_NAME_MAX 0x1000

#define PATH_MAX 0x1000

typedef int (*walk_fn_t)(int argc, char **argv);

typedef struct {
    char *path;
    const char *name;
    int type;
} PathEntry;

typedef struct {
    PathEntry *data;
    size_t len;
    size_t capacity;
} PathVec;

typedef struct {
    char *data;
    size_t capacity;
    size_t length;
} PrintBuf;

typedef struct {
    char path[WALK_ENTRY_PATH_MAX];
    char name[WALK_ENTRY_NAME_MAX];
    char kind;
} WalkEntry;

typedef struct {
    WalkEntry *rows;
    size_t len;
    size_t capacity;
} WalkTable;

#endif
