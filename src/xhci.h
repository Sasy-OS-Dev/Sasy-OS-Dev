#ifndef SASY_XHCI_H
#define SASY_XHCI_H

#include <stdint.h>
#include <stddef.h>
#include "hw.h"
#include "ahci.h"

typedef struct __attribute__((packed)) { uint64_t param; uint32_t status, ctrl; } xhci_trb_t;
typedef struct __attribute__((packed)) { uint64_t base; uint32_t size, rsv; } xhci_erst_t;

typedef struct {
    int used;
    uint8_t slot, port, speed, ep_dci, iface, proto;
    uint16_t vid, pid, max_pkt;
    xhci_trb_t *ep0_ring, *intr_ring;
    uint32_t ep0_idx, ep0_cyc, intr_idx, intr_cyc;
    uint8_t *out_ctx, *rep_buf, prev_keys[6];
} xhci_hid_t;

typedef struct {
    int used;
    uint8_t slot, port, speed, dci_in, dci_out;
    uint16_t vid, pid, mp_in, mp_out;
    uint32_t block_size;
    uint64_t total_sectors;
    char product[20];
    xhci_trb_t *ep0_ring, *in_ring, *out_ring;
    uint32_t ep0_idx, ep0_cyc, in_idx, in_cyc, out_idx, out_cyc;
    uint8_t *out_ctx, *io_buf;
} usb_msc_t;

static uint8_t *xhci_dma = NULL; /* 32 pages = 128 KB */
static volatile uint8_t *xhci_cap = NULL, *xhci_op = NULL, *xhci_rt = NULL;
static volatile uint32_t *xhci_db = NULL;
static uint64_t *xhci_dcbaa = NULL;
static xhci_trb_t *xhci_cmd_ring = NULL, *xhci_ev_ring = NULL;
static xhci_erst_t *xhci_erst = NULL;
static uint8_t *xhci_in_ctx = NULL, *xhci_ctrl_buf = NULL, *xhci_msc_buf = NULL;

static uint32_t xhci_cmd_idx = 0, xhci_cmd_cyc = 1, xhci_ev_idx = 0, xhci_ev_cyc = 1;
static uint32_t xhci_ctx_sz = 32, xhci_max_ports = 0, xhci_max_slots = 0, xhci_cbw_tag = 1;
static int xhci_ready = 0;

static xhci_hid_t xhci_hids[4]; static int xhci_hid_cnt = 0;
static usb_msc_t usb_msc_devs[4]; static int usb_msc_cnt = 0;
static int usb_kbd_present = 0, usb_mouse_present = 0;

static inline uint32_t xh_r32(volatile uint8_t *b, uint32_t o) { return *(volatile uint32_t *)(b + o); }
static inline void xh_w32(volatile uint8_t *b, uint32_t o, uint32_t v) { *(volatile uint32_t *)(b + o) = v; }
static inline void xh_w64(volatile uint8_t *b, uint32_t o, uint64_t v) { xh_w32(b, o, (uint32_t)v); xh_w32(b, o + 4, (uint32_t)(v >> 32)); }
static void xh_delay_ms(uint64_t ms) { uint64_t end = timer_ms() + ms; while (timer_ms() < end) cpu_hlt(); }

static void xh_ring_enq(xhci_trb_t *r, uint32_t *idx, uint32_t *cyc, uint64_t p, uint32_t st, uint32_t ctrl) {
    uint32_t i = *idx; r[i].param = p; r[i].status = st;
    __asm__ volatile("" ::: "memory");
    r[i].ctrl = (ctrl & ~1U) | (*cyc & 1U);
    if (++i == 63) {
        r[63].param = (uint64_t)(uintptr_t)r; r[63].status = 0;
        r[63].ctrl = (6U << 10) | (1U << 1) | (*cyc & 1U);
        *idx = 0; *cyc ^= 1U;
    } else *idx = i;
}

