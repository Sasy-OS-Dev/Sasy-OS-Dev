#ifndef SASY_SYSFS_H
#define SASY_SYSFS_H

#include <stdint.h>
#include <stddef.h>
#include "fat32.h"

typedef struct __attribute__((packed)) {
    char magic[4];
    uint16_t ver, flags;
    uint32_t id, rsv;
} sbin_hdr_t;

typedef struct __attribute__((packed)) {
    char magic[4];
    uint16_t ver, flags;
    uint32_t code_len, str_len;
} sys_smk_hdr_t;

static uint32_t sys_home_clus = 0;
static uint32_t sys_home_sasy_clus = 0;
static uint32_t sys_emu_clus = 0;
static uint32_t sys_system_clus = 0;
static uint32_t sys_bin_clus = 0;

static int sys_is_bin_dir(uint32_t clus) { return sys_bin_clus >= 2 && clus == sys_bin_clus; }

static int sys_is_valid_bin_buf(const uint8_t *buf, uint32_t len) {
    if (!buf || len < 16) return 0;
    if (memcmp(buf, "SBIN", 4) == 0) return ((const sbin_hdr_t *)buf)->ver == 1;
    if (memcmp(buf, "SMK1", 4) == 0) {
        const sys_smk_hdr_t *h = (const sys_smk_hdr_t *)buf;
        return h->ver == 1 && (uint32_t)sizeof(sys_smk_hdr_t) + h->code_len + h->str_len <= len;
    }
    return 0;
}

static uint32_t f32_ensure_dir(uint32_t parent, const char *name) {
    f32_meta_t m;
    if (f32_find(parent, name, &m) && (m.raw[11] & 0x10)) return f32_entry_clus(m.raw);
    uint32_t nc = f32_alloc_clus();
    if (!nc || !f32_create_entry_lfn(parent, name, 0x10, nc, 0)) return 0;
    uint8_t z[512]; memset(z, 0, 512);
    memset(z, ' ', 11); z[0] = '.'; z[11] = 0x10;
    wr16(z + 20, (uint16_t)(nc >> 16)); wr16(z + 26, (uint16_t)nc);
    uint32_t par = (parent == f32_root) ? 0 : parent;
    memset(z + 32, ' ', 11); z[32] = '.'; z[33] = '.'; z[43] = 0x10;
    wr16(z + 52, (uint16_t)(par >> 16)); wr16(z + 58, (uint16_t)par);
    ahci_write(f32_clus_lba(nc), z);
    return nc;
}

static int f32_write_in(uint32_t dir, const char *name, const uint8_t *data, uint32_t len) {
    uint32_t old = f32_cwd; f32_cwd = dir;
    int ok = f32_write_stream(name, data, len, 0);
    f32_cwd = old; return ok;
}

static int f32_cd_path(const char *path) {
    if (!f32_mounted || !path || !*path) return 0;
    uint32_t cur = f32_cwd, pc[16]; char pn[16][48]; int pd = f32_depth;
    memcpy(pc, f32_path_clus, sizeof(pc)); memcpy(pn, f32_path_names, sizeof(pn));
    const char *p = path;
    if (*p == '/') { cur = f32_root; pd = 0; while (*p == '/') p++; }
    while (*p) {
        char seg[48]; int i = 0;
        while (*p && *p != '/' && i < 47) seg[i++] = *p++;
        seg[i] = 0; while (*p == '/') p++;
        if (!i || (seg[0] == '.' && !seg[1])) continue;
        if (seg[0] == '.' && seg[1] == '.' && !seg[2]) {
            if (pd > 0) { pd--; cur = pd ? pc[pd - 1] : f32_root; }
            continue;
        }
        f32_meta_t m; if (!f32_find(cur, seg, &m) || !(m.raw[11] & 0x10)) return 0;
        uint32_t nc = f32_entry_clus(m.raw); if (nc < 2) nc = f32_root;
        cur = nc; if (pd < 16) { pc[pd] = nc; s_copy(pn[pd], m.name, 48); pd++; }
    }
    f32_cwd = cur; f32_depth = pd;
    memcpy(f32_path_clus, pc, sizeof(pc)); memcpy(f32_path_names, pn, sizeof(pn));
    return 1;
}

