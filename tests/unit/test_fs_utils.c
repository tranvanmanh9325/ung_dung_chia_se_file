#include <assert.h>
#include "../fs_test_dir.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../src/server/util/fs_utils.h"

static void copy(size_t size)
{
    FILE *f = fopen("root/1/in", "wb");
    assert(f);
    for (size_t i = 0; i < size; ++i) assert(fputc((int)(i % 251), f) != EOF);
    assert(fclose(f) == 0);
    assert(fs_copy_file("root/1/in", "root/1/out") == 0);
    assert(fs_copy_file("root/1/in", "root/1/out") == -1 && errno == EEXIST);
    f = fopen("root/1/out", "rb");
    assert(f);
    for (size_t i = 0; i < size; ++i) assert(fgetc(f) == (int)(i % 251));
    assert(fgetc(f) == EOF && feof(f));
    assert(fclose(f) == 0);
    assert(unlink("root/1/out") == 0);
}

int main(void)
{
    char tmp[PATH_MAX], buf[128];
    fs_test_mkdir(tmp, "utils");
    assert(fs_valid_name("abc.txt"));
    assert(!fs_user_name(".UPLOAD-abc") && fs_path_is_safe("root/1/.UPLOAD-abc"));
    assert(!fs_valid_name(NULL) && !fs_valid_name("") && !fs_valid_name(".."));
    assert(!fs_valid_name("a/b") && !fs_valid_name("a b") && !fs_valid_name("a\n"));
    assert(!fs_path_is_safe("root/../x") && !fs_path_is_safe("root/a//x"));
    assert(!fs_path_is_safe("/tmp"));
    assert(mkdir("root", 0700) == 0 && mkdir("root/1", 0700) == 0);
    assert(mkdir("outside", 0700) == 0 && symlink("../../outside", "root/1/link") == 0);
    assert(!fs_path_is_safe("root/1/link") && !fs_path_is_safe("root/1/link/a"));
    assert(fs_full_path("root/1/in", buf, sizeof(buf)) == 0 && !strcmp(buf, "./root/1/in"));
    assert(fs_full_path("root/1/in", buf, 1) == -1);
    assert(fs_trash_name("./root/1/in", 5, buf, sizeof(buf)) == 0);
    assert(strncmp(buf, "./root/1/.trash-5-", strlen("./root/1/.trash-5-")) == 0);
    assert(fs_copy_file("root/1/missing", "root/1/out") == -1);
    pthread_mutex_lock(&fs_tree_mutex);
    assert(fs_temp_name(1, "copy", buf, 1) == -1 && errno == ENAMETOOLONG);
    pthread_mutex_unlock(&fs_tree_mutex);
    assert(fs_copy_file("root/1", "root/1/out") == -1);
    assert(access("root/1/out", F_OK) < 0);
    assert(fs_remove_tree("root/1/missing") == -1);
    copy(0);
    copy(5);
    copy(137000);
    assert(fs_remove_tree("./root/1") == 0 && access("outside", F_OK) == 0);
    assert(rmdir("outside") == 0 && rmdir("root") == 0);
    fs_test_rmdir(tmp);
    puts("PASS: test_fs_utils");
}