static char hid_to_ascii(uint8_t u, int shift) {
    static const char num_n[11] = "1234567890", num_s[11] = "!@#$%^&*()";
    if (u >= 0x04 && u <= 0x1D) return (char)((shift ? 'A' : 'a') + (u - 0x04));
    if (u >= 0x1E && u <= 0x27) return shift ? num_s[u - 0x1E] : num_n[u - 0x1E];
    switch (u) {
        case 0x28: return '\n'; case 0x29: return 27; case 0x2A: return '\b'; case 0x2B: return '\t'; case 0x2C: return ' ';
        case 0x2D: return shift ? '_' : '-'; case 0x2E: return shift ? '+' : '=';
        case 0x2F: return shift ? '{' : '['; case 0x30: return shift ? '}' : ']';
        case 0x31: return shift ? '|' : '\\'; case 0x33: return shift ? ':' : ';';
        case 0x34: return shift ? '"' : '\''; case 0x35: return shift ? '~' : '`';
        case 0x36: return shift ? '<' : ','; case 0x37: return shift ? '>' : '.';
        case 0x38: return shift ? '?' : '/'; default: return 0;
    }
}

static void xh_handle_kbd_report(xhci_hid_t *h) {
    uint8_t *rep = h->rep_buf;
    int ctrl = (rep[0] & 0x11) != 0, shift = (rep[0] & 0x22) != 0, alt = (rep[0] & 0x44) != 0;
    for (int i = 2; i < 8; i++) {
        uint8_t u = rep[i]; if (!u) continue;
        int seen = 0; for (int j = 0; j < 6; j++) if (h->prev_keys[j] == u) { seen = 1; break; }
        if (seen) continue;
        if (alt && u == 0x2B) { kbd_push(KEY_ALT_TAB); continue; }
        if (ctrl) {
            if (u == 0x0F) { kbd_push(KEY_CTRL_L); continue; }
            if (u == 0x06) { kbd_push(KEY_CTRL_C); continue; }
            if (u == 0x19) { kbd_push(KEY_CTRL_V); continue; }
            if (u == 0x16) { kbd_push(19); continue; }
            if (u == 0x14) { kbd_push(17); continue; }
        }
        if (u == 0x4A) kbd_push(KEY_HOME); else if (u == 0x4B) kbd_push(KEY_PGUP);
        else if (u == 0x4C) kbd_push(KEY_DEL); else if (u == 0x4D) kbd_push(KEY_END);
        else if (u == 0x4E) kbd_push(KEY_PGDN); else if (u == 0x4F) kbd_push(KEY_RIGHT);
        else if (u == 0x50) kbd_push(KEY_LEFT); else if (u == 0x51) kbd_push(KEY_DOWN);
        else if (u == 0x52) kbd_push(KEY_UP);
        else { char c = hid_to_ascii(u, shift); if (c) kbd_push((uint16_t)(uint8_t)c); }
    }
    memcpy(h->prev_keys, rep + 2, 6);
}

static void xh_handle_mouse_report(xhci_hid_t *h) {
    uint8_t *rep = h->rep_buf;
    int nx = mouse_x + (int)(int8_t)rep[1], ny = mouse_y + (int)(int8_t)rep[2];
    if (nx < 0) nx = 0; if (ny < 0) ny = 0; if (nx > mouse_max_x) nx = mouse_max_x; if (ny > mouse_max_y) ny = mouse_max_y;
    mouse_x = nx; mouse_y = ny; mouse_btns = rep[0] & 7;
    if (h->max_pkt >= 4) mouse_wheel += (int)(int8_t)rep[3];
    mouse_dirty = 1;
}

static void xh_queue_hid(xhci_hid_t *h) {
    xh_ring_enq(h->intr_ring, &h->intr_idx, &h->intr_cyc, (uint64_t)(uintptr_t)h->rep_buf, 8U, (1U << 10) | (1U << 5));
    __asm__ volatile("" ::: "memory");
    xhci_db[h->slot] = h->ep_dci;
}

static void xh_process_ev(const xhci_trb_t *ev) {
    if (((ev->ctrl >> 10) & 0x3F) != 32) return;
    uint8_t slot = (uint8_t)(ev->ctrl >> 24), dci = (uint8_t)((ev->ctrl >> 16) & 0x1F), cc = (uint8_t)(ev->status >> 24);
    for (int i = 0; i < xhci_hid_cnt; i++) {
        xhci_hid_t *h = &xhci_hids[i];
        if (h->used && h->slot == slot && h->ep_dci == dci) {
            if (cc == 1 || cc == 13) { if (h->proto == 1) xh_handle_kbd_report(h); else if (h->proto == 2) xh_handle_mouse_report(h); }
            xh_queue_hid(h); return;
        }
    }
}

