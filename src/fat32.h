#ifndef SASY_FAT32_H
#define SASY_FAT32_H

#include <stdint.h>
#include <stddef.h>
#include "ahci.h"
#include "mem.h"

static uint16_t rd16(const uint8_t *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static char f32_up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
static int f32_cieq(const char *a, const char *b) { while (*a && *b) { if (f32_up(*a) != f32_up(*b)) return 0; a++; b++; } return *a == *b; }
static size_t f32_slen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }

static int f32_mounted = 0;
static uint32_t f32_part = 0, f32_spc = 1, f32_rsvd = 0, f32_nfats = 2, f32_fatsz = 0;
static uint32_t f32_root = 2, f32_data = 0, f32_totsec = 0, f32_totclus = 0, f32_fsinfo = 0;
static uint32_t f32_free_cnt = 0xFFFFFFFFU, f32_next_clus = 2, f32_cwd = 2;
static char f32_label[12];
static uint32_t f32_path_clus[16];
static char f32_path_names[16][48];
static int f32_depth = 0;
static uint8_t f32_sec[512];

static uint64_t f32_clus_lba(uint32_t c) { return (uint64_t)f32_data + (uint64_t)(c - 2U) * f32_spc; }
static uint32_t f32_entry_clus(const uint8_t e[32]) { return ((uint32_t)rd16(e + 20) << 16) | rd16(e + 26); }

static uint8_t f32_lfn_csum(const uint8_t sfn[11]) {
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++) sum = (uint8_t)(((sum & 1U) ? 0x80U : 0U) + (sum >> 1) + sfn[i]);
    return sum;
}

static void f32_sync_fsinfo(void) {
    if (!f32_fsinfo || !ahci_read(f32_part + f32_fsinfo, f32_sec)) return;
    if (rd32(f32_sec) == 0x41615252U && rd32(f32_sec + 484) == 0x61417272U) {
        wr32(f32_sec + 488, f32_free_cnt);
        wr32(f32_sec + 492, f32_next_clus);
        ahci_write(f32_part + f32_fsinfo, f32_sec);
    }
}

static uint32_t f32_fat_get(uint32_t c) {
    uint32_t off = c * 4U;
    if (!ahci_read(f32_part + f32_rsvd + off / 512U, f32_sec)) return 0x0FFFFFFFU;
    return rd32(f32_sec + (off % 512U)) & 0x0FFFFFFFU;
}

static int f32_fat_set(uint32_t c, uint32_t val) {
    uint32_t off = c * 4U, rel = off / 512U, bo = off % 512U;
    val &= 0x0FFFFFFFU;
    for (uint32_t f = 0; f < f32_nfats; f++) {
        uint32_t sec = f32_part + f32_rsvd + f * f32_fatsz + rel;
        if (!ahci_read(sec, f32_sec)) return 0;
        wr32(f32_sec + bo, (rd32(f32_sec + bo) & 0xF0000000U) | val);
        if (!ahci_write(sec, f32_sec)) return 0;
    }
    return 1;
}

static uint32_t f32_alloc_clus(void) {
    uint32_t start = (f32_next_clus >= 2 && f32_next_clus < f32_totclus + 2) ? f32_next_clus : 2;
    for (uint32_t pass = 0; pass < 2; pass++) {
        uint32_t a = pass ? 2 : start, b = pass ? start : f32_totclus + 2;
        for (uint32_t c = a; c < b; c++) {
            if (f32_fat_get(c) == 0U) {
                if (!f32_fat_set(c, 0x0FFFFFFFU)) return 0;
                uint8_t z[512]; memset(z, 0, 512);
                uint64_t base = f32_clus_lba(c);
                for (uint32_t s = 0; s < f32_spc; s++) ahci_write(base + s, z);
                f32_next_clus = c + 1;
                if (f32_free_cnt != 0xFFFFFFFFU && f32_free_cnt > 0) f32_free_cnt--;
                return c;
            }
        }
    }
    return 0;
}

static void f32_free_chain(uint32_t c) {
    while (c >= 2 && c < 0x0FFFFFF8U) {
        uint32_t nx = f32_fat_get(c);
        f32_fat_set(c, 0);
        if (f32_free_cnt != 0xFFFFFFFFU) f32_free_cnt++;
        if (c < f32_next_clus) f32_next_clus = c;
        c = nx;
    }
}

