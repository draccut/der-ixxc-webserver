#ifndef RECREATE_DIR_H
#define RECREATE_DIR_H

#include <sys/types.h>

int remove_path_recursive(const char *path);
int mkdir_p_by_path(const char *dir_path);

#endif