static int xh_poll_ev(xhci_trb_t *out) {
    if (!xhci_ready) return 0;
    xhci_trb_t *ev = &xhci_ev_ring[xhci_ev_idx];
    if ((ev->ctrl & 1U) != xhci_ev_cyc) return 0;
    if (out) *out = *ev;
    if (++xhci_ev_idx == 64) { xhci_ev_idx = 0; xhci_ev_cyc ^= 1U; }
    xh_w64(xhci_rt + 0x20, 0x18, ((uint64_t)(uintptr_t)&xhci_ev_ring[xhci_ev_idx]) | (1ULL << 3));
    return 1;
}

static int xh_wait_cmd(uint8_t *out_slot) {
    uint64_t end = timer_ms() + 800; xhci_trb_t ev;
    while (timer_ms() < end) {
        if (xh_poll_ev(&ev)) {
            if (((ev.ctrl >> 10) & 0x3F) == 33) { if (out_slot) *out_slot = (uint8_t)(ev.ctrl >> 24); return ((ev.status >> 24) & 0xFF) == 1; }
            xh_process_ev(&ev);
        } cpu_hlt();
    }
    return 0;
}

static int xh_wait_xfer(uint8_t slot, uint8_t dci, uint64_t ms) {
    uint64_t end = timer_ms() + ms; xhci_trb_t ev;
    while (timer_ms() < end) {
        if (xh_poll_ev(&ev)) {
            if (((ev.ctrl >> 10) & 0x3F) == 32 && (uint8_t)(ev.ctrl >> 24) == slot && ((ev.ctrl >> 16) & 0x1F) == dci) {
                uint8_t cc = (uint8_t)(ev.status >> 24); return (cc == 1 || cc == 13);
            }
            xh_process_ev(&ev);
        } cpu_hlt();
    }
    return 0;
}

static int xh_ctrl_xfer(xhci_trb_t *ep0, uint32_t *idx, uint32_t *cyc, uint8_t slot,
                        uint8_t bm, uint8_t br, uint16_t wv, uint16_t wi, uint16_t wl, int is_in) {
    uint64_t setup = (uint64_t)bm | ((uint64_t)br << 8) | ((uint64_t)wv << 16) | ((uint64_t)wi << 32) | ((uint64_t)wl << 48);
    uint32_t trt = wl ? (is_in ? (3U << 16) : (2U << 16)) : 0U;
    xh_ring_enq(ep0, idx, cyc, setup, 8U, (2U << 10) | (1U << 6) | trt);
    if (wl) xh_ring_enq(ep0, idx, cyc, (uint64_t)(uintptr_t)xhci_ctrl_buf, wl, (3U << 10) | (is_in ? (1U << 16) : 0U));
    xh_ring_enq(ep0, idx, cyc, 0, 0, (4U << 10) | (1U << 5) | ((is_in && wl) ? 0U : (1U << 16)));
    __asm__ volatile("" ::: "memory");
    xhci_db[slot] = 1;
    return xh_wait_xfer(slot, 1, 800);
}

static int xh_bulk_xfer(usb_msc_t *m, int is_in, void *buf, uint32_t len) {
    if (len > 4096) return 0;
    if (!is_in && len > 0) memcpy(xhci_msc_buf, buf, len);
    xhci_trb_t *r = is_in ? m->in_ring : m->out_ring;
    uint32_t *idx = is_in ? &m->in_idx : &m->out_idx;
    uint32_t *cyc = is_in ? &m->in_cyc : &m->out_cyc;
    uint8_t dci = is_in ? m->dci_in : m->dci_out;
    xh_ring_enq(r, idx, cyc, (uint64_t)(uintptr_t)xhci_msc_buf, len, (1U << 10) | (1U << 5));
    __asm__ volatile("" ::: "memory");
    xhci_db[m->slot] = dci;
    if (!xh_wait_xfer(m->slot, dci, 2000)) return 0;
    if (is_in && len > 0) memcpy(buf, xhci_msc_buf, len);
    return 1;
}

