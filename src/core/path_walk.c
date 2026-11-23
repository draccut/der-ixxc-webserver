#define _POSIX_C_SOURCE 200809L

#include "path_walk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#include <errno.h>

/* ------------------------------------------------------------------ */
/* PathVec helpers                                                    */
/* ------------------------------------------------------------------ */

void path_vec_init(PathVec *v)
{
    v->data     = NULL;
    v->len      = 0;
    v->capacity = 0;
}

static int path_vec_push(PathVec *v, char *path, const char *name, int type)
{
    if (v->len >= v->capacity) {
        size_t new_cap = v->capacity ? v->capacity * 2 : 64;
        PathEntry *tmp = realloc(v->data, new_cap * sizeof(PathEntry));
        if (!tmp)
            return -1;
        v->data     = tmp;
        v->capacity = new_cap;
    }
    v->data[v->len].path = path;
    v->data[v->len].name = name;
    v->data[v->len].type = type;
    v->len++;
    return 0;
}

void path_vec_free(PathVec *v)
{
    if (!v)
        return;
    for (size_t i = 0; i < v->len; i++)
        free(v->data[i].path);
    free(v->data);
    v->data     = NULL;
    v->len      = 0;
    v->capacity = 0;
}

/* ------------------------------------------------------------------ */
/* Internal recursive walk                                            */
/* ------------------------------------------------------------------ */

static void safe_walk_recursive(const char *dir, dev_t root_dev, PathVec *out)
{
    DIR *d = opendir(dir);
    if (!d) {
        fprintf(stderr, "opendir('%s'): %s\n", dir, strerror(errno));
        return;
    }

    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        /* Skip "." and ".." */
        if (entry->d_name[0] == '.' &&
            (entry->d_name[1] == '\0' ||
            (entry->d_name[1] == '.' && entry->d_name[2] == '\0')))
            continue;

        char full[PATH_MAX];
        int n = snprintf(full, sizeof(full), "%s/%s", dir, entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(full)) {
            fprintf(stderr, "path too long: %s/%s\n", dir, entry->d_name);
            continue;
        }

        /* lstat so we can detect symlinks without following them */
        struct stat st;
        if (lstat(full, &st) != 0)
            continue;

        /* Completely ignore symlinks */
        if (S_ISLNK(st.st_mode))
            continue;

        /* Mount boundary: different device → skip */
        if (st.st_dev != root_dev)
            continue;

        /* Only regular files and directories */
        int type;
        if (S_ISREG(st.st_mode)) {
            type = 0;           /* file */
        } else if (S_ISDIR(st.st_mode)) {
            type = 1;           /* directory */
        } else {
            continue;           /* sockets, devices, fifos … ignored */
        }

        char *path = strdup(full);
        if (!path)
            continue;

        /* name points into the same string at the basename */
        const char *name = strrchr(path, '/');
        name = name ? name + 1 : path;

        if (path_vec_push(out, path, name, type) != 0) {
            free(path);
            continue;
        }

        if (type == 1)
            safe_walk_recursive(full, root_dev, out);
    }

    closedir(d);
}

/* ------------------------------------------------------------------ */
/* Public entry point                                                 */
/* ------------------------------------------------------------------ */

PathVec safe_path_walk(const char *start_path)
{
    PathVec vec;
    path_vec_init(&vec);

    if (!start_path || !*start_path) {
        fprintf(stderr, "safe_path_walk: empty path\n");
        return vec;
    }

    char resolved[PATH_MAX];
    if (!realpath(start_path, resolved)) {
        fprintf(stderr, "realpath('%s'): %s\n", start_path, strerror(errno));
        return vec;
    }

    struct stat st;
    if (lstat(resolved, &st) != 0) {
        fprintf(stderr, "lstat('%s'): %s\n", resolved, strerror(errno));
        return vec;
    }

    if (!S_ISDIR(st.st_mode)) {
        fprintf(stderr, "'%s' is not a directory\n", resolved);
        return vec;
    }

    /* Remember device of the starting directory → mount protection */
    dev_t root_dev = st.st_dev;

    /* Also record the starting directory itself */
    char *path = strdup(resolved);
    if (path) {
        const char *name = strrchr(path, '/');
        name = name ? name + 1 : path;
        if (path_vec_push(&vec, path, name, 1) != 0)
            free(path);
    }

    safe_walk_recursive(resolved, root_dev, &vec);
    return vec;
}
