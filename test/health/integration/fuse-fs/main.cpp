/**
 * Copyright (c) 2020 ~ 2026 KylinSec Co., Ltd.
 * kiran-cc-daemon is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 *
 * Author:    gaobo <gaobo@kylinsec.com.cn>
 */

/* FUSE 测试文件系统：statfs 返回值由状态文件驱动，不保存真实数据。 */

#define FUSE_USE_VERSION 31

#include <fuse3/fuse.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <sys/statvfs.h>

namespace
{
const char *g_statePath = nullptr;

void readState(unsigned long long *blocks, unsigned long long *bavail, unsigned long long *frsize)
{
    *blocks = 0;
    *bavail = 0;
    *frsize = 4096;

    FILE *file = fopen(g_statePath, "r");
    if (file == nullptr)
        return;
    const int matched = fscanf(file, "%llu %llu %llu", blocks, bavail, frsize);
    if (matched < 2)
    {
        *blocks = 0;
        *bavail = 0;
    }
    fclose(file);
}

int testGetattr(const char *path, struct stat *st, struct fuse_file_info *)
{
    memset(st, 0, sizeof(*st));
    if (strcmp(path, "/") != 0)
        return -ENOENT;

    st->st_mode = S_IFDIR | 0755;
    st->st_nlink = 2;
    return 0;
}

int testReaddir(const char *, void *buffer, fuse_fill_dir_t filler, off_t, struct fuse_file_info *,
                enum fuse_readdir_flags)
{
    filler(buffer, ".", nullptr, 0, FUSE_FILL_DIR_PLUS);
    filler(buffer, "..", nullptr, 0, FUSE_FILL_DIR_PLUS);
    return 0;
}

int testStatfs(const char *, struct statvfs *st)
{
    unsigned long long blocks = 0;
    unsigned long long bavail = 0;
    unsigned long long frsize = 4096;
    readState(&blocks, &bavail, &frsize);

    memset(st, 0, sizeof(*st));
    st->f_bsize = frsize;
    st->f_frsize = frsize;
    st->f_blocks = blocks;
    st->f_bfree = bavail;
    st->f_bavail = bavail;
    st->f_namemax = 255;
    return 0;
}

fuse_operations g_operations;
}  // namespace

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        fprintf(stderr, "usage: %s <state-file> <mountpoint>\n", argv[0]);
        return 2;
    }

    g_statePath = argv[1];

    g_operations.getattr = testGetattr;
    g_operations.readdir = testReaddir;
    g_operations.statfs = testStatfs;

    char *fuseArgv[] = {
        argv[0],
        const_cast<char *>("-f"),
        const_cast<char *>("-o"),
        const_cast<char *>("rw,nosuid,nodev"),
        argv[2],
        nullptr,
    };
    return fuse_main(5, fuseArgv, &g_operations, nullptr);
}