static void sysfs_write_sbin(const char *name, uint32_t id) {
    if (!sys_bin_clus || f32_find(sys_bin_clus, name, NULL)) return;
    sbin_hdr_t h; memset(&h, 0, sizeof(h));
    h.magic[0] = 'S'; h.magic[1] = 'B'; h.magic[2] = 'I'; h.magic[3] = 'N';
    h.ver = 1; h.id = id;
    f32_write_in(sys_bin_clus, name, (const uint8_t *)&h, sizeof(h));
}

static void sysfs_write_cfg(const char *name, const char *txt) {
    if (!sys_system_clus) return;
    f32_write_in(sys_system_clus, name, (const uint8_t *)txt, (uint32_t)s_len(txt));
}

static void sysfs_init_dirs(void) {
    if (!f32_mounted) return;
    sys_home_clus      = f32_ensure_dir(f32_root, "home");
    sys_home_sasy_clus = sys_home_clus ? f32_ensure_dir(sys_home_clus, "sasy") : 0;
    sys_emu_clus       = sys_home_clus ? f32_ensure_dir(sys_home_clus, "emu")  : 0;
    sys_system_clus    = f32_ensure_dir(f32_root, "system");
    sys_bin_clus       = f32_ensure_dir(f32_root, "bin");

    if (sys_system_clus) {
        char buf[256], b[24];
        s_copy(buf, "OS=SASY\nARCH=x86_64-UEFI\nCPU=", sizeof(buf));
        s_cat(buf, cpu_brand, sizeof(buf)); s_cat(buf, "\n", sizeof(buf));
        sysfs_write_cfg("kernel.cfg", buf);
        sysfs_write_cfg("version", "SASY x86_64 Bare-Metal UEFI\n");
    }

    static const char *gcmds[] = {
        "ls","cd","pwd","mkdir","touch","write","append","cat","rm","cp","mv",
        "stat","df","sync","hexdump","edit","sasyeditor","smaker","run","fg",
        "clear","help","free","ping","dns","http","https","ifconfig","arp","usb","reboot","shutdown"
    };
    for (uint32_t i = 0; i < (uint32_t)(sizeof(gcmds) / sizeof(gcmds[0])); i++) sysfs_write_sbin(gcmds[i], i + 1U);
    ahci_flush(); f32_cd_path("/home/sasy");
}

#define EMU_MAX  64
#define EMU_NAME 32
#define EMU_DATA 512
typedef struct {
    uint8_t used, is_dir; int16_t parent;
    char name[EMU_NAME]; uint32_t size; char data[EMU_DATA];
} emu_node_t;

static emu_node_t *emu_nodes = NULL;
static int emu_active = 0;
static int16_t emu_cwd = 0;

static int emu_find(int16_t dir, const char *name) {
    if (!emu_nodes) return -1;
    for (int i = 0; i < EMU_MAX; i++) if (emu_nodes[i].used && emu_nodes[i].parent == dir && f32_cieq(emu_nodes[i].name, name)) return i;
    return -1;
}
static int emu_alloc(int16_t parent, const char *name, uint8_t is_dir) {
    if (!emu_nodes || emu_find(parent, name) >= 0) return -1;
    for (int i = 0; i < EMU_MAX; i++) {
        if (!emu_nodes[i].used) {
            memset(&emu_nodes[i], 0, sizeof(emu_node_t));
            emu_nodes[i].used = 1; emu_nodes[i].is_dir = is_dir; emu_nodes[i].parent = parent;
            s_copy(emu_nodes[i].name, name, EMU_NAME); return i;
        }
    }
    return -1;
}

