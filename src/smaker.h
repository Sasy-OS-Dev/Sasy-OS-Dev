#ifndef SASY_SMAKER_H
#define SASY_SMAKER_H

#define MAX_WINS      4
#define SMK_MAX_INS   1024
#define SMK_MAX_STR   4096
#define SMK_MAX_VARS  32
#define SMK_MAX_SVARS 8
#define SMK_MAX_BTNS  28
#define SMK_MAX_INPS  8
#define SMK_STACK     64
#define SMK_MAX_APPS  20
#define ED_MAX_BUF    32768

enum {
    OP_NOP=0, OP_NUM, OP_VAR, OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD,
    OP_NEG, OP_NOT, OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE, OP_AND, OP_OR,
    OP_SET, OP_JMP, OP_JZ, OP_CALL, OP_RET, OP_ASET, OP_AGET,
    OP_WIN, OP_CLR, OP_RECT, OP_RRECT, OP_BORDER, OP_LINE, OP_CIRCLE,
    OP_TEXT, OP_TEXTV, OP_BTN, OP_INP, OP_EDITOR, OP_CANVAS, OP_SCICALC,
    OP_FRAME, OP_SLEEP, OP_EXIT, OP_SSET, OP_FS_R, OP_FS_W, OP_HTTP,
    OP_RAND, OP_MATH, OP_SYS, OP_FILEMGR
};

typedef struct __attribute__((packed)) {
    char magic[4]; uint16_t ver, flags; uint32_t code_len, str_len;
} smk_hdr_t;
typedef struct __attribute__((packed)) { uint8_t op, aux; int32_t arg; } smk_ins_t;
typedef struct { int id, x, y, w, h; uint32_t bg, fg; char lbl[24]; } smk_btn_t;
typedef struct { int id, x, y, w, h, sv; } smk_inp_t;

typedef struct {
    int active, running, min, max, drag, resize, mode;
    int wx, wy, ww, wh, rx, ry, rw, rh, dox, doy, btn_hov, frame_dirty, frame_blit;
    char title[48], run_name[32];
    smk_ins_t code[SMK_MAX_INS]; uint32_t code_n, pc, cstk[16];
    char strs[SMK_MAX_STR]; uint32_t str_n;
    int32_t vars[SMK_MAX_VARS], arr[64], stk[SMK_STACK];
    char svars[SMK_MAX_SVARS][256];
    int sp, csp, clicked, last_key, mx, my, mdown;
    uint64_t sleep_until;
    smk_btn_t btns[SMK_MAX_BTNS]; int btn_n;
    smk_inp_t inps[SMK_MAX_INPS]; int inp_n, focus_inp;
    char *ed_buf, ed_file[64], ed_msg[48];
    uint32_t ed_len, ed_pos; int ed_scroll, ed_dirty, ed_need, ed_cvis, ed_cok, ed_cx, ed_cy;
    uint64_t ed_lblink, ed_msgt;
    uint32_t *cv_buf, cv_col; int cv_w, cv_h, cv_brush, cv_lx, cv_ly, cv_last, cv_need;
    char calc_expr[64], calc_res[32]; int calc_len, calc_need;
    uint32_t *drag_buf; int drag_cw, drag_ch, bg_x, bg_w;
} smk_win_t;

static smk_win_t wins[MAX_WINS];
static int z_ord[MAX_WINS], z_cnt = 0, focused_win = -1;
static int smk_tbar_h = 32;
static uint64_t smk_rng = 0x9E3779B97F4A7C15ULL;

typedef struct { char name[32]; uint32_t clus, size; int x, w; } smk_app_t;
static smk_app_t smk_apps[SMK_MAX_APPS];
static int smk_app_cnt = 0, smk_dock_hov = -1;

typedef struct { char name[20]; int addr; } smk_fn_t;
typedef struct { char name[20]; } smk_sym_t;
static smk_ins_t cmp_code[SMK_MAX_INS]; static uint32_t cmp_cn = 0, cmp_sn = 0;
static char cmp_strs[SMK_MAX_STR];
static smk_sym_t c_syms[SMK_MAX_VARS], c_ssyms[SMK_MAX_SVARS];
static smk_fn_t c_fns[16];
static int c_nsym = 0, c_nssym = 0, c_nfn = 0, c_line = 1;
static const char *c_err_msg = NULL, *cp = NULL;

static const int16_t sin_lut[91] = {
    0,17,35,52,70,87,105,122,139,156,174,191,208,225,242,259,276,292,309,326,342,358,375,391,407,423,438,454,469,485,500,
    515,530,545,559,574,588,602,616,629,643,656,669,682,695,707,719,731,743,755,766,777,788,799,809,819,829,839,848,857,866,
    875,883,891,899,906,914,921,927,934,940,946,951,956,961,966,970,974,978,982,985,988,990,993,995,996,998,999,999,1000,1000
};
static int32_t m_sin(int32_t d) {
    d %= 360; if (d < 0) d += 360;
    if (d <= 90) return sin_lut[d]; if (d <= 180) return sin_lut[180 - d];
    if (d <= 270) return -sin_lut[d - 180]; return -sin_lut[360 - d];
}
static int32_t m_cos(int32_t d) { return m_sin(d + 90); }
static int32_t m_tan(int32_t d) { int32_t c = m_cos(d); return c ? (m_sin(d) * 1000) / c : 0; }
static int64_t m_sqrt64(int64_t x) {
    if (x <= 0) return 0; uint64_t n = (uint64_t)x, r = n, y = (r + 1ULL) >> 1;
    while (y < r) { r = y; y = (r + n / r) >> 1; } return (int64_t)r;
}
static int32_t m_sqrt(int32_t x) { return (int32_t)m_sqrt64((int64_t)x); }
static int32_t m_log10_x1000(int32_t x) {
    if (x <= 0) return 0; int32_t r = 0;
    while (x >= 10) { x /= 10; r += 1000; }
    if (x == 2) r += 301; else if (x == 3) r += 477; else if (x == 4) r += 602;
    else if (x == 5) r += 699; else if (x == 6) r += 778; else if (x == 7) r += 845;
    else if (x == 8) r += 903; else if (x == 9) r += 954;
    return r;
}
static inline int32_t m_pow(int32_t b, int32_t e) {
    if (e < 0) return 0; int32_t r = 1; for (int i = 0; i < e && i < 30; i++) r *= b; return r;
}

static int wm_any_visible(void) {
    for (int i = 0; i < z_cnt; i++) if (wins[z_ord[i]].active && !wins[z_ord[i]].min) return 1;
    return 0;
}
static int wm_count_active(void) {
    int n = 0; for (int i = 0; i < MAX_WINS; i++) if (wins[i].active) n++; return n;
}
static int wm_rect_covered(int x, int y, int w, int h) {
    for (int i = 0; i < z_cnt; i++) {
        smk_win_t *wn = &wins[z_ord[i]];
        if (wn->active && !wn->min && x < wn->wx + wn->ww && x + w > wn->wx && y < wn->wy + wn->wh && y + h > wn->wy) return 1;
    }
    return 0;
}
static void wm_raise(int id) {
    int pos = -1; for (int i = 0; i < z_cnt; i++) if (z_ord[i] == id) pos = i;
    if (pos < 0) return;
    for (int i = pos; i < z_cnt - 1; i++) z_ord[i] = z_ord[i + 1];
    z_ord[z_cnt - 1] = id;
}
static void wm_client(const smk_win_t *w, int *cx, int *cy, int *cw, int *ch) {
    int p = w->max ? 0 : 1;
    *cx = w->wx + p; *cy = w->wy + smk_tbar_h + 1; *cw = w->ww - p * 2; *ch = w->wh - smk_tbar_h - 1 - p;
}
static void wm_btn_rects(const smk_win_t *w, int *minx, int *maxx, int *clx, int *by) {
    *by = w->wy + 5; *clx = w->wx + w->ww - 30; *maxx = *clx - 28; *minx = *maxx - 28;
}
static void wm_set_full(smk_win_t *w) {
    w->max = 1; w->wx = 0; w->wy = hdr_h + 1; w->ww = (int)G.width; w->wh = (int)G.height - hdr_h - ftr_h - 1;
}

