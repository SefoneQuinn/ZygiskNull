// Scans loaded libraries in memory to see which hooks they need.
#include "hooks_elfscan.h"
#include <link.h>
#include <elf.h>
#include <string.h>
#include <sys/stat.h>
#include <android/log.h>

#define ZN_TAG "ZygiskNull"
#define N_TARGETS 8
static const char *TARGET_SYMS[N_TARGETS] = {
    "open", "open64", "openat", "openat64",
    "__system_property_get", "__system_property_read_callback",
    "readlink", "readlinkat"
};
static const char *const ALLOW_BASE[] = {
    "libjavacore.so", "libandroid_runtime.so", "libbase.so",
    "libcutils.so", nullptr
};

static bool hooked_lib(const char *path) {
    if (!path) return false;
    if (strncmp(path, "/data/app/", 10) == 0) return true;
    const char *slash = strrchr(path, '/');
    const char *base = slash ? slash + 1 : path;
    for (int i = 0; ALLOW_BASE[i]; i++) {
        if (strcmp(base, ALLOW_BASE[i]) == 0) return true;
    }
    return false;
}

struct dl_entry {
    char path[256];
    ElfW(Addr) base;
    const ElfW(Phdr) *phdr;
    int phnum;
};
struct dl_collect_ctx {
    dl_entry *entries;
    int n;
    int max;
};

static int dl_collect_cb(struct dl_phdr_info *info, size_t, void *data) {
    dl_collect_ctx *ctx = (dl_collect_ctx *) data;
    if (ctx->n >= ctx->max) return 0;
    const char *name = info->dlpi_name;
    if (!name || name[0] == 0) return 0; // skip main exe / vdso-style entries
    dl_entry &e = ctx->entries[ctx->n];
    strncpy(e.path, name, sizeof(e.path) - 1);
    e.path[sizeof(e.path) - 1] = 0;
    e.base = info->dlpi_addr;
    e.phdr = info->dlpi_phdr;
    e.phnum = info->dlpi_phnum;
    ctx->n++;
    return 0;
}

// Marks which target symbols this library imports.
static void find_imported_targets(const dl_entry &e, bool present[N_TARGETS]) {
    for (int i = 0; i < N_TARGETS; i++) present[i] = false;

    const ElfW(Dyn) *dyn = NULL;
    for (int i = 0; i < e.phnum; i++) {
        if (e.phdr[i].p_type == PT_DYNAMIC) {
            dyn = (const ElfW(Dyn) *) (e.base + e.phdr[i].p_vaddr);
            break;
        }
    }
    if (!dyn) return;

    const ElfW(Sym) *symtab = NULL;
    const char *strtab = NULL;
    const void *jmprel = NULL;
    ElfW(Xword) pltrelsz = 0;
    ElfW(Sxword) pltrel_type = DT_RELA;

    // Some dynamic addresses already include the load bias.
    auto resolve = [&](ElfW(Addr) raw) -> ElfW(Addr) {
        return raw >= e.base ? raw : e.base + raw;
    };
    for (const ElfW(Dyn) *d = dyn; d->d_tag != DT_NULL; d++) {
        switch (d->d_tag) {
            case DT_SYMTAB: symtab = (const ElfW(Sym) *) resolve(d->d_un.d_ptr); break;
            case DT_STRTAB: strtab = (const char *) resolve(d->d_un.d_ptr); break;
            case DT_JMPREL: jmprel = (const void *) resolve(d->d_un.d_ptr); break;
            case DT_PLTRELSZ: pltrelsz = d->d_un.d_val; break;
            case DT_PLTREL: pltrel_type = d->d_un.d_val; break;
        }
    }
    if (!symtab || !strtab || !jmprel || pltrelsz == 0) return;
    if (pltrel_type != DT_RELA) return; // arm64 (and x86_64): always RELA

    size_t n_entries = pltrelsz / sizeof(ElfW(Rela));
    const ElfW(Rela) *relas = (const ElfW(Rela) *) jmprel;
    for (size_t i = 0; i < n_entries; i++) {
        size_t sym_idx = ELF64_R_SYM(relas[i].r_info);
        const char *sym_name = strtab + symtab[sym_idx].st_name;
        for (int t = 0; t < N_TARGETS; t++) {
            if (!present[t] && strcmp(sym_name, TARGET_SYMS[t]) == 0) {
                present[t] = true;
            }
        }
    }
}

extern "C" int zygisknull_elfscan_libc_hooks(struct zygisknull_lib_hooks *out, int max) {
    dl_entry entries[ZN_ELFSCAN_MAX];
    dl_collect_ctx ctx{entries, 0, ZN_ELFSCAN_MAX};
    dl_iterate_phdr(dl_collect_cb, &ctx);

    int n = 0;
    for (int i = 0; i < ctx.n && n < max; i++) {
        struct stat st;
        if (stat(entries[i].path, &st) != 0) continue;

        if (!hooked_lib(entries[i].path)) continue;
        bool present[N_TARGETS];
        find_imported_targets(entries[i], present);
        bool any = false;
        for (int t = 0; t < N_TARGETS; t++) if (present[t]) any = true;
        if (!any) continue;

        zygisknull_lib_hooks &h = out[n];
        h.dev = st.st_dev;
        h.inode = st.st_ino;
        strncpy(h.path, entries[i].path, sizeof(h.path) - 1);
        h.path[sizeof(h.path) - 1] = 0;
        h.has_open = present[0];
        h.has_open64 = present[1];
        h.has_openat = present[2];
        h.has_openat64 = present[3];
        h.has_propget = present[4];
        h.has_propcb = present[5];
        h.has_readlink = present[6];
        h.has_readlinkat = present[7];
        n++;
    }
    __android_log_print(ANDROID_LOG_INFO, ZN_TAG,
            "checked %d libraries", ctx.n);
    return n;
}
