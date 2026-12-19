#ifndef SASY_EXT_H
#define SASY_EXT_H

#include <stdint.h>
#include <stddef.h>
#include "hw.h"
#include "ahci.h"
#include "fat32.h"
#include "xhci.h"

#define EXT_MAX 8
enum { EXT_NONE=0, EXT_AHCI, EXT_USB, EXT_ATA };

typedef struct {
    int used, kind, dev_idx, is_fat16;
    char name[28];
    uint32_t part_lba, spc, rsvd, nfats, fatsz, root_clus, root_ents, root_lba, root_secs, data_lba, totclus;
    uint32_t cwd, p_clus[12];
    char p_names[12][32];
    int depth;
} ext_vol_t;

static ext_vol_t ext_vols[EXT_MAX];
static int ext_cnt = 0, ext_in_root = 0, ext_cur_vol = -1;
static uint8_t ext_sec[512];

/* ---- Legacy ATA/IDE PIO (0x1F0 / 0x170) ---- */
static inline uint16_t inw(uint16_t p) { uint16_t r; __asm__ volatile("inw %1, %0" : "=a"(r) : "Nd"(p)); return r; }
static int ata_wait(uint16_t io) { for (int i=0; i<80000; i++) { uint8_t s=inb(io+7); if(s==0xFF) return 0; if(!(s&0x80)) return 1; }
    return 0; }
static int ata_probe(uint16_t io, uint8_t drv) {
    outb(io+6, (uint8_t)(0xA0|(drv<<4))); for(int i=0;i<4;i++) (void)inb(io+7);
    uint8_t st=inb(io+7); if(!st||st==0xFF) return 0;
    outb(io+2,0); outb(io+3,0); outb(io+4,0); outb(io+5,0); outb(io+7,0xEC);
    if(!ata_wait(io)) return 0; st=inb(io+7); if(!st||(st&1)) return 0;
    for(int i=0;i<80000&&!(inb(io+7)&8);i++){} if(!(inb(io+7)&8)) return 0;
    for(int i=0;i<256;i++) (void)inw(io); return 1;
}
static int ata_rw(int dev, uint64_t lba, uint8_t *buf, int wr) {
    uint16_t io=(dev>>1)?0x170:0x1F0; uint8_t drv=(uint8_t)(dev&1);
    if(!ata_wait(io)) return 0;
    outb(io+6,(uint8_t)(0xE0|(drv<<4)|((lba>>24)&0x0F))); outb(io+2,1);
    outb(io+3,(uint8_t)lba); outb(io+4,(uint8_t)(lba>>8)); outb(io+5,(uint8_t)(lba>>16)); outb(io+7,wr?0x30:0x20);
    for(int i=0;i<80000&&!(inb(io+7)&8);i++) if(inb(io+7)&1) return 0;
    if(!(inb(io+7)&8)) return 0;
    if(wr){ for(int i=0;i<256;i++) outw(io,(uint16_t)buf[i*2]|((uint16_t)buf[i*2+1]<<8)); outb(io+7,0xE7); ata_wait(io); }
    else { for(int i=0;i<256;i++){ uint16_t w=inw(io); buf[i*2]=(uint8_t)w; buf[i*2+1]=(uint8_t)(w>>8); } }
    return 1;
}

static int ext_dev_rw(const ext_vol_t *v, uint64_t lba, uint8_t *buf, int wr) {
    if (v->kind == EXT_AHCI) return ahci_cmd(v->dev_idx, lba, buf, wr ? 0x35 : 0x25, wr, 1);
    if (v->kind == EXT_USB)  return usb_msc_rw(v->dev_idx, lba, buf, wr);
    if (v->kind == EXT_ATA)  return ata_rw(v->dev_idx, lba, buf, wr);
    return 0;
}