static void w_fill(const smk_win_t *w, int x, int y, int bw, int bh, uint32_t col, uint8_t a) {
    int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    int x0 = x < cx ? cx : x, y0 = y < cy ? cy : y;
    int x1 = x + bw > cx + cw ? cx + cw : x + bw, y1 = y + bh > cy + ch ? cy + ch : y + bh;
    if (x1 > x0 && y1 > y0) gfx_fill_rect(G.back, x0, y0, x1 - x0, y1 - y0, col, a);
}
static void w_rrect(const smk_win_t *w, int x, int y, int bw, int bh, int r, uint32_t col) {
    int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    if (bw <= 0 || bh <= 0) return;
    if (x >= cx && y >= cy && x + bw <= cx + cw && y + bh <= cy + ch) gfx_fill_rounded_rect(G.back, x, y, bw, bh, r, col, 255);
    else w_fill(w, x, y, bw, bh, col, 255);
}
static void w_border(const smk_win_t *w, int x, int y, int bw, int bh, int r, uint32_t col) {
    int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    if (x >= cx && y >= cy && x + bw <= cx + cw && y + bh <= cy + ch) gfx_rounded_border_grad(G.back, x, y, bw, bh, r, col, col, 225);
}
static void w_line(const smk_win_t *w, int x0, int y0, int x1, int y1, uint32_t col) {
    int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = -(y1 > y0 ? y1 - y0 : y0 - y1), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (int i = 0; i < 2048; i++) {
        if (x0 >= cx && y0 >= cy && x0 < cx + cw && y0 < cy + ch) G.back[(uint32_t)y0 * G.width + (uint32_t)x0] = col;
        if (x0 == x1 && y0 == y1) break;
        int e2 = err * 2; if (e2 >= dy) { err += dy; x0 += sx; } if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void w_circle(const smk_win_t *w, int mx, int my, int r, uint32_t col) {
    int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    for (int dy = -r; dy <= r; dy++) {
        int py = my + dy; if (py < cy || py >= cy + ch) continue;
        for (int dx = -r; dx <= r; dx++) {
            int px = mx + dx; if (px < cx || px >= cx + cw) continue;
            if (dx * dx + dy * dy <= r * r) G.back[(uint32_t)py * G.width + (uint32_t)px] = col;
        }
    }
}
static void w_text(const smk_win_t *w, int x, int y, const char *s, uint32_t col, int sc) {
    int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    if (sc < 1) sc = 1; if (sc > 4) sc = 4;
    while (*s) {
        if (x >= cx && y >= cy && x + 5 * sc <= cx + cw && y + 7 * sc <= cy + ch) gfx_draw_char(G.back, x, y, *s, col, sc);
        x += 6 * sc; s++;
    }
}

static void w_draw_tbtns(smk_win_t *w, int blit) {
    int mn, mx, cl, by; wm_btn_rects(w, &mn, &mx, &cl, &by);
    gfx_fill_rounded_rect(G.back, mn, by, 22, 22, 5, w->btn_hov == 1 ? C_WARN : C_PANEL, w->btn_hov == 1 ? 230 : 180);
    gfx_fill_rect(G.back, mn + 6, by + 13, 10, 2, w->btn_hov == 1 ? 0x070B17 : C_TEXT, 255);
    gfx_fill_rounded_rect(G.back, mx, by, 22, 22, 5, w->btn_hov == 2 ? C_ACCENT : C_PANEL, w->btn_hov == 2 ? 230 : 180);
    gfx_rounded_border_grad(G.back, mx + 6, by + 6, 10, 10, 1, w->btn_hov == 2 ? 0x070B17 : C_TEXT, w->btn_hov == 2 ? 0x070B17 : C_TEXT, 255);
    gfx_fill_rounded_rect(G.back, cl, by, 22, 22, 5, w->btn_hov == 3 ? C_ERR : C_PANEL, w->btn_hov == 3 ? 235 : 180);
    uint32_t xc = w->btn_hov == 3 ? 0xFFFFFF : C_ERR;
    for (int i = 0; i < 9; i++) { gfx_fill_rect(G.back, cl + 7 + i, by + 7 + i, 2, 2, xc, 255); gfx_fill_rect(G.back, cl + 15 - i, by + 7 + i, 2, 2, xc, 255); }
    if (blit) gfx_blit_rect(mn, by, (cl + 22) - mn, 22);
}

static void w_draw_frame(int id, int fill_body) {
    smk_win_t *w = &wins[id]; int foc = (focused_win == id);
    if (w->max) {
        if (fill_body) gfx_fill_rect(G.back, w->wx, w->wy, w->ww, w->wh, C_PANEL, 255);
        gfx_fill_rect(G.back, w->wx, w->wy, w->ww, smk_tbar_h, C_HEADER, 255);
        gfx_fill_rect(G.back, w->wx, w->wy + smk_tbar_h, w->ww, 1, foc ? C_BORDER_A : C_DIM, foc ? 140 : 80);
    } else {
        gfx_fill_rounded_rect(G.back, w->wx + 4, w->wy + 6, w->ww, w->wh, 12, 0, 110);
        if (fill_body) gfx_fill_rounded_rect(G.back, w->wx, w->wy, w->ww, w->wh, 11, C_PANEL, 255);
        gfx_fill_rounded_rect(G.back, w->wx, w->wy, w->ww, smk_tbar_h, 11, C_HEADER, 255);
        gfx_fill_rect(G.back, w->wx, w->wy + smk_tbar_h - 10, w->ww, 10, C_HEADER, 255);
        gfx_fill_rect(G.back, w->wx + 1, w->wy + smk_tbar_h, w->ww - 2, 1, foc ? C_BORDER_A : C_DIM, 110);
        gfx_rounded_border_grad(G.back, w->wx, w->wy, w->ww, w->wh, 11, foc ? C_BORDER_A : C_DIM, foc ? C_BORDER_B : C_DIM, foc ? 225 : 120);
        int gx = w->wx + w->ww - 4, gy = w->wy + w->wh - 4;
        for (int k = 0; k < 3; k++) {
            for (int d = 0; d < 3 + k * 3; d++) gfx_put_alpha(G.back, gx - d, gy - (2 + k * 3 - d), foc ? C_ACCENT : C_DIM, 180);
        }
    }
    gfx_fill_rounded_rect(G.back, w->wx + 12, w->wy + 10, 11, 11, 3, foc ? C_ACCENT : C_DIM, 255);
    gfx_draw_text(G.back, w->wx + 30, w->wy + 9, w->title, foc ? C_TEXT : C_DIM, 2);
    w_draw_tbtns(w, 0);
    w->frame_dirty = 0; w->frame_blit = 1;
}

static int fm_need;
static void fm_open(int id);
static void fm_draw(int id);
static int fm_mouse(int id, int mx, int my, int press, int dz);
static void fm_key(int id, uint16_t k);
static int fm_need, wb_need;
static void fm_open(int id);
static void fm_draw(int id);
static int fm_mouse(int id, int mx, int my, int press, int dz);
static void fm_key(int id, uint16_t k);
static void web_draw(int id);
static int web_mouse(int id, int mx, int my, int press, int dz);
static void web_key(int id, uint16_t k);
static void web_free(void);
static void w_redraw_mode(int id);
static void wm_composite_rect(int ox, int oy, int ow, int oh) {
    gfx_restore_rect(ox, oy, ow, oh);
    draw_header(0); redraw_term(0); draw_footer(0);
    for (int i = 0; i < z_cnt; i++) {
        int id = z_ord[i]; smk_win_t *w = &wins[id];
        if (!w->active || w->min) continue;
        if (w->wx < ox + ow && w->wx + w->ww > ox && w->wy < oy + oh && w->wy + w->wh > oy) {
            w_draw_frame(id, 1); w->frame_blit = 0;
            w_redraw_mode(id);
        }
    }
    gfx_blit_rect(ox, oy, ow, oh);
    gfx_blit_rect(0, 0, ww, hdr_h);
}

static void wm_set_focus(int id) {
    if (focused_win == id) return;
    int old = focused_win; focused_win = id;
    if (old >= 0 && wins[old].active && !wins[old].min) {
        w_draw_frame(old, 0); wins[old].frame_blit = 0;
        gfx_blit_rect(wins[old].wx, wins[old].wy, wins[old].ww, smk_tbar_h + 1);
    }
    if (id >= 0 && wins[id].active && !wins[id].min) {
        wm_raise(id); w_draw_frame(id, 0); wins[id].frame_blit = 0;
        if (wins[id].mode > 0) w_redraw_mode(id);
        gfx_blit_rect(wins[id].wx - 2, wins[id].wy - 2, wins[id].ww + 10, wins[id].wh + 14);
        draw_cur(cr, cc, 0);
    } else draw_cur(cr, cc, 1);
    draw_footer(1);
}

static void wm_free_win_bufs(smk_win_t *w) {
    if (w->drag_buf) { kfree(w->drag_buf); w->drag_buf = NULL; }
    if (w->ed_buf)   { kfree(w->ed_buf);   w->ed_buf = NULL; }
    if (w->mode == 6) web_free();
    if (w->cv_buf)   { kfree(w->cv_buf);   w->cv_buf = NULL; }
}

static void wm_close(int id) {
    smk_win_t *w = &wins[id]; if (!w->active) return;
    int ox = w->wx - 2, oy = w->wy - 2, ow = w->ww + 10, oh = w->wh + 14;
    wm_free_win_bufs(w); w->active = 0; w->running = 0; w->min = 0; w->drag = 0; w->resize = 0;
    int p = -1; for (int i = 0; i < z_cnt; i++) if (z_ord[i] == id) p = i;
    if (p >= 0) { for (int i = p; i < z_cnt - 1; i++) z_ord[i] = z_ord[i + 1]; z_cnt--; }
    if (focused_win == id) focused_win = (z_cnt > 0 && !wins[z_ord[z_cnt - 1]].min) ? z_ord[z_cnt - 1] : -1;
    wm_composite_rect(ox, oy, ow, oh);
    if (focused_win < 0) draw_cur(cr, cc, 1);
    draw_footer(1);
}
static void wm_min(int id) {
    smk_win_t *w = &wins[id]; int ox = w->wx - 2, oy = w->wy - 2, ow = w->ww + 10, oh = w->wh + 14;
    if (w->drag_buf) { kfree(w->drag_buf); w->drag_buf = NULL; }
    w->min = 1; w->drag = 0; w->resize = 0;
    if (focused_win == id) focused_win = -1;
    wm_composite_rect(ox, oy, ow, oh); draw_cur(cr, cc, 1); draw_footer(1);
}
static void wm_restore(int id) {
    smk_win_t *w = &wins[id]; w->min = 0; w->frame_dirty = 1; w->sleep_until = 0;
    wm_raise(id); focused_win = id; w_draw_frame(id, 1); w_redraw_mode(id);
    gfx_blit_rect(w->wx - 2, w->wy - 2, w->ww + 10, w->wh + 14); w->frame_blit = 0; draw_footer(1);
}
static void wm_toggle_max(int id) {
    smk_win_t *w = &wins[id]; int ox = w->wx - 2, oy = w->wy - 2, ow = w->ww + 10, oh = w->wh + 14;
    if (!w->max) { w->rx = w->wx; w->ry = w->wy; w->rw = w->ww; w->rh = w->wh; wm_set_full(w); }
    else {
        w->max = 0; w->ww = w->rw >= 260 ? w->rw : 640; w->wh = w->rh >= 180 ? w->rh : 420;
        w->wx = w->rx > 0 ? w->rx : ((int)G.width - w->ww) / 2;
        w->wy = w->ry > hdr_h + 2 ? w->ry : ((int)G.height - w->wh) / 2;
    }
    w->sleep_until = 0; w->ed_need = 1; w->cv_need = 1; w->calc_need = 1;
    int nx = w->wx - 2, ny = w->wy - 2, nw = w->ww + 10, nh = w->wh + 14;
    int ux = ox < nx ? ox : nx, uy = oy < ny ? oy : ny;
    int ux2 = (ox + ow) > (nx + nw) ? (ox + ow) : (nx + nw), uy2 = (oy + oh) > (ny + nh) ? (oy + oh) : (ny + nh);
    wm_composite_rect(ux, uy, ux2 - ux, uy2 - uy);
}
static void wm_alt_tab(void) {
    if (z_cnt == 0) return;
    int cur = -1; for (int i = 0; i < z_cnt; i++) if (z_ord[i] == focused_win) cur = i;
    if (cur < 0) { int id = z_ord[z_cnt - 1]; if (wins[id].min) wm_restore(id); else wm_set_focus(id); }
    else if (cur == 0) wm_set_focus(-1);
    else { int id = z_ord[cur - 1]; if (wins[id].min) wm_restore(id); else wm_set_focus(id); }
}

static void smk_scan_cb(const f32_meta_t *m, void *v) {
    (void)v; if (smk_app_cnt >= SMK_MAX_APPS || (m->raw[11] & 0x10)) return;
    uint32_t sz = rd32(m->raw + 28), cl = f32_entry_clus(m->raw); if (sz < 16 || cl < 2) return;
    for (int i = 0; i < smk_app_cnt; i++) if (smk_apps[i].clus == cl) return;
    uint8_t sec[512]; if (!ahci_read(f32_clus_lba(cl), sec)) return;
    const smk_hdr_t *h = (const smk_hdr_t *)sec;
    if (memcmp(h->magic, "SMK1", 4) != 0 || h->ver != 1 || 16U + h->code_len + h->str_len > sz) return;
    smk_app_t *a = &smk_apps[smk_app_cnt++]; s_copy(a->name, m->name, 32); a->clus = cl; a->size = sz; a->x = 0; a->w = 0;
}
static void smk_scan_apps(void) {
    smk_app_cnt = 0; smk_dock_hov = -1; if (!f32_mounted) return;
    f32_iter_dir(f32_cwd, smk_scan_cb, NULL);
    if (sys_bin_clus && sys_bin_clus != f32_cwd) f32_iter_dir(sys_bin_clus, smk_scan_cb, NULL);
    if (sys_home_sasy_clus && sys_home_sasy_clus != f32_cwd) f32_iter_dir(sys_home_sasy_clus, smk_scan_cb, NULL);
}

static int smk_is_running_name(const char *nm) {
    for (int i = 0; i < MAX_WINS; i++) if (wins[i].active && s_eq(wins[i].run_name, nm)) return 1;
    return 0;
}
static int smk_draw_dock(int fy, int rlim) {
    int x = 16; for (int i = 0; i < MAX_WINS; i++) { wins[i].bg_x = 0; wins[i].bg_w = 0; }
    for (int i = 0; i < smk_app_cnt; i++) { smk_apps[i].x = 0; smk_apps[i].w = 0; }
    int has_bg = wm_count_active() > 0, has_in = 0;
    for (int i = 0; i < smk_app_cnt; i++) if (!smk_is_running_name(smk_apps[i].name)) { has_in = 1; break; }
    if (!has_bg && !has_in) return 0;

    if (has_bg) {
        gfx_draw_text(G.back, x, fy + 11, "BG", C_OK, 1); x += 18;
        for (int k = 0; k < z_cnt; k++) {
            int id = z_ord[k]; smk_win_t *w = &wins[id];
            const char *lbl = w->run_name[0] ? w->run_name : w->title;
            int pw = (int)s_len(lbl) * 6 + 24; if (pw > 130) pw = 130; if (x + pw >= rlim) break;
            int foc = (focused_win == id), hov = (smk_dock_hov == -(id + 2));
            uint32_t bd = w->min ? C_ACCENT : (foc ? C_OK : C_ACCENT2);
            gfx_fill_rounded_rect(G.back, x, fy + 4, pw, 22, 6, lerp_rgb(C_PANEL, bd, (foc || hov) ? 85 : 40), 235);
            gfx_rounded_border_grad(G.back, x, fy + 4, pw, 22, 6, bd, bd, (foc || hov) ? 255 : 140);
            gfx_fill_rounded_rect(G.back, x + 7, fy + 12, 6, 6, 3, bd, 255);
            char tr[18]; s_copy(tr, lbl, 17); gfx_draw_text(G.back, x + 17, fy + 11, tr, 0xFFFFFF, 1);
            w->bg_x = x; w->bg_w = pw; x += pw + 6;
        }
    }
    if (has_bg && has_in && x + 14 < rlim) { gfx_fill_rect(G.back, x, fy + 6, 1, 18, C_DIM, 110); x += 10; }
    if (has_in && x + 36 < rlim) {
        gfx_draw_text(G.back, x, fy + 11, "APPS", C_DIM, 1); x += 30;
        for (int i = 0; i < smk_app_cnt; i++) {
            if (smk_is_running_name(smk_apps[i].name)) continue;
            int pw = (int)s_len(smk_apps[i].name) * 6 + 18; if (pw > 120) pw = 120; if (x + pw >= rlim) break;
            int hov = (smk_dock_hov == i);
            gfx_fill_rounded_rect(G.back, x, fy + 4, pw, 22, 6, hov ? lerp_rgb(C_PANEL, C_ACCENT, 45) : 0x151E33, 220);
            gfx_rounded_border_grad(G.back, x, fy + 4, pw, 22, 6, hov ? C_ACCENT : C_DIM, hov ? C_ACCENT : C_DIM, hov ? 220 : 85);
            char tr[16]; s_copy(tr, smk_apps[i].name, 15); gfx_draw_text(G.back, x + 9, fy + 11, tr, hov ? 0xFFFFFF : C_TEXT, 1);
            smk_apps[i].x = x; smk_apps[i].w = pw; x += pw + 6;
        }
    }
    return 1;
}

static void ed_save(smk_win_t *w) {
    if (!f32_mounted) { s_copy(w->ed_msg, "No FAT32 disk", 48); w->ed_msgt = sasy_ticks + 120; return; }
    if (sys_is_bin_dir(f32_cwd)) { s_copy(w->ed_msg, "/bin: binaries only", 48); w->ed_msgt = sasy_ticks + 120; return; }
    if (f32_write_stream(w->ed_file, (uint8_t *)w->ed_buf, w->ed_len, 0)) {
        ahci_flush(); w->ed_dirty = 0; char nb[16]; u64_str(w->ed_len, nb);
        s_copy(w->ed_msg, "Saved ", 48); s_cat(w->ed_msg, nb, 48); s_cat(w->ed_msg, "B", 48);
    } else s_copy(w->ed_msg, "Save failed", 48);
    w->ed_msgt = sasy_ticks + 120;
}
static void ed_draw(int id) {
    smk_win_t *w = &wins[id]; if (!w->ed_buf) return;
    int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    w_fill(w, cx, cy, cw, 30, 0x10182B, 255); w_fill(w, cx, cy + 30, cw, 1, C_BORDER_A, 70);
    w_rrect(w, cx + 8, cy + 4, 64, 22, 5, C_ACCENT); w_text(w, cx + 16, cy + 8, "Save", 0x070B17, 2);
    w_rrect(w, cx + 78, cy + 4, 72, 22, 5, 0x26324F); w_text(w, cx + 86, cy + 8, "Close", C_TEXT, 2);
    char info[64]; s_copy(info, w->ed_file, 48); if (w->ed_dirty) s_cat(info, " *", 64);
    w_text(w, cx + 162, cy + 8, info, C_ACCENT2, 2);
    static const char syms[9] = "\"{}#!$()"; int sx = cx + cw - 232;
    if (sx > cx + 260) for (int i = 0; i < 8; i++) {
        w_rrect(w, sx + i * 28, cy + 4, 24, 22, 5, 0x1E2942);
        char chs[2] = { syms[i], 0 }; w_text(w, sx + i * 28 + 6, cy + 8, chs, C_ACCENT, 2);
    }
    int ay = cy + 32, ah = ch - 56, gut = 42, lh = 20, vis = ah > 0 ? ah / lh : 1;
    w_fill(w, cx, ay, cw, ah, 0x0B101E, 255); w_fill(w, cx, ay, gut, ah, 0x0F1526, 255);
    int line = 0, col = 0, cl = 0, cc2 = 0;
    for (uint32_t i = 0; i < w->ed_len; i++) { if (i == w->ed_pos) { cl = line; cc2 = col; } if (w->ed_buf[i] == '\n') { line++; col = 0; } else col++; }
    if (w->ed_pos == w->ed_len) { cl = line; cc2 = col; }
    if (cl < w->ed_scroll) w->ed_scroll = cl; if (cl >= w->ed_scroll + vis) w->ed_scroll = cl - vis + 1;
    int l = 0, x = cx + gut + 10, drawn = -1; char lnb[8]; w->ed_cok = 0;
    for (uint32_t i = 0; i <= w->ed_len; i++) {
        int sh = (l >= w->ed_scroll && l < w->ed_scroll + vis);
        if (sh && l != drawn) { u64_str((uint64_t)(l + 1), lnb); w_text(w, cx + 6, ay + 4 + (l - w->ed_scroll) * lh + 3, lnb, l == cl ? C_ACCENT : C_DIM, 1); drawn = l; x = cx + gut + 10; }
        if (i == w->ed_pos && sh) { w->ed_cx = x; w->ed_cy = ay + 4 + (l - w->ed_scroll) * lh; w->ed_cok = 1; if (w->ed_cvis && focused_win == id) w_fill(w, w->ed_cx, w->ed_cy, 2, lh - 2, C_ACCENT, 255); }
        if (i == w->ed_len) break;
        char c = w->ed_buf[i]; if (c == '\n') { if (++l >= w->ed_scroll + vis && i > w->ed_pos) break; continue; }
        if (sh && c >= 32 && c <= 126 && x + 12 < cx + cw - 4) { gfx_draw_char(G.back, x, ay + 4 + (l - w->ed_scroll) * lh + 3, c, C_TEXT, 2); x += 12; }
    }
    int sy = cy + ch - 24; w_fill(w, cx, sy, cw, 24, 0x10182B, 255);
    if (w->ed_msg[0] && sasy_ticks < w->ed_msgt) w_text(w, cx + 10, sy + 8, w->ed_msg, C_OK, 1);
    else w_text(w, cx + 10, sy + 8, "^S Save  ^Q Quit  ^C/^V Copy/Paste", C_DIM, 1);
    char pos[32] = "Ln ", nb[12]; u64_str((uint64_t)(cl + 1), nb); s_cat(pos, nb, 32); s_cat(pos, " Col ", 32); u64_str((uint64_t)(cc2 + 1), nb); s_cat(pos, nb, 32);
    w_text(w, cx + cw - (int)s_len(pos) * 6 - 10, sy + 8, pos, C_ACCENT, 1);
    w->ed_need = 0; w->ed_lblink = sasy_ticks;
}

static void ed_key(int id, uint16_t k) {
    smk_win_t *w = &wins[id];
    if (k == 17) { wm_close(id); return; }
    if (k == 19) { ed_save(w); w->ed_need = 1; return; }
    if (k == KEY_CTRL_C) {
        uint32_t s = w->ed_pos, e = w->ed_pos;
        while (s > 0 && w->ed_buf[s - 1] != '\n') s--;
        while (e < w->ed_len && w->ed_buf[e] != '\n') e++;
        uint32_t n = e - s; if (n >= CLIP_MAX) n = CLIP_MAX - 1;
        memcpy(clip, w->ed_buf + s, n); clip[n] = 0; clip_len = n;
        s_copy(w->ed_msg, "Line copied", 48); w->ed_msgt = sasy_ticks + 90; w->ed_need = 1; return;
    }
    if (k == KEY_CTRL_V && clip_len > 0 && w->ed_len + clip_len + 1 < ED_MAX_BUF) {
        memmove(w->ed_buf + w->ed_pos + clip_len, w->ed_buf + w->ed_pos, w->ed_len - w->ed_pos + 1);
        memcpy(w->ed_buf + w->ed_pos, clip, clip_len); w->ed_pos += clip_len; w->ed_len += clip_len; w->ed_dirty = 1;
    } else if (k == KEY_LEFT && w->ed_pos > 0) w->ed_pos--;
    else if (k == KEY_RIGHT && w->ed_pos < w->ed_len) w->ed_pos++;
    else if (k == KEY_UP || k == KEY_DOWN) {
        int line = 0, col = 0; for (uint32_t i = 0; i < w->ed_pos; i++) { if (w->ed_buf[i] == '\n') { line++; col = 0; } else col++; }
        int tgt = line + (k == KEY_UP ? -1 : 1); if (tgt < 0) tgt = 0;
        int cl = 0; uint32_t p = 0; while (p < w->ed_len && cl < tgt) if (w->ed_buf[p++] == '\n') cl++;
        int c2 = 0; while (p < w->ed_len && w->ed_buf[p] != '\n' && c2 < col) { p++; c2++; } w->ed_pos = p;
    } else if (k == KEY_HOME) { while (w->ed_pos > 0 && w->ed_buf[w->ed_pos - 1] != '\n') w->ed_pos--; }
    else if (k == KEY_END)  { while (w->ed_pos < w->ed_len && w->ed_buf[w->ed_pos] != '\n') w->ed_pos++; }
    else if (k == '\b' && w->ed_pos > 0) { memmove(w->ed_buf + w->ed_pos - 1, w->ed_buf + w->ed_pos, w->ed_len - w->ed_pos + 1); w->ed_pos--; w->ed_len--; w->ed_dirty = 1; }
    else if (k == KEY_DEL && w->ed_pos < w->ed_len) { memmove(w->ed_buf + w->ed_pos, w->ed_buf + w->ed_pos + 1, w->ed_len - w->ed_pos); w->ed_len--; w->ed_dirty = 1; }
    else if (k == '\t' && w->ed_len + 4 < ED_MAX_BUF) { memmove(w->ed_buf + w->ed_pos + 4, w->ed_buf + w->ed_pos, w->ed_len - w->ed_pos + 1); memset(w->ed_buf + w->ed_pos, ' ', 4); w->ed_pos += 4; w->ed_len += 4; w->ed_dirty = 1; }
    else if ((k == '\n' || k == '\r' || (k >= 32 && k <= 126)) && w->ed_len + 2 < ED_MAX_BUF) {
        memmove(w->ed_buf + w->ed_pos + 1, w->ed_buf + w->ed_pos, w->ed_len - w->ed_pos + 1);
        w->ed_buf[w->ed_pos++] = (k == '\r') ? '\n' : (char)k; w->ed_len++; w->ed_dirty = 1;
    }
    w->ed_cvis = 1; w->ed_need = 1;
}

static const uint32_t p_cols[7] = { 0x38BDF8, 0xA78BFA, 0x34D399, 0xFBBF24, 0xFB7185, 0xFFFFFF, 0x0B101E };
static void paint_dot(smk_win_t *w, int px, int py) {
    if (!w->cv_buf) return; int r = w->cv_brush;
    for (int dy = -r; dy <= r; dy++) {
        int y = py + dy; if (y < 0 || y >= w->cv_h) continue;
        for (int dx = -r; dx <= r; dx++) {
            int x = px + dx; if (x < 0 || x >= w->cv_w) continue;
            if (dx * dx + dy * dy <= r * r) w->cv_buf[(uint32_t)y * (uint32_t)w->cv_w + (uint32_t)x] = w->cv_col;
        }
    }
}
static void paint_draw(int id) {
    smk_win_t *w = &wins[id]; int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    w_fill(w, cx, cy, cw, 38, 0x10182B, 255); w_fill(w, cx, cy + 38, cw, 1, C_BORDER_A, 80);
    for (int i = 0; i < 7; i++) {
        w_rrect(w, cx + 10 + i * 32, cy + 7, 24, 24, 6, p_cols[i]);
        if (w->cv_col == p_cols[i]) w_border(w, cx + 8 + i * 32, cy + 5, 28, 28, 7, 0xFFFFFF);
    }
    w_rrect(w, cx + 250, cy + 7, 28, 24, 5, 0x22304D); w_text(w, cx + 258, cy + 12, "-", C_TEXT, 2);
    char bb[8]; u64_str((uint64_t)w->cv_brush, bb); w_text(w, cx + 286, cy + 12, bb, C_ACCENT, 2);
    w_rrect(w, cx + 312, cy + 7, 28, 24, 5, 0x22304D); w_text(w, cx + 320, cy + 12, "+", C_TEXT, 2);
    w_rrect(w, cx + 354, cy + 7, 78, 24, 5, 0x332033); w_text(w, cx + 364, cy + 12, "Clear", C_ERR, 2);
    if (!w->cv_buf) {
        w->cv_w = 1024; w->cv_h = 600; w->cv_col = 0x38BDF8; w->cv_brush = 4;
        w->cv_buf = (uint32_t *)kmalloc((size_t)w->cv_w * (size_t)w->cv_h * 4);
        if (w->mode == 6) web_free();
    if (w->cv_buf) for (int i = 0; i < w->cv_w * w->cv_h; i++) w->cv_buf[i] = 0x0B101E;
    }
    if (w->mode == 6) web_free();
    if (w->cv_buf) {
        int ay = cy + 39, ah = ch - 39; if (ah < 0) ah = 0;
        int cpw = cw < w->cv_w ? cw : w->cv_w, cph = ah < w->cv_h ? ah : w->cv_h;
        for (int r = 0; r < cph; r++)
            memcpy(G.back + (uint32_t)(ay + r) * G.width + (uint32_t)cx, w->cv_buf + (uint32_t)r * (uint32_t)w->cv_w, (size_t)cpw * 4);
    }
    w->cv_need = 0;
}

static const char *sc_p; static int sc_err;
static int64_t sc_expr(void);
static int64_t sc_prim(void) {
    while (*sc_p == ' ') sc_p++;
    if (*sc_p == '-') { sc_p++; return -sc_prim(); }
    if (*sc_p == '(') { sc_p++; int64_t v = sc_expr(); if (*sc_p == ')') sc_p++; return v; }
    if (s_starts(sc_p, "pi")) { sc_p += 2; return 3142; }
    if (s_starts(sc_p, "sin(")) { sc_p += 4; int64_t v = sc_expr(); if (*sc_p == ')') sc_p++; return m_sin((int32_t)(v / 1000)); }
    if (s_starts(sc_p, "cos(")) { sc_p += 4; int64_t v = sc_expr(); if (*sc_p == ')') sc_p++; return m_cos((int32_t)(v / 1000)); }
    if (s_starts(sc_p, "tan(")) { sc_p += 4; int64_t v = sc_expr(); if (*sc_p == ')') sc_p++; return m_tan((int32_t)(v / 1000)); }
    if (s_starts(sc_p, "sqrt(")){ sc_p += 5; int64_t v = sc_expr(); if (*sc_p == ')') sc_p++; return m_sqrt64(v * 1000LL); }
    if (s_starts(sc_p, "log(")) { sc_p += 4; int64_t v = sc_expr(); if (*sc_p == ')') sc_p++; return m_log10_x1000((int32_t)(v / 1000)); }
    if (s_starts(sc_p, "abs(")) { sc_p += 4; int64_t v = sc_expr(); if (*sc_p == ')') sc_p++; return v < 0 ? -v : v; }
    if (*sc_p < '0' || *sc_p > '9') { sc_err = 1; return 0; }
    int64_t ip = 0, fp = 0, fd = 100;
    while (*sc_p >= '0' && *sc_p <= '9') ip = ip * 10 + (*sc_p++ - '0');
    if (*sc_p == '.') {
        sc_p++;
        while (*sc_p >= '0' && *sc_p <= '9') { if (fd >= 1) { fp += (*sc_p - '0') * fd; fd /= 10; } sc_p++; }
    }
    return ip * 1000LL + fp;
}
static int64_t sc_pow(void) {
    int64_t v = sc_prim();
    while (*sc_p == '^') {
        sc_p++; int64_t e = sc_prim() / 1000, r = 1000;
        if (e < 0) { v = 0; continue; }
        for (int64_t i = 0; i < e && i < 12; i++) r = (r * v) / 1000;
        v = r;
    }
    return v;
}
static int64_t sc_mul(void) {
    int64_t v = sc_pow();
    for (;;) {
        char o = *sc_p;
        if (o == '*' || o == '/' || o == '%') {
            sc_p++; int64_t r = sc_pow();
            if ((o == '/' || o == '%') && !r) { sc_err = 1; return 0; }
            v = (o == '*') ? (v * r) / 1000 : (o == '/') ? (v * 1000) / r : (v % r);
        } else break;
    }
    return v;
}
static int64_t sc_expr(void) {
    int64_t v = sc_mul();
    for (;;) {
        char o = *sc_p;
        if (o == '+') { sc_p++; v += sc_mul(); }
        else if (o == '-') { sc_p++; v -= sc_mul(); }
        else break;
    }
    return v;
}
static void calc_eval(smk_win_t *w) {
    sc_p = w->calc_expr; sc_err = 0; int64_t v = sc_expr();
    if (sc_err) s_copy(w->calc_res, "ERR", 32);
    else {
        w->calc_res[0] = 0; if (v < 0) { s_copy(w->calc_res, "-", 32); v = -v; }
        char nb[24]; u64_str((uint64_t)(v / 1000), nb); s_cat(w->calc_res, nb, 32);
        int64_t fp = v % 1000;
        if (fp > 0) {
            char fb[4] = { (char)('0' + fp / 100), (char)('0' + (fp / 10) % 10), (char)('0' + fp % 10), 0 };
            int l = 2; while (l >= 0 && fb[l] == '0') fb[l--] = 0;
            s_cat(w->calc_res, ".", 32); s_cat(w->calc_res, fb, 32);
        }
    }
    w->calc_need = 1;
}
static const char *calc_keys[28] = {
    "sin(","cos(","tan(","sqrt(",
    "log(","abs(","pi","^2",
    "(",")","C","<-",
    "7","8","9","/",
    "4","5","6","*",
    "1","2","3","-",
    "0","%","=","+"
};
static void calc_draw(int id) {
    smk_win_t *w = &wins[id]; int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    w_fill(w, cx, cy, cw, ch, 0x0B101E, 255);
    int pw = cw - 24;
    w_rrect(w, cx + 12, cy + 12, pw, 72, 10, 0x131B2E);
    w_border(w, cx + 12, cy + 12, pw, 72, 10, C_BORDER_A);
    w_text(w, cx + 24, cy + 24, w->calc_expr[0] ? w->calc_expr : "0", C_TEXT, 2);
    w_text(w, cx + 24, cy + 54, w->calc_res, C_OK, 2);
    int bw = (pw - 18) / 4, bh = (ch - 126) / 7; if (bh < 32) bh = 32;
    for (int i = 0; i < 28; i++) {
        int r = i / 4, c = i % 4, bx = cx + 12 + c * (bw + 6), by = cy + 96 + r * (bh + 4);
        uint32_t bg = (i == 26) ? C_ACCENT : (i == 10 || i == 11) ? 0x3A2030 : (r < 2) ? 0x1D2842 : 0x162035;
        uint32_t fg = (i == 26) ? 0x070B17 : (i == 10) ? C_ERR : (r < 2) ? C_ACCENT2 : C_TEXT;
        w_rrect(w, bx, by, bw, bh - 2, 7, bg);
        w_text(w, bx + (bw - (int)s_len(calc_keys[i]) * 12) / 2, by + (bh - 16) / 2, calc_keys[i], fg, 2);
    }
    w->calc_need = 0;
}
static void calc_press(smk_win_t *w, const char *tok) {
    if (s_eq(tok, "C")) { w->calc_expr[0] = 0; w->calc_len = 0; w->calc_res[0] = 0; }
    else if (s_eq(tok, "<-")) { if (w->calc_len > 0) w->calc_expr[--w->calc_len] = 0; }
    else if (s_eq(tok, "=")) { calc_eval(w); return; }
    else { s_cat(w->calc_expr, tok, 64); w->calc_len = (int)s_len(w->calc_expr); }
    w->calc_need = 1;
}

static void w_redraw_mode(int id) {
    if (wins[id].mode == 1) ed_draw(id);
    else if (wins[id].mode == 2) paint_draw(id);
    else if (wins[id].mode == 3) calc_draw(id);
}

static int c_sys_id(const char *id) {
    if(s_eq(id,"mx")) return 0; if(s_eq(id,"my")) return 1; if(s_eq(id,"mdown")) return 2;
    if(s_eq(id,"clicked")) return 3; if(s_eq(id,"key")) return 4; if(s_eq(id,"win_w")) return 5;
    if(s_eq(id,"win_h")) return 6; if(s_eq(id,"tick")) return 7; if(s_eq(id,"uptime")) return 8;
    if(s_eq(id,"ram")) return 9; if(s_eq(id,"ram_tot")) return 10; if(s_eq(id,"heap_f")) return 11;
    if(s_eq(id,"heap_t")) return 12; if(s_eq(id,"disk_f")) return 13; if(s_eq(id,"disk_t")) return 14;
    if(s_eq(id,"wins")) return 15; return -1;
}
static int c_add_s(const char *s) { int o = (int)cmp_sn; while (*s && cmp_sn + 1 < SMK_MAX_STR) cmp_strs[cmp_sn++] = *s++; cmp_strs[cmp_sn++] = 0; return o; }
static int c_em(uint8_t op, uint8_t aux, int32_t arg) { if (cmp_cn >= SMK_MAX_INS) return -1; int i = (int)cmp_cn++; cmp_code[i] = (smk_ins_t){op, aux, arg}; return i; }
static int c_sym(const char *n) { for (int i = 0; i < c_nsym; i++) if (s_eq(c_syms[i].name, n)) return i; if (c_nsym >= SMK_MAX_VARS) return 0; s_copy(c_syms[c_nsym].name, n, 20); return c_nsym++; }
static int c_ssym(const char *n) { for (int i = 0; i < c_nssym; i++) if (s_eq(c_ssyms[i].name, n)) return i; if (c_nssym >= SMK_MAX_SVARS) return 0; s_copy(c_ssyms[c_nssym].name, n, 20); return c_nssym++; }
static void c_sp(void) { while (*cp == ' ' || *cp == '\t' || *cp == '\r') cp++; }
static int c_id(char *o, int m) { c_sp(); int i = 0; while (is_vc(*cp) && i + 1 < m) o[i++] = *cp++; o[i] = 0; return i; }
static int c_num(int32_t *out) {
    c_sp();
    if (*cp == '#') {
        cp++; uint32_t v = 0; int dc = 0;
        for (int i = 0; i < 6; i++) {
            char c = *cp; uint32_t d;
            if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10); else break;
            v = (v << 4) | d; cp++; dc++;
        }
        if (!dc) { c_err_msg = "Invalid #RRGGBB"; return 0; } *out = (int32_t)v; return 1;
    }
    if (*cp >= '0' && *cp <= '9') {
        int32_t v = 0; while (*cp >= '0' && *cp <= '9') v = v * 10 + (*cp++ - '0');
        if ((*cp >= 'A' && *cp <= 'F') || (*cp >= 'a' && *cp <= 'f')) { c_err_msg = "Missing '#' before hex"; return 0; }
        *out = v; return 1;
    }
    return 0;
}
static int c_str(char *o, int m) { c_sp(); if (*cp != '"') return 0; cp++; int i = 0; while (*cp && *cp != '"' && *cp != '\n' && i + 1 < m) o[i++] = *cp++; if (*cp != '"') return 0; cp++; o[i] = 0; return 1; }
static void c_expr(void);
static void c_prim(void) {
    c_sp(); int32_t n;
    if (*cp == '-') { cp++; c_prim(); c_em(OP_NEG, 0, 0); return; }
    if (*cp == '!') { cp++; c_prim(); c_em(OP_NOT, 0, 0); return; }
    if (*cp == '(') { cp++; c_expr(); c_sp(); if (*cp == ')') cp++; return; }
    if (c_num(&n)) { c_em(OP_NUM, 0, n); return; } if (c_err_msg) return;
    char id[24];
    if (c_id(id, 24)) {
        if (s_eq(id,"true")) c_em(OP_NUM,0,1); else if (s_eq(id,"false")) c_em(OP_NUM,0,0);
        else if (s_eq(id,"mx")) c_em(OP_SYS,0,0); else if (s_eq(id,"my")) c_em(OP_SYS,1,0);
        else if (s_eq(id,"mdown")) c_em(OP_SYS,2,0); else if (s_eq(id,"clicked")) c_em(OP_SYS,3,0);
        else if (s_eq(id,"key")) c_em(OP_SYS,4,0); else if (s_eq(id,"win_w")) c_em(OP_SYS,5,0);
        else if (s_eq(id,"win_h")) c_em(OP_SYS,6,0); else if (s_eq(id,"tick")) c_em(OP_SYS,7,0);
        else if (s_eq(id,"uptime")) c_em(OP_SYS,8,0); else if (s_eq(id,"ram")) c_em(OP_SYS,9,0);
        else if (s_eq(id,"ram_tot")) c_em(OP_SYS,10,0); else if (s_eq(id,"heap_f")) c_em(OP_SYS,11,0);
        else if (s_eq(id,"heap_t")) c_em(OP_SYS,12,0); else if (s_eq(id,"disk_f")) c_em(OP_SYS,13,0);
        else if (s_eq(id,"disk_t")) c_em(OP_SYS,14,0); else if (s_eq(id,"wins")) c_em(OP_SYS,15,0);
        else if (s_eq(id,"rand")) { c_sp(); if (*cp=='('){cp++;c_expr();c_sp();if(*cp==')')cp++;} else c_em(OP_NUM,0,100); c_em(OP_RAND,0,0); }
        else if (s_eq(id,"sin")||s_eq(id,"cos")||s_eq(id,"tan")||s_eq(id,"sqrt")||s_eq(id,"abs")||s_eq(id,"log")) {
            uint8_t k = s_eq(id,"sin")?0:s_eq(id,"cos")?1:s_eq(id,"tan")?2:s_eq(id,"sqrt")?3:s_eq(id,"abs")?4:5;
            c_sp(); if (*cp=='('){cp++;c_expr();c_sp();if(*cp==')')cp++;} c_em(OP_MATH,k,0);
        } else c_em(OP_VAR, (uint8_t)c_sym(id), 0);
    }
}
static void c_mul(void) { c_prim(); for(;;){ if(c_err_msg)return; c_sp(); char c=*cp; if(c=='*'||c=='/'||c=='%'){cp++;c_prim();c_em(c=='*'?OP_MUL:c=='/'?OP_DIV:OP_MOD,0,0);} else break; } }
static void c_add(void) { c_mul(); for(;;){ if(c_err_msg)return; c_sp(); char c=*cp; if(c=='+'||c=='-'){cp++;c_mul();c_em(c=='+'?OP_ADD:OP_SUB,0,0);} else break; } }
static void c_cmp(void) {
    c_add(); for(;;){ if(c_err_msg)return; c_sp();
        if(cp[0]=='='&&cp[1]=='='){cp+=2;c_add();c_em(OP_EQ,0,0);} else if(cp[0]=='!'&&cp[1]=='='){cp+=2;c_add();c_em(OP_NE,0,0);}
        else if(cp[0]=='<'&&cp[1]=='='){cp+=2;c_add();c_em(OP_LE,0,0);} else if(cp[0]=='>'&&cp[1]=='='){cp+=2;c_add();c_em(OP_GE,0,0);}
        else if(*cp=='<'){cp++;c_add();c_em(OP_LT,0,0);} else if(*cp=='>'){cp++;c_add();c_em(OP_GT,0,0);} else break;
    }
}
static void c_expr(void) { c_cmp(); for(;;){ if(c_err_msg)return; c_sp(); if(cp[0]=='&'&&cp[1]=='&'){cp+=2;c_cmp();c_em(OP_AND,0,0);} else if(cp[0]=='|'&&cp[1]=='|'){cp+=2;c_cmp();c_em(OP_OR,0,0);} else break; } }

typedef struct { int kind, j_start, j_jz; } cblk_t;
static void c_fmt_err(char *err, int em, const char *msg) {
    char nb[12]; u64_str((uint64_t)c_line, nb);
    s_copy(err, "L", (size_t)em); s_cat(err, nb, (size_t)em); s_cat(err, ": ", (size_t)em); s_cat(err, msg, (size_t)em);
}
static int smaker_compile(const char *src, char *err, int em) {
    cmp_cn = 0; cmp_sn = 0; c_nsym = 0; c_nssym = 0; c_nfn = 0; c_line = 1; c_err_msg = NULL; cp = src;
    cblk_t blk[16]; int bsp = 0, brk_f[16], brk_n = 0; char kw[24], s1[128], s2[128];
    while (*cp) {
        c_sp(); if (*cp == '\n') { cp++; c_line++; continue; }
        if (*cp == '#' || (cp[0] == '/' && cp[1] == '/')) { while (*cp && *cp != '\n') cp++; continue; }
        if (*cp == '}') {
            cp++; if (bsp <= 0) { c_fmt_err(err, em, "Unmatched '}'"); return 0; }
            cblk_t b = blk[--bsp];
            if (b.kind == 0) cmp_code[b.j_jz].arg = (int32_t)cmp_cn;
            else if (b.kind == 1) { c_em(OP_JMP, 0, b.j_start); cmp_code[b.j_jz].arg = (int32_t)cmp_cn; }
            else if (b.kind == 2) { c_em(OP_JMP, 0, b.j_start); while (brk_n > 0) cmp_code[brk_f[--brk_n]].arg = (int32_t)cmp_cn; }
            else { c_em(OP_RET, 0, 0); cmp_code[b.j_jz].arg = (int32_t)cmp_cn; }
            continue;
        }
        if (!c_id(kw, 24)) { c_fmt_err(err, em, "Unexpected symbol"); return 0; }
        if (s_eq(kw, "window")) { if (!c_str(s1, 48)) { c_fmt_err(err, em, "Need \"title\""); return 0; } c_expr(); c_expr(); c_em(OP_WIN, 0, c_add_s(s1)); }
        else if (s_eq(kw, "clear")) { c_expr(); c_em(OP_CLR, 0, 0); }
        else if (s_eq(kw, "rect")) { for (int i = 0; i < 5; i++) c_expr(); c_em(OP_RECT, 0, 0); }
        else if (s_eq(kw, "rrect")) { for (int i = 0; i < 6; i++) c_expr(); c_em(OP_RRECT, 0, 0); }
        else if (s_eq(kw, "border")) { for (int i = 0; i < 6; i++) c_expr(); c_em(OP_BORDER, 0, 0); }
        else if (s_eq(kw, "line")) { for (int i = 0; i < 5; i++) c_expr(); c_em(OP_LINE, 0, 0); }
        else if (s_eq(kw, "circle")) { for (int i = 0; i < 4; i++) c_expr(); c_em(OP_CIRCLE, 0, 0); }
        else if (s_eq(kw, "text")) {
            c_expr(); c_expr(); c_sp();
            if (*cp == '"') { if (!c_str(s1, 128)) { c_fmt_err(err, em, "Unclosed '\"'"); return 0; } c_expr(); c_expr(); c_em(OP_TEXT, 0, c_add_s(s1)); }
            else if (c_id(s2, 24)) {
                c_expr(); c_expr(); int sid = c_sys_id(s2);
                if (sid >= 0) c_em(OP_TEXTV, 2, sid);
                else { int is_s = -1; for (int i = 0; i < c_nssym; i++) if (s_eq(c_ssyms[i].name, s2)) is_s = i; c_em(OP_TEXTV, is_s >= 0 ? 1 : 0, is_s >= 0 ? is_s : c_sym(s2)); }
            } else { c_fmt_err(err, em, "text arg error"); return 0; }
        } else if (s_eq(kw, "button")) {
            for (int i = 0; i < 5; i++) c_expr();
            if (!c_str(s1, 24)) { c_fmt_err(err, em, "Need \"label\""); return 0; }
            c_expr(); c_expr(); c_em(OP_BTN, 0, c_add_s(s1));
        } else if (s_eq(kw, "input")) { for (int i = 0; i < 5; i++) c_expr(); c_id(s1, 24); c_em(OP_INP, (uint8_t)c_ssym(s1), 0); }
        else if (s_eq(kw, "editor")) c_em(OP_EDITOR, 0, 0);
        else if (s_eq(kw, "canvas")) c_em(OP_CANVAS, 0, 0);
        else if (s_eq(kw, "scicalc")) c_em(OP_SCICALC, 0, 0);
        else if (s_eq(kw, "filemgr")) c_em(OP_FILEMGR, 0, 0);
        else if (s_eq(kw, "filemgr")) c_em(OP_FILEMGR, 0, 0);
        else if (s_eq(kw, "frame")) c_em(OP_FRAME, 0, 0);
        else if (s_eq(kw, "sleep")) { c_expr(); c_em(OP_SLEEP, 0, 0); }
        else if (s_eq(kw, "exit")) c_em(OP_EXIT, 0, 0);
        else if (s_eq(kw, "return")) c_em(OP_RET, 0, 0);
        else if (s_eq(kw, "break")) { if (brk_n < 16) brk_f[brk_n++] = c_em(OP_JMP, 0, 0); }
        else if (s_eq(kw, "let")) {
            c_id(s1, 24); c_sp(); if (*cp == '=') cp++; c_sp();
            if (*cp == '"') { if (!c_str(s2, 128)) { c_fmt_err(err, em, "Unclosed '\"'"); return 0; } c_em(OP_SSET, (uint8_t)c_ssym(s1), c_add_s(s2)); }
            else { c_expr(); c_em(OP_SET, (uint8_t)c_sym(s1), 0); }
        } else if (s_eq(kw, "aset")) { c_expr(); c_expr(); c_em(OP_ASET, 0, 0); }
        else if (s_eq(kw, "aget")) { c_expr(); c_id(s1, 24); c_em(OP_AGET, (uint8_t)c_sym(s1), 0); }
        else if (s_eq(kw, "func")) {
            c_id(s1, 20); c_sp(); if (*cp != '{') { c_fmt_err(err, em, "Expected '{'"); return 0; } cp++;
            int j = c_em(OP_JMP, 0, 0);
            if (c_nfn < 16) { s_copy(c_fns[c_nfn].name, s1, 20); c_fns[c_nfn++].addr = (int)cmp_cn; }
            if (bsp < 16) blk[bsp++] = (cblk_t){3, (int)cmp_cn, j};
        } else if (s_eq(kw, "call")) {
            c_id(s1, 20); int ad = -1; for (int i = 0; i < c_nfn; i++) if (s_eq(c_fns[i].name, s1)) ad = c_fns[i].addr;
            if (ad < 0) { c_fmt_err(err, em, "Unknown func"); return 0; }
            c_em(OP_CALL, 0, ad);
        } else if (s_eq(kw, "fs_read")) { c_str(s1, 64); c_id(s2, 24); c_em(OP_FS_R, (uint8_t)c_ssym(s2), c_add_s(s1)); }
        else if (s_eq(kw, "fs_write")) { c_str(s1, 64); c_id(s2, 24); c_em(OP_FS_W, (uint8_t)c_ssym(s2), c_add_s(s1)); }
        else if (s_eq(kw, "http_get")) { c_str(s1, 64); c_str(s2, 64); int o = c_add_s(s1); c_add_s(s2); char v[24]; c_id(v, 24); c_em(OP_HTTP, (uint8_t)c_ssym(v), o); }
        else if (s_eq(kw, "if")) { c_expr(); c_sp(); if (*cp != '{') { c_fmt_err(err, em, "Expected '{'"); return 0; } cp++; int j = c_em(OP_JZ, 0, 0); if (bsp < 16) blk[bsp++] = (cblk_t){0, 0, j}; }
        else if (s_eq(kw, "while")) { int st = (int)cmp_cn; c_expr(); c_sp(); if (*cp != '{') { c_fmt_err(err, em, "Expected '{'"); return 0; } cp++; int j = c_em(OP_JZ, 0, 0); if (bsp < 16) blk[bsp++] = (cblk_t){1, st, j}; }
        else if (s_eq(kw, "loop")) { c_sp(); if (*cp != '{') { c_fmt_err(err, em, "Expected '{'"); return 0; } cp++; if (bsp < 16) blk[bsp++] = (cblk_t){2, (int)cmp_cn, 0}; }
        else { c_fmt_err(err, em, "Unknown keyword"); return 0; }
        if (c_err_msg) { c_fmt_err(err, em, c_err_msg); return 0; }
        while (*cp && *cp != '\n' && *cp != '}') cp++;
    }
    if (bsp > 0) { c_fmt_err(err, em, "Unclosed '{'"); return 0; }
    c_em(OP_EXIT, 0, 0); return 1;
}

static int wm_alloc_slot(const char *title) {
    int id = -1; for (int i = 0; i < MAX_WINS; i++) if (!wins[i].active) { id = i; break; }
    if (id < 0) { t_ln("Max 4 windows open.", C_WARN); return -1; }
    smk_win_t *w = &wins[id]; memset(w, 0, sizeof(smk_win_t));
    w->active = 1; w->running = 1; w->frame_dirty = 1;
    w->rw = 640; w->rh = 420; w->rx = 160 + id * 32; w->ry = 90 + id * 28;
    wm_set_full(w);
    s_copy(w->title, title, 48); s_copy(w->run_name, title, 32);
    z_ord[z_cnt++] = id; focused_win = id;
    return id;
}

static int wm_load_bin(const uint8_t *buf, uint32_t len, const char *name) {
    if (len < sizeof(smk_hdr_t)) return 0;
    const smk_hdr_t *h = (const smk_hdr_t *)buf;
    if (memcmp(h->magic, "SMK1", 4) != 0 || h->ver != 1 || h->code_len > sizeof(cmp_code) || h->str_len > sizeof(cmp_strs)) return 0;
    if (sizeof(smk_hdr_t) + h->code_len + h->str_len > len) return 0;
    int id = wm_alloc_slot(name); if (id < 0) return 0;
    smk_win_t *w = &wins[id];
    memcpy(w->code, buf + sizeof(smk_hdr_t), h->code_len);
    memcpy(w->strs, buf + sizeof(smk_hdr_t) + h->code_len, h->str_len);
    w->code_n = h->code_len / sizeof(smk_ins_t); w->str_n = h->str_len;
    w_draw_frame(id, 1); gfx_blit_rect(w->wx, w->wy, w->ww, w->wh); w->frame_blit = 0;
    draw_cur(cr, cc, 0); draw_footer(1); return 1;
}

static void smk_open_editor(const char *file) {
    int id = wm_alloc_slot("sasyeditor"); if (id < 0) return;
    smk_win_t *w = &wins[id];
    w->ed_buf = (char *)kmalloc(ED_MAX_BUF); if (!w->ed_buf) { wm_close(id); return; }
    memset(w->ed_buf, 0, ED_MAX_BUF);
    s_copy(w->ed_file, *file ? file : "untitled.sm", 64);
    if (f32_mounted) {
        f32_meta_t m;
        if (f32_find(f32_cwd, w->ed_file, &m) && !(m.raw[11] & 0x10)) {
            uint32_t g = 0; uint8_t *d = f32_read_alloc(f32_entry_clus(m.raw), rd32(m.raw + 28), &g);
            if (d) { if (g >= ED_MAX_BUF) g = ED_MAX_BUF - 1; memcpy(w->ed_buf, d, g); w->ed_len = g; kfree(d); }
        }
    }
    char tit[48] = "sasyeditor - "; s_cat(tit, w->ed_file, 48);
    s_copy(w->title, tit, 48); s_copy(w->run_name, "sasyeditor", 32);
    w->mode = 1; w->ed_cvis = 1; w->ed_need = 1; w->rw = 860; w->rh = 500;
    w_draw_frame(id, 1); ed_draw(id); gfx_blit_rect(w->wx, w->wy, w->ww, w->wh); w->frame_blit = 0;
    draw_cur(cr, cc, 0); draw_footer(1);
}

static int32_t smk_get_sys_val(const smk_win_t *w, int aux, int cw, int ch) {
    size_t ht=0,hu=0,hf=0; kheap_stats(&ht,&hu,&hf,NULL);
    if(aux==0) return w->mx; if(aux==1) return w->my; if(aux==2) return w->mdown; if(aux==3) return w->clicked;
    if(aux==4) return w->last_key; if(aux==5) return cw; if(aux==6) return ch; if(aux==7) return (int32_t)sasy_ticks;
    if(aux==8) return (int32_t)pit_uptime_seconds(); if(aux==9) return (int32_t)sys_usable_mb;
    if(aux==10) return (int32_t)sys_ram_mb; if(aux==11) return (int32_t)(hf/1024); if(aux==12) return (int32_t)(ht/1024);
    if(aux==13) return f32_mounted?(int32_t)(((uint64_t)f32_free_clusters()*f32_spc*512ULL)>>20):0;
    if(aux==14) return f32_mounted?(int32_t)(((uint64_t)f32_totclus*f32_spc*512ULL)>>20):0;
    if(aux==15) return wm_count_active(); return 0;
}

static void smk_tick_win(int id) {
    smk_win_t *w = &wins[id]; if (!w->active || !w->running || w->min || w->drag || w->resize) return;
    if (w->mode == 1) {
        if (w->ed_msg[0] && sasy_ticks >= w->ed_msgt) { w->ed_msg[0] = 0; w->ed_need = 1; }
        if (w->ed_need) { ed_draw(id); int cx,cy,cw,ch; wm_client(w,&cx,&cy,&cw,&ch); gfx_blit_rect(cx,cy,cw,ch); return; }
        if (focused_win == id && w->ed_cok && sasy_ticks - w->ed_lblink >= 25) {
            w->ed_lblink = sasy_ticks; w->ed_cvis ^= 1;
            gfx_fill_rect(G.back, w->ed_cx, w->ed_cy, 2, 18, 0x0B101E, 255);
            if (w->ed_pos < w->ed_len && w->ed_buf[w->ed_pos] >= 32) gfx_draw_char(G.back, w->ed_cx, w->ed_cy + 3, w->ed_buf[w->ed_pos], C_TEXT, 2);
            if (w->ed_cvis) gfx_fill_rect(G.back, w->ed_cx, w->ed_cy, 2, 18, C_ACCENT, 255);
            gfx_blit_rect(w->ed_cx, w->ed_cy, 12, 18);
        } return;
    }
    if (w->mode == 2) { if (w->cv_need) { paint_draw(id); int cx,cy,cw,ch; wm_client(w,&cx,&cy,&cw,&ch); gfx_blit_rect(cx,cy,cw,ch); } return; }
    if (w->mode == 3) { if (w->calc_need) { calc_draw(id); int cx,cy,cw,ch; wm_client(w,&cx,&cy,&cw,&ch); gfx_blit_rect(cx,cy,cw,ch); } return; }
    if (w->mode == 5) { if (fm_need) { fm_draw(id); int cx,cy,cw,ch; wm_client(w,&cx,&cy,&cw,&ch); gfx_blit_rect(cx,cy,cw,ch); } return; }
    if (w->mode == 6) { if (wb_need) { web_draw(id); int cx,cy,cw,ch; wm_client(w,&cx,&cy,&cw,&ch); gfx_blit_rect(cx,cy,cw,ch); } return; }
    if (w->mode == 5) { if (fm_need) { fm_draw(id); int cx,cy,cw,ch; wm_client(w,&cx,&cy,&cw,&ch); gfx_blit_rect(cx,cy,cw,ch); } return; }
    if (w->sleep_until && timer_ms() < w->sleep_until) return;
    w->sleep_until = 0;
    int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    int steps = 0;
    while (w->active && w->running && w->pc < w->code_n && steps++ < 3000) {
        smk_ins_t ins = w->code[w->pc++];
        switch (ins.op) {
            case OP_NUM: if (w->sp < SMK_STACK) w->stk[w->sp++] = ins.arg; break;
            case OP_VAR: if (w->sp < SMK_STACK) w->stk[w->sp++] = w->vars[ins.aux & 31]; break;
            case OP_SET: w->vars[ins.aux & 31] = w->sp > 0 ? w->stk[--w->sp] : 0; break;
            case OP_NEG: if (w->sp > 0) w->stk[w->sp - 1] = -w->stk[w->sp - 1]; break;
            case OP_NOT: if (w->sp > 0) w->stk[w->sp - 1] = !w->stk[w->sp - 1]; break;
            case OP_ADD: if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]+=b; } break;
            case OP_SUB: if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]-=b; } break;
            case OP_MUL: if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]*=b; } break;
            case OP_DIV: if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]=b?w->stk[w->sp-1]/b:0; } break;
            case OP_MOD: if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]=b?w->stk[w->sp-1]%b:0; } break;
            case OP_EQ:  if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]=(w->stk[w->sp-1]==b); } break;
            case OP_NE:  if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]=(w->stk[w->sp-1]!=b); } break;
            case OP_LT:  if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]=(w->stk[w->sp-1]<b); } break;
            case OP_LE:  if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]=(w->stk[w->sp-1]<=b); } break;
            case OP_GT:  if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]=(w->stk[w->sp-1]>b); } break;
            case OP_GE:  if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]=(w->stk[w->sp-1]>=b); } break;
            case OP_AND: if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]=(w->stk[w->sp-1]&&b); } break;
            case OP_OR:  if (w->sp >= 2) { int32_t b=w->stk[--w->sp]; w->stk[w->sp-1]=(w->stk[w->sp-1]||b); } break;
            case OP_JMP: w->pc = (uint32_t)ins.arg; break;
            case OP_JZ:  if ((w->sp > 0 ? w->stk[--w->sp] : 0) == 0) w->pc = (uint32_t)ins.arg; break;
            case OP_CALL: if (w->csp < 16) { w->cstk[w->csp++] = w->pc; w->pc = (uint32_t)ins.arg; } break;
            case OP_RET: if (w->csp > 0) w->pc = w->cstk[--w->csp]; else { w->running = 0; return; } break;
            case OP_ASET: if (w->sp >= 2) { int32_t v=w->stk[--w->sp], i=w->stk[--w->sp]; if(i>=0&&i<64) w->arr[i]=v; } break;
            case OP_AGET: if (w->sp >= 1) { int32_t i=w->stk[--w->sp]; w->vars[ins.aux&31]=(i>=0&&i<64)?w->arr[i]:0; } break;
            case OP_RAND: if (w->sp >= 1) { int32_t m=w->stk[--w->sp]; smk_rng=smk_rng*6364136223846793005ULL+1; w->stk[w->sp++]=m>0?(int32_t)((smk_rng>>32)%(uint32_t)m):0; } break;
            case OP_MATH: if (w->sp >= 1) { int32_t x=w->stk[--w->sp]; w->stk[w->sp++]=ins.aux==0?m_sin(x):ins.aux==1?m_cos(x):ins.aux==2?m_tan(x):ins.aux==3?m_sqrt(x):ins.aux==4?(x<0?-x:x):m_log10_x1000(x); } break;
            case OP_SYS: {
                int32_t v = smk_get_sys_val(w, ins.aux, cw, ch);
                if (w->sp < SMK_STACK) w->stk[w->sp++] = v; break;
            }
            case OP_WIN: {
                int32_t h=w->stk[--w->sp], wd=w->stk[--w->sp];
                if(wd>=200) w->rw=wd; if(h>=120) w->rh=h;
                w->rx=((int)G.width-w->rw)/2; w->ry=((int)G.height-w->rh)/2;
                s_copy(w->title, w->strs+ins.arg, 48); w_draw_frame(id, 1); wm_client(w,&cx,&cy,&cw,&ch); break;
            }
            case OP_CLR: w->btn_n=0; w->inp_n=0; if(w->frame_dirty) w_draw_frame(id,1); w_fill(w,cx,cy,cw,ch,(uint32_t)w->stk[--w->sp],255); break;
            case OP_RECT: { uint32_t c=(uint32_t)w->stk[--w->sp]; int h=w->stk[--w->sp],wd=w->stk[--w->sp],y=w->stk[--w->sp],x=w->stk[--w->sp]; w_fill(w,cx+x,cy+y,wd,h,c,255); break; }
            case OP_RRECT:{ uint32_t c=(uint32_t)w->stk[--w->sp]; int r=w->stk[--w->sp],h=w->stk[--w->sp],wd=w->stk[--w->sp],y=w->stk[--w->sp],x=w->stk[--w->sp]; w_rrect(w,cx+x,cy+y,wd,h,r,c); break; }
            case OP_BORDER:{ uint32_t c=(uint32_t)w->stk[--w->sp]; int r=w->stk[--w->sp],h=w->stk[--w->sp],wd=w->stk[--w->sp],y=w->stk[--w->sp],x=w->stk[--w->sp]; w_border(w,cx+x,cy+y,wd,h,r,c); break; }
            case OP_LINE: { uint32_t c=(uint32_t)w->stk[--w->sp]; int y1=w->stk[--w->sp],x1=w->stk[--w->sp],y0=w->stk[--w->sp],x0=w->stk[--w->sp]; w_line(w,cx+x0,cy+y0,cx+x1,cy+y1,c); break; }
            case OP_CIRCLE:{ uint32_t c=(uint32_t)w->stk[--w->sp]; int r=w->stk[--w->sp],y=w->stk[--w->sp],x=w->stk[--w->sp]; w_circle(w,cx+x,cy+y,r,c); break; }
            case OP_TEXT: { int sc=w->stk[--w->sp]; uint32_t c=(uint32_t)w->stk[--w->sp]; int y=w->stk[--w->sp],x=w->stk[--w->sp]; w_text(w,cx+x,cy+y,w->strs+ins.arg,c,sc); break; }
            case OP_TEXTV:{
                int sc=w->stk[--w->sp]; uint32_t c=(uint32_t)w->stk[--w->sp]; int y=w->stk[--w->sp],x=w->stk[--w->sp]; char b[24];
                if(ins.aux==1) w_text(w,cx+x,cy+y,w->svars[ins.arg&7],c,sc);
                else if(ins.aux==2){ u64_str((uint64_t)smk_get_sys_val(w,ins.arg,cw,ch),b); w_text(w,cx+x,cy+y,b,c,sc); }
                else { u64_str((uint64_t)w->vars[ins.arg&31],b); w_text(w,cx+x,cy+y,b,c,sc); }
                break;
            }
            case OP_BTN:  { uint32_t fg=(uint32_t)w->stk[--w->sp],bg=(uint32_t)w->stk[--w->sp]; int h=w->stk[--w->sp],wd=w->stk[--w->sp],y=w->stk[--w->sp],x=w->stk[--w->sp],bid=w->stk[--w->sp];
                if(w->btn_n<SMK_MAX_BTNS){ smk_btn_t *b=&w->btns[w->btn_n++]; b->id=bid; b->x=x; b->y=y; b->w=wd; b->h=h; s_copy(b->lbl,w->strs+ins.arg,24); int hv=(w->mx>=x&&w->my>=y&&w->mx<x+wd&&w->my<y+h); w_rrect(w,cx+x,cy+y,wd,h,7,hv?lerp_rgb(bg,0xFFFFFF,45):bg); w_text(w,cx+x+12,cy+y+(h-14)/2,b->lbl,fg,2); } break; }
            case OP_INP:  { int h=w->stk[--w->sp],wd=w->stk[--w->sp],y=w->stk[--w->sp],x=w->stk[--w->sp],bid=w->stk[--w->sp],sv=ins.aux&7;
                if(w->inp_n<SMK_MAX_INPS) w->inps[w->inp_n++]=(smk_inp_t){bid,x,y,wd,h,sv}; w_rrect(w,cx+x,cy+y,wd,h,6,0x0A1020); w_border(w,cx+x,cy+y,wd,h,6,w->focus_inp==sv?C_ACCENT:C_DIM); w_text(w,cx+x+8,cy+y+(h-14)/2,w->svars[sv],C_TEXT,2); break; }
            case OP_EDITOR: w->mode=1; w->ed_need=1; return;
            case OP_CANVAS: w->mode=2; w->cv_need=1; paint_draw(id); gfx_blit_rect(cx,cy,cw,ch); return;
            case OP_SCICALC: w->mode=3; w->calc_need=1; calc_draw(id); gfx_blit_rect(cx,cy,cw,ch); return;
            case OP_FILEMGR: w->mode=5; fm_open(id); fm_draw(id); gfx_blit_rect(cx,cy,cw,ch); return;
            case OP_SSET: s_copy(w->svars[ins.aux&7], w->strs+ins.arg, 256); break;
            case OP_FS_R: if(f32_mounted){ f32_meta_t m; if(f32_find(f32_cwd,w->strs+ins.arg,&m)){ uint32_t g=0; uint8_t *d=f32_read_alloc(f32_entry_clus(m.raw),rd32(m.raw+28),&g); if(d){ s_copy(w->svars[ins.aux&7],(char*)d,256); kfree(d); } } } break;
            case OP_FS_W: if(f32_mounted && !sys_is_bin_dir(f32_cwd)){ f32_write_stream(w->strs+ins.arg,(uint8_t*)w->svars[ins.aux&7],(uint32_t)s_len(w->svars[ins.aux&7]),0); } break;
            case OP_HTTP: if(net_ready){ uint32_t ip=0,g=0; const char *h=w->strs+ins.arg,*p=h+s_len(h)+1; if(parse_ip(h,&ip)||net_dns_query(h,&ip)){ uint8_t *b=kmalloc(4096); if(b){ net_http_get(h,ip,p,b,255,&g); b[g]=0; s_copy(w->svars[ins.aux&7],(char*)b,256); kfree(b); } } } break;
            case OP_SLEEP: w->sleep_until = timer_ms() + (uint64_t)(w->sp>0?w->stk[--w->sp]:0);
                if(w->frame_blit){gfx_blit_rect(w->wx,w->wy,w->ww,w->wh);w->frame_blit=0;} else gfx_blit_rect(cx,cy,cw,ch); w->clicked=0; return;
            case OP_FRAME:
                if(w->frame_blit){gfx_blit_rect(w->wx,w->wy,w->ww,w->wh);w->frame_blit=0;} else gfx_blit_rect(cx,cy,cw,ch); w->clicked=0; w->last_key=0; return;
            case OP_EXIT: w->running=0; draw_footer(1); return;
            default: break;
        }
    }
    if(w->frame_blit){gfx_blit_rect(w->wx,w->wy,w->ww,w->wh);w->frame_blit=0;} else gfx_blit_rect(cx,cy,cw,ch);
}

