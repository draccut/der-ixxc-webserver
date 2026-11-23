#ifndef PATH_WALK_H
#define PATH_WALK_H

#include <stddef.h>

/*
 * path  – absolute, null-terminated path (heap-allocated)
 * name  – pointer into the same string, pointing at the basename
 * type  – 0 = file, 1 = directory
 */
typedef struct {
    char       *path;
    const char *name;
    int         type;   /* 0 = file, 1 = directory */
} PathEntry;

typedef struct {
    PathEntry *data;
    size_t     len;
    size_t     capacity;
} PathVec;

/* Initialize an empty PathVec */
void path_vec_init(PathVec *v);

/* Free the entire PathVec (including all path strings) */
void path_vec_free(PathVec *v);

/*
 * Safe recursive directory walk.
 *
 * - does not follow symlinks
 * - does not cross mount boundaries (compares device IDs)
 * - only records regular files and directories
 *
 * Returns a filled PathVec. Caller must call path_vec_free().
 */
PathVec safe_path_walk(const char *start_path);

#endif