static uint32_t ext_fat_get(const ext_vol_t *v, uint32_t c) {
    uint32_t off = v->is_fat16 ? c * 2U : c * 4U;
    if (!ext_dev_rw(v, v->part_lba + v->rsvd + off / 512U, ext_sec, 0)) return 0x0FFFFFFFU;
    if (v->is_fat16) { uint16_t x = rd16(ext_sec + (off % 512U)); return x >= 0xFFF8U ? 0x0FFFFFFFU : x; }
    return rd32(ext_sec + (off % 512U)) & 0x0FFFFFFFU;
}
static int ext_fat_set(const ext_vol_t *v, uint32_t c, uint32_t val) {
    uint32_t off = v->is_fat16 ? c * 2U : c * 4U, rel = off / 512U, bo = off % 512U;
    for (uint32_t f = 0; f < v->nfats; f++) {
        uint64_t sec = (uint64_t)v->part_lba + v->rsvd + f * v->fatsz + rel;
        if (!ext_dev_rw(v, sec, ext_sec, 0)) return 0;
        if (v->is_fat16) wr16(ext_sec + bo, (uint16_t)val);
        else wr32(ext_sec + bo, (rd32(ext_sec + bo) & 0xF0000000U) | (val & 0x0FFFFFFFU));
        if (!ext_dev_rw(v, sec, ext_sec, 1)) return 0;
    }
    return 1;
}
static uint64_t ext_clus_lba(const ext_vol_t *v, uint32_t c) { return (uint64_t)v->data_lba + (uint64_t)(c - 2U) * v->spc; }
static uint32_t ext_alloc_clus(const ext_vol_t *v) {
    for (uint32_t c = 2; c < v->totclus + 2; c++) if (ext_fat_get(v, c) == 0U) {
        if (!ext_fat_set(v, c, 0x0FFFFFFFU)) return 0;
        uint8_t z[512]; memset(z, 0, 512); uint64_t base = ext_clus_lba(v, c);
        for (uint32_t s = 0; s < v->spc; s++) ext_dev_rw(v, base + s, z, 1);
        return c;
    }
    return 0;
}
static void ext_free_chain(const ext_vol_t *v, uint32_t c) { while (c >= 2 && c < 0x0FFFFFF8U) { uint32_t nx = ext_fat_get(v, c); ext_fat_set(v, c, 0); c = nx; } }

static void ext_iter_dir(const ext_vol_t *v, uint32_t dir, f32_iter_cb cb, void *ctx) {
    char lfn[140]; uint8_t lfn_cs = 0; int lfn_ok = 0; f32_slot_t cur_s[12]; int cur_ns = 0;
    uint32_t total_s = (v->is_fat16 && dir == 0) ? v->root_secs : v->spc;
    uint32_t c = dir;
    for (;;) {
        if (!(v->is_fat16 && dir == 0) && (c < 2 || c >= 0x0FFFFFF8U)) break;
        uint64_t base = (v->is_fat16 && dir == 0) ? v->root_lba : ext_clus_lba(v, c);
        for (uint32_t s = 0; s < total_s; s++) {
            uint8_t sec[512]; if (!ext_dev_rw(v, base + s, sec, 0)) return;
            for (uint32_t o = 0; o < 512; o += 32) {
                uint8_t *e = sec + o; if (e[0] == 0x00) return;
                if (e[0] == 0xE5) { lfn_ok = 0; cur_ns = 0; continue; }
                if (e[11] == 0x0F) {
                    if (e[0] & 0x40) { memset(lfn, 0, sizeof(lfn)); lfn_cs = e[13]; lfn_ok = 1; cur_ns = 0; }
                    if (lfn_ok && e[13] == lfn_cs && cur_ns < 11) { f32_lfn_put_part(lfn, e[0] & 0x1F, e); cur_s[cur_ns++] = (f32_slot_t){base + s, o}; }
                    continue;
                }
                if (e[11] & 0x08) { lfn_ok = 0; cur_ns = 0; continue; }
                f32_meta_t m; memset(&m, 0, sizeof(m)); memcpy(m.raw, e, 32);
                if (lfn_ok && lfn_cs == f32_lfn_csum(e)) { for (int i = 0; i < 95 && lfn[i]; i++) m.name[i] = lfn[i]; }
                else f32_from_83(e, m.name);
                for (int i = 0; i < cur_ns && i < 11; i++) m.slots[i] = cur_s[i];
                m.slots[cur_ns] = (f32_slot_t){base + s, o}; m.nslots = cur_ns + 1;
                lfn_ok = 0; cur_ns = 0; cb(&m, ctx);
            }
        }
        if (v->is_fat16 && dir == 0) break;
        c = ext_fat_get(v, c);
    }
}