static void smk_tick_all(void) {
    for (int i = 0; i < z_cnt; i++) smk_tick_win(z_ord[i]);
}

static int smk_dock_mouse(int mx, int my, int press) {
    int fy = wh - ftr_h;
    if (my < fy || my >= wh) { if (smk_dock_hov != -1) { smk_dock_hov = -1; draw_footer(1); } return 0; }
    int nh = -1;
    for (int i = 0; i < MAX_WINS; i++) if (wins[i].active && wins[i].bg_w > 0 && mx >= wins[i].bg_x && mx < wins[i].bg_x + wins[i].bg_w) { nh = -(i + 2); break; }
    if (nh == -1) for (int i = 0; i < smk_app_cnt; i++) if (smk_apps[i].w > 0 && mx >= smk_apps[i].x && mx < smk_apps[i].x + smk_apps[i].w) { nh = i; break; }
    if (nh != smk_dock_hov) { smk_dock_hov = nh; draw_footer(1); }
    if (press && nh <= -2) {
        int id = (-nh) - 2;
        if (wins[id].min) wm_restore(id);
        else if (focused_win == id) wm_min(id);
        else wm_set_focus(id);
        return 1;
    }
    if (press && nh >= 0) {
        uint32_t bl = 0; uint8_t *bin = f32_read_alloc(smk_apps[nh].clus, smk_apps[nh].size, &bl);
        if (bin) { wm_load_bin(bin, bl, smk_apps[nh].name); kfree(bin); }
        return 1;
    }
    gfx_cursor_update(mx, my, nh != -1 ? CURSOR_HAND : CURSOR_ARROW); return 1;
}