static void f32_from_83(const uint8_t in[11], char out[16]) {
    int p = 0, last = 7, elast = 10;
    while (last >= 0 && in[last] == ' ') last--;
    for (int i = 0; i <= last; i++) out[p++] = (char)in[i];
    while (elast >= 8 && in[elast] == ' ') elast--;
    if (elast >= 8) { out[p++] = '.'; for (int i = 8; i <= elast; i++) out[p++] = (char)in[i]; }
    out[p] = 0;
}

static int f32_is_plain_83(const char *name) {
    int len = (int)f32_slen(name), dot = -1;
    if (len == 0 || len > 12) return 0;
    for (int i = 0; i < len; i++) {
        char c = name[i];
        if (c == '.') { if (dot >= 0) return 0; dot = i; continue; }
        if (c == ' ' || (c >= 'a' && c <= 'z')) return 0;
    }
    int nl = dot >= 0 ? dot : len, el = dot >= 0 ? len - dot - 1 : 0;
    return nl >= 1 && nl <= 8 && el <= 3;
}

static void f32_make_sfn(const char *name, uint8_t out[11], int tilde_num) {
    memset(out, ' ', 11);
    const char *dot = NULL;
    for (const char *p = name; *p; p++) if (*p == '.') dot = p;
    int j = 0;
    for (const char *p = name; *p && p != dot && j < 8; p++) {
        char c = f32_up(*p);
        if (c == ' ' || c == '.') continue;
        out[j++] = (uint8_t)c;
    }
    if (tilde_num > 0) {
        if (tilde_num < 10) { if (j > 6) j = 6; out[j++] = '~'; out[j++] = (uint8_t)('0' + tilde_num); }
        else { if (j > 5) j = 5; out[j++] = '~'; out[j++] = (uint8_t)('0' + tilde_num / 10); out[j++] = (uint8_t)('0' + tilde_num % 10); }
    }
    if (dot) {
        j = 8;
        for (const char *p = dot + 1; *p && j < 11; p++) {
            char c = f32_up(*p); if (c != ' ') out[j++] = (uint8_t)c;
        }
    }
}

typedef struct { uint64_t lba; uint32_t off; } f32_slot_t;
typedef struct {
    char name[96];
    uint8_t raw[32];
    f32_slot_t slots[12];
    int nslots;
} f32_meta_t;

static void f32_lfn_put_part(char buf[140], int seq, const uint8_t e[32]) {
    static const uint8_t offs[13] = {1,3,5,7,9,14,16,18,20,22,24,28,30};
    int base = (seq - 1) * 13;
    if (base < 0 || base + 13 >= 140) return;
    for (int i = 0; i < 13; i++) {
        uint8_t lo = e[offs[i]], hi = e[offs[i] + 1];
        if (lo == 0 && hi == 0) { buf[base + i] = 0; return; }
        buf[base + i] = (hi == 0) ? (char)lo : '?';
    }
}

typedef void (*f32_iter_cb)(const f32_meta_t *m, void *ctx);

static void f32_iter_dir(uint32_t dir, f32_iter_cb cb, void *ctx) {
    uint32_t c = dir;
    char lfn[140]; uint8_t lfn_cs = 0; int lfn_ok = 0;
    f32_slot_t cur_slots[12]; int cur_ns = 0;
    while (c >= 2 && c < 0x0FFFFFF8U) {
        uint64_t base = f32_clus_lba(c);
        for (uint32_t s = 0; s < f32_spc; s++) {
            uint8_t sec[512];
            if (!ahci_read(base + s, sec)) return;
            for (uint32_t o = 0; o < 512; o += 32) {
                uint8_t *e = sec + o;
                if (e[0] == 0x00) return;
                if (e[0] == 0xE5) { lfn_ok = 0; cur_ns = 0; continue; }
                if (e[11] == 0x0F) {
                    if (e[0] & 0x40) { memset(lfn, 0, sizeof(lfn)); lfn_cs = e[13]; lfn_ok = 1; cur_ns = 0; }
                    if (lfn_ok && e[13] == lfn_cs && cur_ns < 11) {
                        f32_lfn_put_part(lfn, e[0] & 0x1F, e);
                        cur_slots[cur_ns].lba = base + s; cur_slots[cur_ns].off = o; cur_ns++;
                    }
                    continue;
                }
                if (e[11] & 0x08) { lfn_ok = 0; cur_ns = 0; continue; }
                f32_meta_t m; memset(&m, 0, sizeof(m));
                memcpy(m.raw, e, 32);
                if (lfn_ok && lfn_cs == f32_lfn_csum(e)) {
                    for (int i = 0; i < 95 && lfn[i]; i++) m.name[i] = lfn[i];
                } else {
                    f32_from_83(e, m.name);
                }
                for (int i = 0; i < cur_ns && i < 11; i++) m.slots[i] = cur_slots[i];
                m.slots[cur_ns].lba = base + s; m.slots[cur_ns].off = o; m.nslots = cur_ns + 1;
                lfn_ok = 0; cur_ns = 0;
                cb(&m, ctx);
            }
        }
        c = f32_fat_get(c);
    }
}