static int ext_find(const ext_vol_t *v, uint32_t dir, const char *name, f32_meta_t *out) {
    f32_find_ctx_t ctx; memset(&ctx, 0, sizeof(ctx)); ctx.target = name; ext_iter_dir(v, dir, f32_find_cb, &ctx);
    if (ctx.found && out) *out = ctx.res; return ctx.found;
}
static uint8_t *ext_read_alloc(const ext_vol_t *v, uint32_t clus, uint32_t size, uint32_t *out_len) {
    if (size > 4U * 1024U * 1024U) size = 4U * 1024U * 1024U;
    uint8_t *buf = (uint8_t *)kmalloc(size + 1); if (!buf) return NULL;
    uint32_t got = 0, c = clus;
    while (got < size && c >= 2 && c < 0x0FFFFFF8U) {
        uint64_t base = ext_clus_lba(v, c);
        for (uint32_t s = 0; s < v->spc && got < size; s++) {
            if (!ext_dev_rw(v, base + s, ext_sec, 0)) { buf[got] = 0; if (out_len) *out_len = got; return buf; }
            uint32_t cp = size - got; if (cp > 512) cp = 512; memcpy(buf + got, ext_sec, cp); got += cp;
        } c = ext_fat_get(v, c);
    }
    buf[got] = 0; if (out_len) *out_len = got; return buf;
}

static int ext_alloc_slots(const ext_vol_t *v, uint32_t dir, int need, f32_slot_t *out) {
    int run = 0;
    if (v->is_fat16 && dir == 0) {
        for (uint32_t s = 0; s < v->root_secs; s++) {
            if (!ext_dev_rw(v, v->root_lba + s, ext_sec, 0)) return 0;
            for (uint32_t o = 0; o < 512; o += 32) {
                if (ext_sec[o] == 0x00 || ext_sec[o] == 0xE5) { out[run++] = (f32_slot_t){v->root_lba + s, o}; if (run == need) return 1; } else run = 0;
            }
        }
    return 0;
    }
    uint32_t c = dir;
    while (c >= 2 && c < 0x0FFFFFF8U) {
        uint64_t base = ext_clus_lba(v, c);
        for (uint32_t s = 0; s < v->spc; s++) {
            if (!ext_dev_rw(v, base + s, ext_sec, 0)) return 0;
            for (uint32_t o = 0; o < 512; o += 32) {
                if (ext_sec[o] == 0x00 || ext_sec[o] == 0xE5) { out[run++] = (f32_slot_t){base + s, o}; if (run == need) return 1; } else run = 0;
            }
        }
        uint32_t nx = ext_fat_get(v, c);
        if (nx >= 0x0FFFFFF8U) { uint32_t nc = ext_alloc_clus(v); if (!nc) return 0; ext_fat_set(v, c, nc); c = nc; } else c = nx;
    }
    return 0;
}