typedef struct { int16_t parent; int depth; } emu_clone_ctx_t;
static void emu_clone_cb(const f32_meta_t *m, void *v) {
    emu_clone_ctx_t *ctx = (emu_clone_ctx_t *)v;
    if (m->name[0] == '.' && (m->name[1] == 0 || (m->name[1] == '.' && m->name[2] == 0))) return;
    int is_d = (m->raw[11] & 0x10) != 0;
    int id = emu_alloc(ctx->parent, m->name, (uint8_t)is_d);
    if (id < 0) return;
    if (is_d) {
        if (ctx->depth < 3) {
            emu_clone_ctx_t sub = { (int16_t)id, ctx->depth + 1 };
            f32_iter_dir(f32_entry_clus(m->raw), emu_clone_cb, &sub);
        }
    } else {
        uint32_t sz = rd32(m->raw + 28), got = 0;
        if (sz > 0) {
            uint32_t lim = sz > EMU_DATA - 1 ? EMU_DATA - 1 : sz;
            uint8_t *d = f32_read_alloc(f32_entry_clus(m->raw), lim, &got);
            if (d) { memcpy(emu_nodes[id].data, d, got); emu_nodes[id].size = got; kfree(d); }
        }
    }
}

static void emu_enter(void) {
    if (!emu_nodes) emu_nodes = (emu_node_t *)kmalloc(sizeof(emu_node_t) * EMU_MAX);
    if (!emu_nodes) return;
    memset(emu_nodes, 0, sizeof(emu_node_t) * EMU_MAX);
    emu_nodes[0].used = 1; emu_nodes[0].is_dir = 1; emu_nodes[0].parent = -1;
    s_copy(emu_nodes[0].name, "/", EMU_NAME);
    if (f32_mounted) { emu_clone_ctx_t ctx = { 0, 0 }; f32_iter_dir(f32_root, emu_clone_cb, &ctx); }
    emu_cwd = 0; emu_active = 1;
}

static void emu_exit(void) {
    emu_active = 0; emu_cwd = 0;
    if (emu_nodes) { kfree(emu_nodes); emu_nodes = NULL; }
    if (f32_mounted) f32_cd_path("/home/sasy");
}

static void emu_path_str(char *out, size_t max) {
    if (!emu_nodes || emu_cwd == 0) { s_copy(out, "/", max); return; }
    int16_t st[16]; int sp = 0;
    for (int16_t c = emu_cwd; c > 0 && sp < 16; c = emu_nodes[c].parent) st[sp++] = c;
    out[0] = 0;
    for (int i = sp - 1; i >= 0; i--) { s_cat(out, "/", max); s_cat(out, emu_nodes[st[i]].name, max); }
}

static int emu_cd_path(const char *path) {
    if (!emu_nodes) return 0;
    int16_t cur = emu_cwd; const char *p = path;
    if (!*p || s_eq(p, "/")) { emu_cwd = 0; return 1; }
    if (*p == '/') { cur = 0; while (*p == '/') p++; }
    while (*p) {
        char seg[EMU_NAME]; int i = 0;
        while (*p && *p != '/' && i < EMU_NAME - 1) seg[i++] = *p++;
        seg[i] = 0; while (*p == '/') p++;
        if (!i || (seg[0] == '.' && !seg[1])) continue;
        if (seg[0] == '.' && seg[1] == '.' && !seg[2]) {
            if (emu_nodes[cur].parent >= 0) cur = emu_nodes[cur].parent;
            continue;
        }
        int id = emu_find(cur, seg);
        if (id < 0 || !emu_nodes[id].is_dir) return 0;
        cur = (int16_t)id;
    }
    emu_cwd = cur; return 1;
}

static int emu_wipe_all(void) {
    if (!emu_nodes) return 0; int n = 0;
    for (int i = 1; i < EMU_MAX; i++) if (emu_nodes[i].used) { emu_nodes[i].used = 0; n++; }
    emu_cwd = 0; return n;
}

#endif
