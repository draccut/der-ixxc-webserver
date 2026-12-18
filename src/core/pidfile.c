#define _POSIX_C_SOURCE 200809L

#include "../../header/prod/pidfile.h"

#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#include <pwd.h>
#include <grp.h>

#define NONROOT_PIDFILE "ixxc.pid"
#define IS_ROOT_PIDFILE "/run/ixxc.pid"

static int uid_from_name(const char *name, uid_t *uid_out)
{
    struct passwd *pw;
    if (!name || !*name || !uid_out) {
        errno = EINVAL;
        return -1;
    }
    errno = 0;
    pw = getpwnam(name);
    if (!pw) {
        if (errno == 0) {
            errno = ENOENT; /* undefind user */
        }
        return -1;
    }
    *uid_out = pw->pw_uid;
    return 0;
}

static int gid_from_name(const char *name, gid_t *gid_out)
{
    struct group *gr;
    if (!name || !*name || !gid_out) {
        errno = EINVAL;
        return -1;
    }
    errno = 0;
    gr = getgrnam(name);
    if (!gr) {
        if (errno == 0) {
            errno = ENOENT; /* undefind group */
        }
        return -1;
    }
    *gid_out = gr->gr_gid;
    return 0;
}

static int set_file_owner_and_mode(const char *path, mode_t mode, const char *owner, const char *group)
{
    uid_t uid = (uid_t)-1;
    gid_t gid = (gid_t)-1;
    if (!path || !*path) {
        errno = EINVAL;
        return -1;
    }
    if (owner) {
        if (uid_from_name(owner, &uid) != 0) return -1;
    }
    if (group) {
        if (gid_from_name(group, &gid) != 0) return -1;
    }
    if (owner || group) {
        if (chown(path, uid, gid) != 0) return -1;
    }
    if (mode != (mode_t)-1) {
        if (chmod(path, mode) != 0) return -1;
    }
    return 0;
}

static char *select_pidfile_path(void)
{
    const char *path;
    if (geteuid() != 0) {
        path = NONROOT_PIDFILE;
    } else {
        path = IS_ROOT_PIDFILE;
    }
    char *res = strdup(path);
    if (res == NULL) {
        return NULL;
    }
    return res;
}

int pidfile_create(void)
{
    int fd;
    int saved_errno;
    pid_t pid;
    char *path = select_pidfile_path();
    pid = getpid();
    fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd == -1) {
        return -1;
    }
    if (dprintf(fd, "%ld\n", (long)pid) < 0) {
        saved_errno = errno;
        close(fd);
        unlink(path);
        errno = saved_errno;
        return -1;
    }
    if (close(fd) == -1) {
        saved_errno = errno;
        unlink(path);
        errno = saved_errno;
        return -1;
    }
    if (geteuid() == 0) {
        if (set_file_owner_and_mode(path, 0644, "ixxc", "ixxc") != 0) {
            perror("set_file_owner_and_mode");
            return 1;
        }
    }
    return 0;
}

int pidfile_remove(void)
{
    char *path = select_pidfile_path();
    if (unlink(path) == -1) {
        return -1;
    }
    return 0;
}