static int ext_create_entry(const ext_vol_t *v, uint32_t dir, const char *name, uint8_t attr, uint32_t clus, uint32_t size) {
    size_t len = f32_slen(name); if (!len || len > 90) return 0;
    uint8_t sfn[11]; int need_lfn = !f32_is_plain_83(name);
    if (!need_lfn) f32_make_sfn(name, sfn, 0);
    else {
        int ok = 0; for (int t = 1; t <= 99; t++) { f32_make_sfn(name, sfn, t); char sn[16]; f32_from_83(sfn, sn); if (!ext_find(v, dir, sn, NULL)) { ok = 1; break; } }
        if (!ok) return 0;
    }
    int n_lfn = need_lfn ? (int)((len + 12) / 13) : 0; f32_slot_t slots[12];
    if (!ext_alloc_slots(v, dir, n_lfn + 1, slots)) return 0;
    uint8_t csum = f32_lfn_csum(sfn);
    static const uint8_t offs[13] = {1,3,5,7,9,14,16,18,20,22,24,28,30};
    for (int i = 0; i < n_lfn; i++) {
        int seq = n_lfn - i, base = (seq - 1) * 13; uint8_t e[32]; memset(e, 0xFF, 32);
        e[0] = (uint8_t)(seq | (i == 0 ? 0x40 : 0)); e[11] = 0x0F; e[12] = 0; e[13] = csum; e[26] = 0; e[27] = 0;
        for (int k = 0; k < 13; k++) { size_t idx = (size_t)(base + k); if (idx < len) { e[offs[k]] = (uint8_t)name[idx]; e[offs[k]+1] = 0; } else if (idx == len) { e[offs[k]] = 0; e[offs[k]+1] = 0; } }
        if (!ext_dev_rw(v, slots[i].lba, ext_sec, 0)) return 0;
        memcpy(ext_sec + slots[i].off, e, 32);
        if (!ext_dev_rw(v, slots[i].lba, ext_sec, 1)) return 0;
    }
    uint8_t ent[32]; memset(ent, 0, 32); memcpy(ent, sfn, 11); ent[11] = attr;
    wr16(ent + 20, (uint16_t)(clus >> 16)); wr16(ent + 26, (uint16_t)clus); wr32(ent + 28, size);
    if (!ext_dev_rw(v, slots[n_lfn].lba, ext_sec, 0)) return 0;
    memcpy(ext_sec + slots[n_lfn].off, ent, 32);
    return ext_dev_rw(v, slots[n_lfn].lba, ext_sec, 1);
}

static int ext_write_file(const ext_vol_t *v, const char *name, const uint8_t *data, uint32_t len, int append) {
    f32_meta_t m; int ex = ext_find(v, v->cwd, name, &m);
    if (ex && (m.raw[11] & 0x10)) return 0;
    uint32_t old_c = ex ? f32_entry_clus(m.raw) : 0, old_sz = ex ? rd32(m.raw + 28) : 0;
    uint8_t *full = (uint8_t *)data; uint32_t total = len;
    if (append && ex && old_sz > 0) {
        uint32_t og = 0; uint8_t *ob = ext_read_alloc(v, old_c, old_sz, &og); if (!ob) return 0;
        full = (uint8_t *)kmalloc(og + len + 1); if (!full) { kfree(ob); return 0; }
        memcpy(full, ob, og); memcpy(full + og, data, len); total = og + len; kfree(ob);
    }
    if (ex && old_c >= 2) ext_free_chain(v, old_c);
    uint32_t fc = 0, pc = 0, off = 0;
    while (off < total) {
        uint32_t nc = ext_alloc_clus(v); if (!nc) { if (full != data) kfree(full); return 0; }
        if (!fc) fc = nc; else ext_fat_set(v, pc, nc);
        uint64_t base = ext_clus_lba(v, nc);
        for (uint32_t s = 0; s < v->spc && off < total; s++) {
            memset(ext_sec, 0, 512); uint32_t cp = total - off; if (cp > 512) cp = 512; memcpy(ext_sec, full + off, cp);
            if (!ext_dev_rw(v, base + s, ext_sec, 1)) { if (full != data) kfree(full); return 0; } off += cp;
        } pc = nc;
    }
    if (full != data) kfree(full);
    if (ex) {
        f32_slot_t sf = m.slots[m.nslots - 1]; if (!ext_dev_rw(v, sf.lba, ext_sec, 0)) return 0;
        wr16(ext_sec + sf.off + 20, (uint16_t)(fc >> 16)); wr16(ext_sec + sf.off + 26, (uint16_t)fc); wr32(ext_sec + sf.off + 28, total);
        return ext_dev_rw(v, sf.lba, ext_sec, 1);
    }
    return ext_create_entry(v, v->cwd, name, 0x20, fc, total);
}

