#define _XOPEN_SOURCE 500

#include "../../header/prod/recreate_dir.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
#include <ftw.h>

struct chmod_ctx {
    mode_t mode;
    int    err;
};

static mode_t g_chmod_mode;

static int chmod_cb_real(const char *fpath, const struct stat *sb, int typeflag, struct FTW *ftwbuf)
{
    (void)sb;
    (void)typeflag;
    (void)ftwbuf;
    if (chmod(fpath, g_chmod_mode) != 0) {
        perror(fpath);
        return -1;
    }
    return 0;
}

static int remove_cb(const char *fpath, const struct stat *sb, int typeflag, struct FTW *ftwbuf)
{
    (void)sb;
    (void)typeflag;
    (void)ftwbuf;
    if (remove(fpath) != 0) {
        perror(fpath);
        return -1;
    }
    return 0;
}

int remove_path_recursive(const char *path)
{
    struct stat st;
    if (!path || !*path) {
        errno = EINVAL;
        return -1;
    }
    if (stat(path, &st) != 0) {
        if (errno == ENOENT) {
            return 0;
        }
        return -1;
    }
    if (S_ISDIR(st.st_mode)) {
        return nftw(path, remove_cb, 64, FTW_DEPTH | FTW_PHYS);
    }
    return remove(path);
}

static int mkdir_p(const char *path)
{
    char *tmp;
    char *p;
    size_t len;
    struct stat st;
    if (!path || !*path) {
        errno = EINVAL;
        goto jmp_error_label;
    }
    if (stat(path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
             return 0;
        }
        errno = ENOTDIR;
        goto jmp_error_label;
    }
    len = strlen(path);
    tmp = malloc(len + 1);
    if (!tmp) goto jmp_error_label;
    memcpy(tmp, path, len + 1);
    p = tmp;
    if (*p == '/') p++;
    for (; *p; p++) {
        if (*p != '/') {
            continue;
        }
        *p = '\0';
        if (tmp[0] != '\0') {
            if (mkdir(tmp, 0700) != 0 && errno != EEXIST) {
                free(tmp);
                goto jmp_error_label;
            }
            if (errno == EEXIST) {
                if (stat(tmp, &st) != 0 || !S_ISDIR(st.st_mode)) {
                    errno = ENOTDIR;
                    free(tmp);
                    goto jmp_error_label;
                }
            }
        }
        *p = '/';
    }
    if (mkdir(tmp, 0700) != 0 && errno != EEXIST) {
        free(tmp);
        goto jmp_error_label;
    }
    if (stat(tmp, &st) != 0 || !S_ISDIR(st.st_mode)) {
        if (errno == 0) {
            errno = ENOTDIR;
        }
        free(tmp);
        goto jmp_error_label;
    }
    free(tmp);
    return 0;
    jmp_error_label:
    return -1;
}

static int chmod_recursive(const char *path, mode_t mode)
{
    struct stat st;
    if (!path || !*path) {
        errno = EINVAL;
        return -1;
    }
    if (stat(path, &st) != 0) {
        return -1;
    }
    g_chmod_mode = mode;
    if (S_ISDIR(st.st_mode)) {
        return nftw(path, chmod_cb_real, 64, FTW_PHYS);
    }
    return chmod(path, mode);
}

static int mkdir_p_chmod(const char *path, mode_t mode)
{
    if (mkdir_p(path) != 0) {
        return -1;
    }
    return chmod_recursive(path, mode);
}

/*
 * @return: 0: ok
 * @return: 1: error
 */
int mkdir_p_by_path(const char *dir_path)
{
    const char *p = dir_path;
    if (remove_path_recursive(p) != 0) {
        perror("remove_path_recursive");
        return 1;
    }
    printf("gelöscht: %s\n", p);
    if (mkdir_p_chmod(p, 0700) != 0) {
        perror("mkdir_p_chmod");
        return 1;
    }
    printf("angelegt + 0700: %s\n", p);
    return 0;
}

#ifdef _UNIT_TEST_FLAG  /* gcc -D_UNIT_TEST_FLAG -Wall -Wextra recreate_dir.c -o recreate_dir && ./recreate_dir */

#include <stdio.h>

int main(void)
{
    const char *p = "/tmp/c_build_docss";
    if (remove_path_recursive(p) != 0) {
        perror("remove_path_recursive");
        return 1;
    }
    printf("gelöscht: %s\n", p);
    if (mkdir_p_chmod(p, 0700) != 0) {
        perror("mkdir_p_chmod");
        return 1;
    }
    printf("angelegt + 0700: %s\n", p);
    return 0;
}

#endif