static int usb_msc_scsi(usb_msc_t *m, const uint8_t *cdb, uint8_t cdblen, void *data, uint32_t dlen, int is_in) {
    uint8_t cbw[31]; memset(cbw, 0, 31);
    uint32_t tag = xhci_cbw_tag++;
    cbw[0]=0x55; cbw[1]=0x53; cbw[2]=0x42; cbw[3]=0x43; /* USBC */
    cbw[4]=(uint8_t)tag; cbw[5]=(uint8_t)(tag>>8); cbw[6]=(uint8_t)(tag>>16); cbw[7]=(uint8_t)(tag>>24);
    cbw[8]=(uint8_t)dlen; cbw[9]=(uint8_t)(dlen>>8); cbw[10]=(uint8_t)(dlen>>16); cbw[11]=(uint8_t)(dlen>>24);
    cbw[12] = (dlen && is_in) ? 0x80 : 0x00;
    cbw[14] = cdblen;
    memcpy(cbw + 15, cdb, cdblen);
    if (!xh_bulk_xfer(m, 0, cbw, 31)) return 0;
    if (dlen > 0 && !xh_bulk_xfer(m, is_in, data, dlen)) return 0;
    uint8_t csw[13];
    if (!xh_bulk_xfer(m, 1, csw, 13)) return 0;
    return csw[0]==0x55 && csw[1]==0x53 && csw[2]==0x42 && csw[3]==0x53 && csw[12]==0;
}

static int usb_msc_rw(int idx, uint64_t lba, uint8_t *buf, int is_write) {
    if (idx < 0 || idx >= usb_msc_cnt || !usb_msc_devs[idx].used) return 0;
    usb_msc_t *m = &usb_msc_devs[idx];
    uint8_t cdb[10]; memset(cdb, 0, 10);
    cdb[0] = is_write ? 0x2A : 0x28; /* SCSI WRITE(10) / READ(10) */
    cdb[2] = (uint8_t)(lba >> 24); cdb[3] = (uint8_t)(lba >> 16); cdb[4] = (uint8_t)(lba >> 8); cdb[5] = (uint8_t)lba;
    cdb[8] = 1;
    return usb_msc_scsi(m, cdb, 10, buf, 512, !is_write);
}