static int ext_rm_meta(const ext_vol_t *v, const f32_meta_t *m) {
    uint32_t ec = f32_entry_clus(m->raw); if (ec >= 2) ext_free_chain(v, ec);
    for (int i = 0; i < m->nslots; i++) {
        if (!ext_dev_rw(v, m->slots[i].lba, ext_sec, 0)) return 0;
        ext_sec[m->slots[i].off] = 0xE5;
        if (!ext_dev_rw(v, m->slots[i].lba, ext_sec, 1)) return 0;
    } return 1;
}

static void ext_make_unique_name(char dst[28], const char *raw, const char *fallback, int idx) {
    char tmp[28]; int p = 0;
    for (int i = 0; raw[i] && p < 22; i++) { char c = raw[i]; if (c != ' ' && c != '/' && c != '\\') tmp[p++] = c; }
    tmp[p] = 0;
    if (!p) { s_copy(tmp, fallback, 24); char b[8]; u64_str((uint64_t)idx, b); s_cat(tmp, b, 24); }
    s_copy(dst, tmp, 28);
    for (int n = 2; n < 20; n++) {
        int dup = 0; for (int i = 0; i < ext_cnt; i++) if (f32_cieq(ext_vols[i].name, dst)) { dup = 1; break; }
        if (!dup) break;
        char b[8]; u64_str((uint64_t)n, b); s_copy(dst, tmp, 24); s_cat(dst, "_", 28); s_cat(dst, b, 28);
    }
}

static int ext_try_mount_lba(int kind, int dev_idx, const char *fallback, uint32_t lba) {
    if (ext_cnt >= EXT_MAX) return 0;
    ext_vol_t v; memset(&v, 0, sizeof(v)); v.kind = kind; v.dev_idx = dev_idx;
    if (!ext_dev_rw(&v, lba, ext_sec, 0) || ext_sec[510] != 0x55 || ext_sec[511] != 0xAA) return 0;
    uint16_t bps = rd16(ext_sec + 11), rsvd = rd16(ext_sec + 14), f16 = rd16(ext_sec + 22), rents = rd16(ext_sec + 17);
    uint8_t spc = ext_sec[13], nf = ext_sec[16];
    uint32_t f32 = rd32(ext_sec + 36), tot = rd32(ext_sec + 32); if (!tot) tot = rd16(ext_sec + 19);
    if (bps != 512 || !spc || !nf) return 0;
    int is_16 = (f16 != 0 && rents != 0);
    uint32_t fsz = is_16 ? f16 : f32;
    if (!fsz || tot <= rsvd + nf * fsz) return 0;

    v.used = 1; v.is_fat16 = is_16; v.part_lba = lba; v.spc = spc; v.rsvd = rsvd; v.nfats = nf; v.fatsz = fsz;
    if (is_16) {
        v.root_ents = rents; v.root_secs = (rents * 32U + 511U) / 512U;
        v.root_lba = lba + rsvd + nf * fsz; v.data_lba = v.root_lba + v.root_secs;
        v.root_clus = 0; v.cwd = 0;
    } else {
        v.root_clus = rd32(ext_sec + 44); if (v.root_clus < 2) return 0;
        v.data_lba = lba + rsvd + nf * fsz; v.cwd = v.root_clus;
    }
    v.totclus = (tot - (v.data_lba - lba)) / spc;
    char lbl[12]; int loff = is_16 ? 43 : 71;
    for (int i = 0; i < 11; i++) lbl[i] = (char)ext_sec[loff + i]; lbl[11] = 0;
    for (int i = 10; i >= 0 && lbl[i] == ' '; i--) lbl[i] = 0;
    if (s_eq(lbl, "NO NAME") || s_eq(lbl, "NO_NAME")) lbl[0] = 0;
    if (!lbl[0] && kind == EXT_USB && usb_msc_devs[dev_idx].product[0]) ext_make_unique_name(v.name, usb_msc_devs[dev_idx].product, fallback, ext_cnt);
    else ext_make_unique_name(v.name, lbl, fallback, ext_cnt);

    ext_vols[ext_cnt++] = v;
    return 1;
}