static int wm_mouse_dispatch(int mx, int my, int ld, int press, int rel, int dz) {
    for (int i = 0; i < z_cnt; i++) {
        int id = z_ord[i]; smk_win_t *w = &wins[id];
        if (!w->active || (!w->drag && !w->resize)) continue;
        if (rel) { w->drag = 0; w->resize = 0; if (w->drag_buf) { kfree(w->drag_buf); w->drag_buf = NULL; } w->ed_need = 1; w->cv_need = 1; w->calc_need = 1; return 1; }
        int ox = w->wx - 2, oy = w->wy - 2, ow = w->ww + 10, oh = w->wh + 14;
        if (w->resize) {
            int nw = mx - w->wx, nh = my - w->wy;
            if (nw < 260) nw = 260; if (nh < 180) nh = 180;
            if (w->wx + nw > (int)G.width) nw = (int)G.width - w->wx;
            if (w->wy + nh > (int)G.height - ftr_h) nh = (int)G.height - ftr_h - w->wy;
            if (nw != w->ww || nh != w->wh) {
                w->ww = nw; w->wh = nh; w->rw = nw; w->rh = nh;
                int ux = ox, uy = oy, uw = (ow > nw + 10 ? ow : nw + 10), uh = (oh > nh + 14 ? oh : nh + 14);
                wm_composite_rect(ux, uy, uw, uh);
            }
            gfx_cursor_update(mx, my, CURSOR_HAND); return 1;
        }
        int nwx = mx - w->dox, nwy = my - w->doy;
        if (nwx < 0) nwx = 0; if (nwy < hdr_h + 1) nwy = hdr_h + 1;
        if (nwx + w->ww > (int)G.width) nwx = (int)G.width - w->ww;
        if (nwy + w->wh > (int)G.height - ftr_h) nwy = (int)G.height - ftr_h - w->wh;
        if (nwx != w->wx || nwy != w->wy) {
            w->wx = nwx; w->wy = nwy;
            int nx = w->wx - 2, ny = w->wy - 2, nw = w->ww + 10, nh = w->wh + 14;
            int ux = ox < nx ? ox : nx, uy = oy < ny ? oy : ny;
            int ux2 = (ox + ow) > (nx + nw) ? (ox + ow) : (nx + nw), uy2 = (oy + oh) > (ny + nh) ? (oy + oh) : (ny + nh);
            wm_composite_rect(ux, uy, ux2 - ux, uy2 - uy);
        }
        gfx_cursor_update(mx, my, CURSOR_ARROW); return 1;
    }

    int hit = -1;
    for (int i = z_cnt - 1; i >= 0; i--) {
        int id = z_ord[i]; smk_win_t *w = &wins[id];
        if (w->active && !w->min && mx >= w->wx && my >= w->wy && mx < w->wx + w->ww && my < w->wy + w->wh) {
            hit = id; break;
        }
    }

    if (hit < 0) {
        for (int i = 0; i < MAX_WINS; i++) if (wins[i].active) {
            wins[i].mdown = 0;
            if (wins[i].btn_hov) { wins[i].btn_hov = 0; if (!wins[i].min) w_draw_tbtns(&wins[i], 1); }
        }
        if (press && my >= hdr_h && my < wh - ftr_h) wm_set_focus(-1);
        return 0;
    }

    smk_win_t *w = &wins[hit];
    if (press && focused_win != hit) wm_set_focus(hit);

    int mn, mx_b, cl, by; wm_btn_rects(w, &mn, &mx_b, &cl, &by);
    int oh = w->btn_hov;
    w->btn_hov = (my >= by && my < by + 22) ? (mx >= cl && mx < cl + 22 ? 3 : mx >= mx_b && mx < mx_b + 22 ? 2 : mx >= mn && mx < mn + 22 ? 1 : 0) : 0;
    if (w->btn_hov != oh) w_draw_tbtns(w, 1);
    if (press && w->btn_hov == 3) { wm_close(hit); return 1; }
    if (press && w->btn_hov == 2) { wm_toggle_max(hit); return 1; }
    if (press && w->btn_hov == 1) { wm_min(hit); return 1; }

    int over_rsz = (!w->max && mx >= w->wx + w->ww - 16 && my >= w->wy + w->wh - 16);
    if (press && over_rsz) { w->resize = 1; return 1; }
    if (press && !w->max && my < w->wy + smk_tbar_h) { w->drag = 1; w->dox = mx - w->wx; w->doy = my - w->wy; return 1; }

    int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    w->mx = mx - cx; w->my = my - cy; w->mdown = ld;

    if (w->mode == 1) {
        if (dz) { w->ed_scroll += (dz > 0 ? 2 : -2); if (w->ed_scroll < 0) w->ed_scroll = 0; w->ed_need = 1; }
        if (press && my >= cy + 4 && my < cy + 26) {
            if (mx >= cx + 8 && mx < cx + 72) { ed_save(w); w->ed_need = 1; return 1; }
            if (mx >= cx + 78 && mx < cx + 150) { wm_close(hit); return 1; }
            static const char syms[9] = "\"{}#!$()"; int sx = cx + cw - 232;
            if (mx >= sx && mx < sx + 224 && (mx - sx) % 28 < 24) { ed_key(hit, (uint16_t)(uint8_t)syms[(mx - sx) / 28]); return 1; }
        }
        if (press && my >= cy + 32 && my < cy + ch - 24) {
            int tl = w->ed_scroll + (my - (cy + 36)) / 20, tc = (mx - (cx + 52)) / 12; if (tc < 0) tc = 0;
            int l = 0; uint32_t p = 0; while (p < w->ed_len && l < tl) if (w->ed_buf[p++] == '\n') l++;
            int c = 0; while (p < w->ed_len && w->ed_buf[p] != '\n' && c < tc) { p++; c++; }
            w->ed_pos = p; w->ed_cvis = 1; w->ed_need = 1;
        }
    } else if (w->mode == 2) {
        if (press && my >= cy + 5 && my < cy + 33) {
            for (int i = 0; i < 7; i++) if (mx >= cx + 10 + i * 32 && mx < cx + 34 + i * 32) { w->cv_col = p_cols[i]; w->cv_need = 1; }
            if (mx >= cx + 250 && mx < cx + 278 && w->cv_brush > 1) { w->cv_brush--; w->cv_need = 1; }
            if (mx >= cx + 312 && mx < cx + 340 && w->cv_brush < 16) { w->cv_brush++; w->cv_need = 1; }
            if (mx >= cx + 354 && mx < cx + 432 && w->cv_buf) { for (int i = 0; i < w->cv_w * w->cv_h; i++) w->cv_buf[i] = 0x0B101E; w->cv_need = 1; }
        } else if (ld && my >= cy + 39) {
            int px = mx - cx, py = my - (cy + 39);
            paint_dot(w, px, py);
            if (w->cv_last) {
                int steps = 12;
                for (int s = 1; s < steps; s++) paint_dot(w, w->cv_lx + ((px - w->cv_lx) * s) / steps, w->cv_ly + ((py - w->cv_ly) * s) / steps);
            }
            w->cv_lx = px; w->cv_ly = py; w->cv_last = 1; w->cv_need = 1;
        } else if (rel || !ld) w->cv_last = 0;
    } else if (w->mode == 5) { fm_mouse(hit, mx, my, press, dz);
    } else if (w->mode == 5) { fm_mouse(hit, mx, my, press, dz);
    } else if (w->mode == 6) { web_mouse(hit, mx, my, press, dz);
    } else if (w->mode == 3 && press && my >= cy + 96) {
        int pw = cw - 24, bw = (pw - 18) / 4, bh = (ch - 126) / 7; if (bh < 32) bh = 32;
        int col = (mx - (cx + 12)) / (bw + 6), row = (my - (cy + 96)) / (bh + 4);
        if (col >= 0 && col < 4 && row >= 0 && row < 7) calc_press(w, calc_keys[row * 4 + col]);
    } else if (press) {
        for (int i = 0; i < w->btn_n; i++) { smk_btn_t *b = &w->btns[i]; if (w->mx >= b->x && w->my >= b->y && w->mx < b->x + b->w && w->my < b->y + b->h) w->clicked = b->id; }
        w->focus_inp = -1;
        for (int i = 0; i < w->inp_n; i++) { smk_inp_t *ip = &w->inps[i]; if (w->mx >= ip->x && w->my >= ip->y && w->mx < ip->x + ip->w && w->my < ip->y + ip->h) w->focus_inp = ip->sv; }
    }

    int shape = (over_rsz || w->btn_hov) ? CURSOR_HAND : (w->mode == 1 && my >= cy + 32 ? CURSOR_IBEAM : CURSOR_ARROW);
    gfx_cursor_update(mx, my, shape);
    return 1;
}