static void xh_setup_port(uint32_t port) {
    int slot_idx = xhci_hid_cnt + usb_msc_cnt;
    if (slot_idx >= 4) return;
    volatile uint8_t *pr = xhci_op + 0x400 + (port - 1U) * 0x10;
    uint32_t ps = xh_r32(pr, 0); if (!(ps & 1U)) return;
    if (!(ps & 2U)) {
        xh_w32(pr, 0, (ps & ~0x00FE0002U) | (1U << 4)); xh_delay_ms(60);
        ps = xh_r32(pr, 0); if (ps & (1U << 21)) xh_w32(pr, 0, (ps & ~0x00FE0000U) | (1U << 21));
    }
    ps = xh_r32(pr, 0); if (!(ps & 2U)) return;
    uint8_t speed = (uint8_t)((ps >> 10) & 0x0F);

    uint8_t slot = 0;
    xh_ring_enq(xhci_cmd_ring, &xhci_cmd_idx, &xhci_cmd_cyc, 0, 0, 9U << 10);
    xhci_db[0] = 0;
    if (!xh_wait_cmd(&slot) || !slot || slot > xhci_max_slots) return;

    uint8_t *out_ctx = xhci_dma + 0x3000 + (uint32_t)slot_idx * 0x1000;
    uint8_t *rbase   = xhci_dma + 0x7000 + (uint32_t)slot_idx * 0x1000;
    xhci_trb_t *ep0  = (xhci_trb_t *)(rbase + 0x000);
    xhci_trb_t *r1   = (xhci_trb_t *)(rbase + 0x400);
    xhci_trb_t *r2   = (xhci_trb_t *)(rbase + 0x800);
    uint8_t *rep_b   = rbase + 0xC00;
    memset(out_ctx, 0, 2048); memset(rbase, 0, 4096);
    xhci_dcbaa[slot] = (uint64_t)(uintptr_t)out_ctx;
    uint32_t ep0_i = 0, ep0_c = 1;

    memset(xhci_in_ctx, 0, 2112);
    uint32_t *icc = (uint32_t *)xhci_in_ctx, *sc = (uint32_t *)(xhci_in_ctx + xhci_ctx_sz);
    uint32_t *ep0c = (uint32_t *)(xhci_in_ctx + 2 * xhci_ctx_sz);
    icc[1] = 3U; sc[0] = ((uint32_t)speed << 20) | (1U << 27); sc[1] = port << 16;
    uint32_t mp0 = (speed == 4) ? 512U : (speed == 2) ? 8U : 64U;
    ep0c[1] = (3U << 1) | (4U << 3) | (mp0 << 16);
    uint64_t deq0 = ((uint64_t)(uintptr_t)ep0) | 1ULL;
    ep0c[2] = (uint32_t)deq0; ep0c[3] = (uint32_t)(deq0 >> 32); ep0c[4] = 8U;

    xh_ring_enq(xhci_cmd_ring, &xhci_cmd_idx, &xhci_cmd_cyc, (uint64_t)(uintptr_t)xhci_in_ctx, 0, (11U << 10) | ((uint32_t)slot << 24));
    xhci_db[0] = 0; if (!xh_wait_cmd(NULL)) return;

    uint16_t vid = 0, pid = 0;
    if (xh_ctrl_xfer(ep0, &ep0_i, &ep0_c, slot, 0x80, 6, 0x0100, 0, 18, 1)) {
        vid = (uint16_t)xhci_ctrl_buf[8] | ((uint16_t)xhci_ctrl_buf[9] << 8);
        pid = (uint16_t)xhci_ctrl_buf[10] | ((uint16_t)xhci_ctrl_buf[11] << 8);
    }
    if (!xh_ctrl_xfer(ep0, &ep0_i, &ep0_c, slot, 0x80, 6, 0x0200, 0, 9, 1)) return;
    uint16_t wtot = (uint16_t)xhci_ctrl_buf[2] | ((uint16_t)xhci_ctrl_buf[3] << 8);
    uint8_t cfg_val = xhci_ctrl_buf[5]; if (wtot > 512) wtot = 512;
    if (!xh_ctrl_xfer(ep0, &ep0_i, &ep0_c, slot, 0x80, 6, 0x0200, 0, wtot, 1)) return;

    int mode = 0; /* 1=HID, 2=MSC */
    uint8_t if_num = 0, hid_proto = 0, intr_ep = 0, msc_in = 0, msc_out = 0;
    uint16_t intr_mp = 8, mp_in = 512, mp_out = 512;
    for (uint16_t o = 0; o + 2 <= wtot; ) {
        uint8_t bl = xhci_ctrl_buf[o], bt = xhci_ctrl_buf[o + 1]; if (!bl) break;
        if (bt == 4 && o + 9 <= wtot) {
            uint8_t cls = xhci_ctrl_buf[o + 5], sub = xhci_ctrl_buf[o + 6], prt = xhci_ctrl_buf[o + 7];
            if (cls == 3 && sub == 1 && (prt == 1 || prt == 2)) { mode = 1; if_num = xhci_ctrl_buf[o + 2]; hid_proto = prt; }
            else if (cls == 8 && sub == 6 && prt == 0x50) { mode = 2; if_num = xhci_ctrl_buf[o + 2]; }
            else if (mode) break;
        } else if (bt == 5 && o + 7 <= wtot) {
            uint8_t addr = xhci_ctrl_buf[o + 2], attr = xhci_ctrl_buf[o + 3] & 3;
            uint16_t mp = ((uint16_t)xhci_ctrl_buf[o + 4] | ((uint16_t)xhci_ctrl_buf[o + 5] << 8)) & 0x07FF;
            if (mode == 1 && (addr & 0x80) && attr == 3) { intr_ep = addr & 15; intr_mp = mp ? mp : 8; break; }
            if (mode == 2 && attr == 2) {
                if (addr & 0x80) { msc_in = addr & 15; mp_in = mp ? mp : 512; }
                else             { msc_out = addr & 15; mp_out = mp ? mp : 512; }
            }
        }
        o = (uint16_t)(o + bl);
    }

    if (mode == 1 && intr_ep && xhci_hid_cnt < 4) {
        xh_ctrl_xfer(ep0, &ep0_i, &ep0_c, slot, 0x00, 9, cfg_val, 0, 0, 0);
        xh_ctrl_xfer(ep0, &ep0_i, &ep0_c, slot, 0x21, 11, 0, if_num, 0, 0);
        xh_ctrl_xfer(ep0, &ep0_i, &ep0_c, slot, 0x21, 10, 0, if_num, 0, 0);
        uint8_t dci = (uint8_t)(intr_ep * 2 + 1);
        memset(xhci_in_ctx, 0, 2112); icc[1] = 1U | (1U << dci);
        memcpy(xhci_in_ctx + xhci_ctx_sz, out_ctx, xhci_ctx_sz);
        sc[0] = (sc[0] & ~(0x1FU << 27)) | ((uint32_t)dci << 27);
        uint32_t *epc = (uint32_t *)(xhci_in_ctx + (dci + 1) * xhci_ctx_sz);
        epc[0] = 6U << 16; epc[1] = (3U << 1) | (7U << 3) | ((uint32_t)intr_mp << 16);
        uint64_t dq = ((uint64_t)(uintptr_t)r1) | 1ULL; epc[2] = (uint32_t)dq; epc[3] = (uint32_t)(dq >> 32);
        epc[4] = intr_mp | ((uint32_t)intr_mp << 16);
        xh_ring_enq(xhci_cmd_ring, &xhci_cmd_idx, &xhci_cmd_cyc, (uint64_t)(uintptr_t)xhci_in_ctx, 0, (12U << 10) | ((uint32_t)slot << 24));
        xhci_db[0] = 0; if (!xh_wait_cmd(NULL)) return;

        xhci_hid_t *h = &xhci_hids[xhci_hid_cnt++]; memset(h, 0, sizeof(*h));
        h->used = 1; h->slot = slot; h->port = (uint8_t)port; h->speed = speed; h->ep_dci = dci; h->iface = if_num;
        h->proto = hid_proto; h->vid = vid; h->pid = pid; h->max_pkt = intr_mp;
        h->ep0_ring = ep0; h->intr_ring = r1; h->ep0_idx = ep0_i; h->ep0_cyc = ep0_c; h->intr_cyc = 1;
        h->out_ctx = out_ctx; h->rep_buf = rep_b;
        if (hid_proto == 1) usb_kbd_present = 1;
        if (hid_proto == 2) { usb_mouse_present = 1; mouse_present = 1; }
        xh_queue_hid(h);
    } else if (mode == 2 && msc_in && msc_out && usb_msc_cnt < 4) {
        xh_ctrl_xfer(ep0, &ep0_i, &ep0_c, slot, 0x00, 9, cfg_val, 0, 0, 0);
        uint8_t din = (uint8_t)(msc_in * 2 + 1), dout = (uint8_t)(msc_out * 2);
        uint8_t max_d = din > dout ? din : dout;
        memset(xhci_in_ctx, 0, 2112); icc[1] = 1U | (1U << din) | (1U << dout);
        memcpy(xhci_in_ctx + xhci_ctx_sz, out_ctx, xhci_ctx_sz);
        sc[0] = (sc[0] & ~(0x1FU << 27)) | ((uint32_t)max_d << 27);
        uint32_t *ei = (uint32_t *)(xhci_in_ctx + (din + 1) * xhci_ctx_sz);
        ei[1] = (3U << 1) | (6U << 3) | ((uint32_t)mp_in << 16);
        uint64_t dqi = ((uint64_t)(uintptr_t)r1) | 1ULL; ei[2] = (uint32_t)dqi; ei[3] = (uint32_t)(dqi >> 32); ei[4] = 512U;
        uint32_t *eo = (uint32_t *)(xhci_in_ctx + (dout + 1) * xhci_ctx_sz);
        eo[1] = (3U << 1) | (2U << 3) | ((uint32_t)mp_out << 16);
        uint64_t dqo = ((uint64_t)(uintptr_t)r2) | 1ULL; eo[2] = (uint32_t)dqo; eo[3] = (uint32_t)(dqo >> 32); eo[4] = 512U;

        xh_ring_enq(xhci_cmd_ring, &xhci_cmd_idx, &xhci_cmd_cyc, (uint64_t)(uintptr_t)xhci_in_ctx, 0, (12U << 10) | ((uint32_t)slot << 24));
        xhci_db[0] = 0; if (!xh_wait_cmd(NULL)) return;

        usb_msc_t *m = &usb_msc_devs[usb_msc_cnt]; memset(m, 0, sizeof(*m));
        m->used = 1; m->slot = slot; m->port = (uint8_t)port; m->speed = speed; m->dci_in = din; m->dci_out = dout;
        m->vid = vid; m->pid = pid; m->mp_in = mp_in; m->mp_out = mp_out;
        m->ep0_ring = ep0; m->in_ring = r1; m->out_ring = r2; m->in_cyc = 1; m->out_cyc = 1;
        m->out_ctx = out_ctx; m->io_buf = rep_b;

        uint8_t cdb[10], buf[36];
        for (int t = 0; t < 4; t++) {
            memset(cdb, 0, 10);
            if (usb_msc_scsi(m, cdb, 6, NULL, 0, 0)) break;
            memset(cdb, 0, 10); cdb[0] = 0x03; cdb[4] = 18;
            usb_msc_scsi(m, cdb, 6, buf, 18, 1);
            xh_delay_ms(20);
        }
        memset(cdb, 0, 10); cdb[0] = 0x12; cdb[4] = 36; /* INQUIRY */
        if (usb_msc_scsi(m, cdb, 6, buf, 36, 1)) {
            int p = 0; for (int k = 16; k < 32 && p < 16; k++) if (buf[k] >= 32 && buf[k] <= 126 && buf[k] != ' ') m->product[p++] = (char)buf[k];
            m->product[p] = 0;
        }
        memset(cdb, 0, 10); cdb[0] = 0x25; /* READ CAPACITY(10) */
        if (usb_msc_scsi(m, cdb, 10, buf, 8, 1)) {
            uint32_t last = ((uint32_t)buf[0]<<24)|((uint32_t)buf[1]<<16)|((uint32_t)buf[2]<<8)|buf[3];
            m->block_size = ((uint32_t)buf[4]<<24)|((uint32_t)buf[5]<<16)|((uint32_t)buf[6]<<8)|buf[7];
            m->total_sectors = (uint64_t)last + 1ULL;
        }
        usb_msc_cnt++;
    }
}

