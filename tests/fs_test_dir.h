#ifndef FS_TEST_DIR_H
#define FS_TEST_DIR_H
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static inline void fs_test_mkdir(char path[PATH_MAX], const char *name)
{
    const char *base = getenv("FS_TEST_DIR");
    if (!base || !*base) base = "/tmp";
    assert(base[0] == '/');
    int n = snprintf(path, PATH_MAX, "%s/fs_%s_XXXXXX", base, name);
    assert(n > 0 && n < PATH_MAX);
    assert(mkdtemp(path) && chdir(path) == 0);
}

static inline void fs_test_rmdir(const char *path)
{
    assert(unlink("logs/server.log") == 0 || errno == ENOENT);
    assert(rmdir("logs") == 0 || errno == ENOENT);
    assert(chdir("/") == 0 && rmdir(path) == 0);
}
#endif