static void wm_key_dispatch(uint16_t k) {
    if (k == KEY_ALT_TAB) { wm_alt_tab(); return; }
    if (focused_win < 0 || !wins[focused_win].active || wins[focused_win].min) return;
    smk_win_t *w = &wins[focused_win];
    if (w->mode == 1) { ed_key(focused_win, k); return; }
    if (w->mode == 5) { fm_key(focused_win, k); return; }
    if (w->mode == 6) { web_key(focused_win, k); return; }
    if (w->mode == 5) { fm_key(focused_win, k); return; }
    if (w->mode == 3) {
        if (k == '\n' || k == '\r' || k == '=') calc_press(w, "=");
        else if (k == '\b') calc_press(w, "<-");
        else if (k == 'c' || k == 'C') calc_press(w, "C");
        else if ((k >= '0' && k <= '9') || k == '+' || k == '-' || k == '*' || k == '/' || k == '%' || k == '(' || k == ')' || k == '^') { char t[2] = {(char)k, 0}; calc_press(w, t); }
        return;
    }
    if (k == 27) { wm_close(focused_win); return; }
    if (w->focus_inp >= 0) {
        char *s = w->svars[w->focus_inp]; size_t l = s_len(s);
        if (k == '\b' && l > 0) s[l - 1] = 0; else if (k >= 32 && k <= 126 && l + 1 < 255) { s[l] = (char)k; s[l + 1] = 0; }
        return;
    }
    w->last_key = (int)k;
}