typedef struct { const char *target; int found; f32_meta_t res; } f32_find_ctx_t;
static void f32_find_cb(const f32_meta_t *m, void *v) {
    f32_find_ctx_t *ctx = (f32_find_ctx_t *)v;
    if (!ctx->found && f32_cieq(m->name, ctx->target)) { ctx->found = 1; ctx->res = *m; }
}
static int f32_find(uint32_t dir, const char *name, f32_meta_t *out) {
    f32_find_ctx_t ctx; ctx.target = name; ctx.found = 0;
    f32_iter_dir(dir, f32_find_cb, &ctx);
    if (ctx.found && out) *out = ctx.res;
    return ctx.found;
}

static int f32_alloc_slots(uint32_t dir, int need, f32_slot_t *out_slots) {
    uint32_t c = dir; int run = 0;
    while (c >= 2 && c < 0x0FFFFFF8U) {
        uint64_t base = f32_clus_lba(c);
        for (uint32_t s = 0; s < f32_spc; s++) {
            if (!ahci_read(base + s, f32_sec)) return 0;
            for (uint32_t o = 0; o < 512; o += 32) {
                if (f32_sec[o] == 0x00 || f32_sec[o] == 0xE5) {
                    out_slots[run].lba = base + s; out_slots[run].off = o;
                    if (++run == need) return 1;
                } else run = 0;
            }
        }
        uint32_t nx = f32_fat_get(c);
        if (nx >= 0x0FFFFFF8U) {
            uint32_t nc = f32_alloc_clus();
            if (!nc) return 0;
            f32_fat_set(c, nc);
            c = nc;
        } else c = nx;
    }
    return 0;
}

static int f32_create_entry_lfn(uint32_t dir, const char *name, uint8_t attr, uint32_t clus, uint32_t size) {
    size_t len = f32_slen(name);
    if (len == 0 || len > 90) return 0;
    uint8_t sfn[11];
    int need_lfn = !f32_is_plain_83(name);
    if (!need_lfn) f32_make_sfn(name, sfn, 0);
    else {
        int ok = 0;
        for (int t = 1; t <= 99; t++) {
            f32_make_sfn(name, sfn, t);
            char snm[16]; f32_from_83(sfn, snm);
            if (!f32_find(dir, snm, NULL)) { ok = 1; break; }
        }
        if (!ok) return 0;
    }
    int n_lfn = need_lfn ? (int)((len + 12) / 13) : 0;
    f32_slot_t slots[12];
    if (!f32_alloc_slots(dir, n_lfn + 1, slots)) return 0;

    uint8_t csum = f32_lfn_csum(sfn);
    static const uint8_t offs[13] = {1,3,5,7,9,14,16,18,20,22,24,28,30};
    for (int i = 0; i < n_lfn; i++) {
        int seq = n_lfn - i; /* written in reverse order on disk */
        uint8_t e[32]; memset(e, 0xFF, 32);
        e[0] = (uint8_t)(seq | (i == 0 ? 0x40 : 0));
        e[11] = 0x0F; e[12] = 0; e[13] = csum; e[26] = 0; e[27] = 0;
        int base = (seq - 1) * 13;
        for (int k = 0; k < 13; k++) {
            size_t idx = (size_t)(base + k);
            if (idx < len) { e[offs[k]] = (uint8_t)name[idx]; e[offs[k] + 1] = 0; }
            else if (idx == len) { e[offs[k]] = 0; e[offs[k] + 1] = 0; }
        }
        if (!ahci_read(slots[i].lba, f32_sec)) return 0;
        memcpy(f32_sec + slots[i].off, e, 32);
        if (!ahci_write(slots[i].lba, f32_sec)) return 0;
    }

    uint8_t ent[32]; memset(ent, 0, 32);
    memcpy(ent, sfn, 11); ent[11] = attr;
    wr16(ent + 20, (uint16_t)(clus >> 16)); wr16(ent + 26, (uint16_t)clus); wr32(ent + 28, size);
    if (!ahci_read(slots[n_lfn].lba, f32_sec)) return 0;
    memcpy(f32_sec + slots[n_lfn].off, ent, 32);
    if (!ahci_write(slots[n_lfn].lba, f32_sec)) return 0;
    f32_sync_fsinfo();
    return 1;
}

