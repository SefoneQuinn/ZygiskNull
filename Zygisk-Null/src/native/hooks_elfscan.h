#pragma once
#include <sys/types.h>

#define ZN_ELFSCAN_MAX 256

// One loaded library and the target symbols it imports.
struct zygisknull_lib_hooks {
    dev_t dev;
    ino_t inode;
    char path[256];
    bool has_open;
    bool has_open64;
    bool has_openat;
    bool has_openat64;
    bool has_statvfs;
    bool has_statfs;
    bool has_propget;
    bool has_propcb;
    bool has_readlink;
    bool has_readlinkat;
};

// Finds loaded libraries that import at least one target symbol.
// Returns the number of entries written to out.
extern "C" int zygisknull_elfscan_libc_hooks(struct zygisknull_lib_hooks *out, int max);
