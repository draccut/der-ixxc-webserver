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

void path_vec_init(PathVec *v);
void path_vec_free(PathVec *v);
PathVec path_walk(const char *start_path);

#endif