static int f32_rm_meta(const f32_meta_t *m) {
    uint32_t ec = f32_entry_clus(m->raw);
    if (ec >= 2) f32_free_chain(ec);
    for (int i = 0; i < m->nslots; i++) {
        if (!ahci_read(m->slots[i].lba, f32_sec)) return 0;
        f32_sec[m->slots[i].off] = 0xE5;
        if (!ahci_write(m->slots[i].lba, f32_sec)) return 0;
    }
    f32_sync_fsinfo();
    return 1;
}

static void f32_empty_cb(const f32_meta_t *m, void *v) {
    if (m->name[0] == '.' && (m->name[1] == 0 || (m->name[1] == '.' && m->name[2] == 0))) return;
    *(int *)v = 0;
}
static int f32_dir_empty(uint32_t dir) { int em = 1; f32_iter_dir(dir, f32_empty_cb, &em); return em; }

/* Streaming dynamic read via kernel heap (no 4KB/8KB fixed limit!) */
static uint8_t *f32_read_alloc(uint32_t start_c, uint32_t size, uint32_t *out_len) {
    if (size > 4U * 1024U * 1024U) size = 4U * 1024U * 1024U;
    uint8_t *buf = (uint8_t *)kmalloc(size + 1);
    if (!buf) return NULL;
    uint32_t got = 0, c = start_c;
    while (got < size && c >= 2 && c < 0x0FFFFFF8U) {
        uint64_t base = f32_clus_lba(c);
        for (uint32_t s = 0; s < f32_spc && got < size; s++) {
            if (!ahci_read(base + s, f32_sec)) { buf[got] = 0; if (out_len) *out_len = got; return buf; }
            uint32_t cp = size - got; if (cp > 512) cp = 512;
            memcpy(buf + got, f32_sec, cp); got += cp;
        }
        c = f32_fat_get(c);
    }
    buf[got] = 0; if (out_len) *out_len = got;
    return buf;
}