static int cmd_smaker_compile(const char *args) {
    char srcf[64], opt[8], outf[64];
    const char *r = next_w(args, srcf, 64); r = next_w(r, opt, 8); next_w(r, outf, 64);
    if (!*srcf || !s_eq(opt, "-o") || !*outf) { t_ln("Usage: smaker <file.sm> -o <out>", C_ERR); return 0; }
    if (!f32_mounted) { t_ln("No FAT32 disk.", C_ERR); return 0; }
    f32_meta_t m; if (!f32_find(f32_cwd, srcf, &m)) { t_ln("Source not found.", C_ERR); return 0; }
    uint32_t sl = 0; uint8_t *src = f32_read_alloc(f32_entry_clus(m.raw), rd32(m.raw + 28), &sl); if (!src) return 0;
    char err[64] = {0}; int ok = smaker_compile((char *)src, err, 64); kfree(src);
    if (!ok) { t_puts("smaker error ", C_ERR); t_ln(err, C_TEXT); return 0; }
    smk_hdr_t h = { {'S','M','K','1'}, 1, 0, cmp_cn * (uint32_t)sizeof(smk_ins_t), cmp_sn };
    uint32_t tot = (uint32_t)sizeof(h) + h.code_len + h.str_len;
    uint8_t *bin = (uint8_t *)kmalloc(tot); if (!bin) return 0;
    memcpy(bin, &h, sizeof(h)); memcpy(bin + sizeof(h), cmp_code, h.code_len); memcpy(bin + sizeof(h) + h.code_len, cmp_strs, h.str_len);
    int wr = f32_write_stream(outf, bin, tot, 0); kfree(bin);
    if (wr) { ahci_flush(); smk_scan_apps(); draw_footer(1); char nb[16]; u64_str(tot, nb); t_puts("Compiled ", C_OK); t_puts(outf, C_TEXT); t_puts(" (", C_DIM); t_puts(nb, C_ACCENT); t_ln("B)", C_DIM); return 1; }
    t_ln("Write failed.", C_ERR); return 0;
}