static void xhci_init(void) {
    xhci_ready = 0; xhci_hid_cnt = 0; usb_msc_cnt = 0; usb_kbd_present = 0; usb_mouse_present = 0;
    if (!xhci_dma) return;
    uint64_t mmio = 0;
    for (uint16_t b = 0; b < 256 && !mmio; b++) {
        for (uint8_t d = 0; d < 32 && !mmio; d++) {
            if (pci_r32((uint8_t)b, d, 0, 0) == 0xFFFFFFFFU) continue;
            uint8_t nfn = ((pci_r32((uint8_t)b, d, 0, 0x0C) >> 16) & 0x80) ? 8 : 1;
            for (uint8_t f = 0; f < nfn; f++) {
                uint32_t cls = pci_r32((uint8_t)b, d, f, 0x08);
                if (((cls >> 24) & 0xFF) == 0x0C && ((cls >> 16) & 0xFF) == 0x03 && ((cls >> 8) & 0xFF) == 0x30) {
                    pci_w32((uint8_t)b, d, f, 0x04, pci_r32((uint8_t)b, d, f, 0x04) | 0x06U);
                    uint32_t b0 = pci_r32((uint8_t)b, d, f, 0x10); mmio = b0 & ~0xFULL;
                    if ((b0 & 0x6U) == 0x4U) mmio |= ((uint64_t)pci_r32((uint8_t)b, d, f, 0x14)) << 32;
                    break;
                }
            }
        }
    }
    if (!mmio) return;

    xhci_cap = (volatile uint8_t *)(uintptr_t)mmio;
    uint8_t caplen = *(volatile uint8_t *)(xhci_cap);
    uint32_t p1 = xh_r32(xhci_cap, 0x04), p2 = xh_r32(xhci_cap, 0x08), hcc1 = xh_r32(xhci_cap, 0x10);
    xhci_op = xhci_cap + caplen;
    xhci_db = (volatile uint32_t *)(xhci_cap + (xh_r32(xhci_cap, 0x14) & ~3U));
    xhci_rt = xhci_cap + (xh_r32(xhci_cap, 0x18) & ~0x1FU);
    xhci_ctx_sz = (hcc1 & 4U) ? 64U : 32U;
    xhci_max_slots = p1 & 0xFFU; if (xhci_max_slots > 16) xhci_max_slots = 16;
    xhci_max_ports = (p1 >> 24) & 0xFFU;

    uint32_t ecp = ((hcc1 >> 16) & 0xFFFFU) * 4U;
    while (ecp) {
        uint32_t v = xh_r32(xhci_cap, ecp);
        if ((v & 0xFFU) == 1U) { xh_w32(xhci_cap, ecp, v | (1U << 24)); for (int i = 0; i < 100000 && (xh_r32(xhci_cap, ecp) & (1U << 16)); i++) {} break; }
        uint32_t nx = (v >> 8) & 0xFFU; if (!nx) break; ecp += nx * 4U;
    }

    xh_w32(xhci_op, 0x00, xh_r32(xhci_op, 0x00) & ~1U);
    for (int i = 0; i < 100000 && !(xh_r32(xhci_op, 0x04) & 1U); i++) {}
    xh_w32(xhci_op, 0x00, 2U);
    for (int i = 0; i < 200000 && ((xh_r32(xhci_op, 0x00) & 2U) || (xh_r32(xhci_op, 0x04) & (1U << 11))); i++) {}

    memset(xhci_dma, 0, 32 * 4096);
    xhci_dcbaa    = (uint64_t *)xhci_dma;
    xhci_cmd_ring = (xhci_trb_t *)(xhci_dma + 0x1000);
    xhci_erst     = (xhci_erst_t *)(xhci_dma + 0x1800);
    xhci_ev_ring  = (xhci_trb_t *)(xhci_dma + 0x1C00);
    xhci_in_ctx   = xhci_dma + 0x2000;
    xhci_ctrl_buf = xhci_dma + 0xB000;
    xhci_msc_buf  = xhci_dma + 0xB400;

    uint32_t nsp = ((p2 >> 27) & 0x1FU) | (((p2 >> 21) & 0x1FU) << 5); if (nsp > 19) nsp = 19;
    if (nsp > 0) {
        uint64_t *spa = (uint64_t *)(xhci_dma + 0xC400);
        for (uint32_t i = 0; i < nsp; i++) spa[i] = (uint64_t)(uintptr_t)(xhci_dma + 0xD000 + i * 4096U);
        xhci_dcbaa[0] = (uint64_t)(uintptr_t)spa;
    }

    xhci_cmd_idx = 0; xhci_cmd_cyc = 1; xhci_ev_idx = 0; xhci_ev_cyc = 1;
    xhci_erst[0].base = (uint64_t)(uintptr_t)xhci_ev_ring; xhci_erst[0].size = 64;
    xh_w32(xhci_op, 0x38, xhci_max_slots);
    xh_w64(xhci_op, 0x30, (uint64_t)(uintptr_t)xhci_dcbaa);
    xh_w64(xhci_op, 0x18, ((uint64_t)(uintptr_t)xhci_cmd_ring) | 1ULL);
    xh_w32(xhci_rt + 0x20, 0x08, 1);
    xh_w64(xhci_rt + 0x20, 0x18, (uint64_t)(uintptr_t)xhci_ev_ring);
    xh_w64(xhci_rt + 0x20, 0x10, (uint64_t)(uintptr_t)xhci_erst);
    xh_w32(xhci_op, 0x00, 1U);
    for (int i = 0; i < 100000 && (xh_r32(xhci_op, 0x04) & 1U); i++) {}

    xhci_ready = 1; xh_delay_ms(40);
    for (uint32_t p = 1; p <= xhci_max_ports && (xhci_hid_cnt + usb_msc_cnt) < 4; p++) xh_setup_port(p);
}

static void xhci_poll(void) {
    if (!xhci_ready) return;
    xhci_trb_t ev; for (int i = 0; i < 16 && xh_poll_ev(&ev); i++) xh_process_ev(&ev);
}

#endif