static int f32_write_stream(const char *name, const uint8_t *data, uint32_t len, int append) {
    f32_meta_t m; int ex = f32_find(f32_cwd, name, &m);
    if (ex && (m.raw[11] & 0x10)) return 0;
    uint32_t old_c = ex ? f32_entry_clus(m.raw) : 0;
    uint32_t old_sz = ex ? rd32(m.raw + 28) : 0;

    uint8_t *full = NULL; uint32_t total = len;
    if (append && ex && old_sz > 0) {
        uint32_t ogot = 0;
        uint8_t *ob = f32_read_alloc(old_c, old_sz, &ogot);
        if (!ob) return 0;
        full = (uint8_t *)kmalloc(ogot + len + 1);
        if (!full) { kfree(ob); return 0; }
        memcpy(full, ob, ogot); memcpy(full + ogot, data, len);
        total = ogot + len; kfree(ob);
    } else {
        full = (uint8_t *)data;
    }

    if (ex && old_c >= 2) f32_free_chain(old_c);
    uint32_t first_c = 0, prev_c = 0, off = 0;
    while (off < total) {
        uint32_t nc = f32_alloc_clus();
        if (!nc) { if (full != data) kfree(full); return 0; }
        if (!first_c) first_c = nc; else f32_fat_set(prev_c, nc);
        uint64_t base = f32_clus_lba(nc);
        for (uint32_t s = 0; s < f32_spc && off < total; s++) {
            memset(f32_sec, 0, 512);
            uint32_t cp = total - off; if (cp > 512) cp = 512;
            memcpy(f32_sec, full + off, cp);
            if (!ahci_write(base + s, f32_sec)) { if (full != data) kfree(full); return 0; }
            off += cp;
        }
        prev_c = nc;
    }
    if (full != data) kfree(full);

    if (ex) {
        f32_slot_t sf = m.slots[m.nslots - 1];
        if (!ahci_read(sf.lba, f32_sec)) return 0;
        wr16(f32_sec + sf.off + 20, (uint16_t)(first_c >> 16));
        wr16(f32_sec + sf.off + 26, (uint16_t)first_c);
        wr32(f32_sec + sf.off + 28, total);
        if (!ahci_write(sf.lba, f32_sec)) return 0;
        f32_sync_fsinfo();
        return 1;
    }
    return f32_create_entry_lfn(f32_cwd, name, 0x20, first_c, total);
}

static int f32_try_bpb(uint32_t lba) {
    if (!ahci_read(lba, f32_sec) || f32_sec[510] != 0x55 || f32_sec[511] != 0xAA) return 0;
    uint16_t bps = rd16(f32_sec + 11), rsvd = rd16(f32_sec + 14), f16 = rd16(f32_sec + 22);
    uint8_t spc = f32_sec[13], nf = f32_sec[16];
    uint32_t f32 = rd32(f32_sec + 36), root = rd32(f32_sec + 44), tot = rd32(f32_sec + 32);
    if (!tot) tot = rd16(f32_sec + 19);
    if (bps != 512 || !spc || !nf || f16 || !f32 || root < 2 || tot <= rsvd + nf * f32) return 0;
    f32_part = lba; f32_spc = spc; f32_rsvd = rsvd; f32_nfats = nf; f32_fatsz = f32;
    f32_root = root; f32_totsec = tot; f32_fsinfo = rd16(f32_sec + 48);
    f32_data = f32_part + f32_rsvd + f32_nfats * f32_fatsz;
    f32_totclus = (f32_totsec - (f32_rsvd + f32_nfats * f32_fatsz)) / f32_spc;
    for (int i = 0; i < 11; i++) f32_label[i] = (char)f32_sec[71 + i];
    f32_label[11] = 0; for (int i = 10; i >= 0 && f32_label[i] == ' '; i--) f32_label[i] = 0;
    if (f32_fsinfo && ahci_read(f32_part + f32_fsinfo, f32_sec) && rd32(f32_sec) == 0x41615252U) {
        f32_free_cnt = rd32(f32_sec + 488);
        uint32_t nf_c = rd32(f32_sec + 492);
        if (nf_c >= 2 && nf_c < f32_totclus + 2) f32_next_clus = nf_c;
    }
    f32_cwd = f32_root; f32_depth = 0; f32_mounted = 1;
    return 1;
}

static int f32_mount_any(void) {
    f32_mounted = 0;
    for (int i = 0; i < ahci_port_count; i++) {
        ahci_active_port = ahci_ports[i];
        if (f32_try_bpb(0)) return 1;
        if (ahci_read(0, f32_sec) && f32_sec[510] == 0x55 && f32_sec[511] == 0xAA) {
            uint8_t mbr[512]; memcpy(mbr, f32_sec, 512);
            for (int p = 0; p < 4; p++) {
                uint8_t *e = mbr + 446 + p * 16;
                if ((e[4] == 0x0B || e[4] == 0x0C) && f32_try_bpb(rd32(e + 8))) return 1;
            }
        }
    }
    return 0;
}

static uint32_t f32_free_clusters(void) {
    if (f32_free_cnt != 0xFFFFFFFFU) return f32_free_cnt;
    uint32_t n = 0;
    for (uint32_t c = 2; c < f32_totclus + 2; c++) if (f32_fat_get(c) == 0U) n++;
    f32_free_cnt = n; f32_sync_fsinfo();
    return n;
}

#endif