static int cmd_smk_run(const char *name) {
    if (!f32_mounted) { t_ln("No FAT32 disk.", C_ERR); return 0; }
    f32_meta_t m; int ok = f32_find(f32_cwd, name, &m);
    if (!ok && sys_bin_clus) ok = f32_find(sys_bin_clus, name, &m);
    if (!ok && sys_home_sasy_clus) ok = f32_find(sys_home_sasy_clus, name, &m);
    if (!ok) return 0;
    uint32_t bl = 0; uint8_t *bin = f32_read_alloc(f32_entry_clus(m.raw), rd32(m.raw + 28), &bl); if (!bin) return 0;
    int ran = 0;
    if (bl >= 4 && memcmp(bin, "SMK1", 4) == 0) {
        ran = wm_load_bin(bin, bl, name);
    } else {
        /* Pure flat x86_64 machine code generated by FASM */
        typedef int64_t (*x86_fn)(void);
        x86_fn code = (x86_fn)(uintptr_t)bin;
        t_puts("Executing x86_64 native binary: ", C_DIM); t_ln(name, C_ACCENT);
        int64_t ret = code();
        char rb[24]; i64_to_str(ret, rb);
        t_puts("Program returned RAX = ", C_OK); t_ln(rb, C_TEXT);
        ran = 1;
    }
    kfree(bin);
    return ran;
}

static void apps_compile_seed(const char *name, const char *src) {
    if (!sys_bin_clus || f32_find(sys_bin_clus, name, NULL)) return;
    char err[64]; if (!smaker_compile(src, err, 64)) return;
    smk_hdr_t h = { {'S','M','K','1'}, 1, 0, cmp_cn * (uint32_t)sizeof(smk_ins_t), cmp_sn };
    uint32_t tot = (uint32_t)sizeof(h) + h.code_len + h.str_len;
    uint8_t *bin = (uint8_t *)kmalloc(tot); if (!bin) return;
    memcpy(bin, &h, sizeof(h)); memcpy(bin + sizeof(h), cmp_code, h.code_len); memcpy(bin + sizeof(h) + h.code_len, cmp_strs, h.str_len);
    f32_write_in(sys_bin_clus, name, bin, tot); kfree(bin);
}

#include "filemgr.h"
#include "filemgr.h"
#endif