static void ext_scan_device(int kind, int dev_idx, const char *fallback) {
    if (ext_try_mount_lba(kind, dev_idx, fallback, 0)) return;
    ext_vol_t tmp; memset(&tmp, 0, sizeof(tmp)); tmp.kind = kind; tmp.dev_idx = dev_idx;
    if (ext_dev_rw(&tmp, 0, ext_sec, 0) && ext_sec[510] == 0x55 && ext_sec[511] == 0xAA) {
        uint8_t mbr[512]; memcpy(mbr, ext_sec, 512);
        for (int p = 0; p < 4; p++) {
            uint8_t *e = mbr + 446 + p * 16; uint8_t pt = e[4];
            if (pt == 0x04 || pt == 0x06 || pt == 0x0B || pt == 0x0C || pt == 0x0E) ext_try_mount_lba(kind, dev_idx, fallback, rd32(e + 8));
        }
    }
}

static void ext_init(int sys_ahci_port) {
    memset(ext_vols, 0, sizeof(ext_vols)); ext_cnt = 0; ext_in_root = 0; ext_cur_vol = -1;
    for (int i = 0; i < usb_msc_cnt; i++) ext_scan_device(EXT_USB, i, "usb");
    for (int i = 0; i < ahci_port_count; i++) if (ahci_ports[i] != sys_ahci_port) ext_scan_device(EXT_AHCI, ahci_ports[i], "sata");
    for (int d = 0; d < 4; d++) if (ata_probe((d >> 1) ? 0x170 : 0x1F0, (uint8_t)(d & 1))) ext_scan_device(EXT_ATA, d, "ata");
}

static int ext_active(void) { return ext_in_root || ext_cur_vol >= 0; }
static void ext_path_str(char *out, size_t max) {
    s_copy(out, "/ext", max);
    if (ext_cur_vol >= 0) {
        s_cat(out, "/", max); s_cat(out, ext_vols[ext_cur_vol].name, max);
        for (int i = 0; i < ext_vols[ext_cur_vol].depth; i++) { s_cat(out, "/", max); s_cat(out, ext_vols[ext_cur_vol].p_names[i], max); }
    }
}

static int ext_cd(const char *path) {
    if (!path || !*path) { ext_in_root = 0; ext_cur_vol = -1; return 0; }
    if (s_eq(path, "/ext") || s_eq(path, "/ext/")) { ext_in_root = 1; ext_cur_vol = -1; return 1; }
    const char *p = path;
    if (s_starts(p, "/ext/")) { ext_in_root = 1; ext_cur_vol = -1; p += 5; }
    while (*p) {
        char seg[32]; int i = 0; while (*p && *p != '/' && i < 31) seg[i++] = *p++; seg[i] = 0; while (*p == '/') p++;
        if (!i || (seg[0] == '.' && !seg[1])) continue;
        if (seg[0] == '.' && seg[1] == '.' && !seg[2]) {
            if (ext_cur_vol < 0) { ext_in_root = 0; return 2; } /* back to real / */
            ext_vol_t *v = &ext_vols[ext_cur_vol];
            if (v->depth > 0) { v->depth--; v->cwd = v->depth ? v->p_clus[v->depth - 1] : v->root_clus; }
            else { ext_cur_vol = -1; ext_in_root = 1; }
            continue;
        }
        if (ext_cur_vol < 0) {
            int f = -1; for (int k = 0; k < ext_cnt; k++) if (f32_cieq(ext_vols[k].name, seg)) { f = k; break; }
            if (f < 0) return 0;
            ext_cur_vol = f; ext_in_root = 0; ext_vols[f].cwd = ext_vols[f].root_clus; ext_vols[f].depth = 0;
        } else {
            ext_vol_t *v = &ext_vols[ext_cur_vol]; f32_meta_t m;
            if (!ext_find(v, v->cwd, seg, &m) || !(m.raw[11] & 0x10)) return 0;
            uint32_t nc = f32_entry_clus(m.raw); if (nc < 2) nc = v->root_clus;
            v->cwd = nc; if (v->depth < 12) { v->p_clus[v->depth] = nc; s_copy(v->p_names[v->depth], m.name, 32); v->depth++; }
        }
    }
    return 1;
}

#endif
