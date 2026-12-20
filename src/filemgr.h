#ifndef SASY_FILEMGR_H
#define SASY_FILEMGR_H

#define FM_MAX 64
typedef struct {
    char name[48];
    uint32_t clus, size;
    uint8_t is_dir, ftype; /* 0=file 1=dir 2=SMK1 3=SBIN 4=.sm 5=text */
    f32_meta_t meta;
} fm_ent_t;

static fm_ent_t fm_ents[FM_MAX];
static int fm_cnt = 0, fm_sel = -1, fm_hov = -1, fm_scroll = 0, fm_need = 1;
static int fm_mode = 0; /* 0=FAT32 1=/ext root 2=/ext/<vol> 3=/home/emu */
static uint32_t fm_clus = 0, fm_pclus[12]; static char fm_pnames[12][32]; static int fm_depth = 0;
static int fm_ext_vol = -1; static uint32_t fm_ext_cwd = 0, fm_epclus[12]; static char fm_epnames[12][32]; static int fm_edepth = 0;
static int fm_last_idx = -1; static uint64_t fm_last_tick = 0;
static int fm_in_mode = 0, fm_in_len = 0; static char fm_in_buf[44], fm_msg[48]; static uint64_t fm_msg_t = 0;

static void fm_say(const char *s) { s_copy(fm_msg, s, 48); fm_msg_t = sasy_ticks + 120; fm_need = 1; }

static int fm_has_ext(const char *name, const char *ext) {
    size_t nl = s_len(name), el = s_len(ext);
    if (nl < el) return 0;
    for (size_t i = 0; i < el; i++) {
        char a = name[nl - el + i], b = ext[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return 0;
    }
    return 1;
}

static void fm_fmt_size(uint32_t sz, char out[16]) {
    char nb[16]; out[0] = 0;
    if (sz < 1024U) { u64_str(sz, nb); s_cat(out, nb, 16); s_cat(out, " B", 16); }
    else if (sz < 1048576U) { u64_str(sz / 1024U, nb); s_cat(out, nb, 16); s_cat(out, " KB", 16); }
    else { u64_str(sz / 1048576U, nb); s_cat(out, nb, 16); s_cat(out, " MB", 16); }
}

static void fm_cur_path(char *out, size_t max) {
    if (fm_mode == 1) { s_copy(out, "/ext", max); return; }
    if (fm_mode == 2 && fm_ext_vol >= 0) {
        s_copy(out, "/ext/", max); s_cat(out, ext_vols[fm_ext_vol].name, max);
        for (int i = 0; i < fm_edepth; i++) { s_cat(out, "/", max); s_cat(out, fm_epnames[i], max); }
        return;
    }
    if (fm_mode == 3) { emu_path_str(out, max); return; }
    if (fm_depth == 0) { s_copy(out, "/", max); return; }
    out[0] = 0; for (int i = 0; i < fm_depth; i++) { s_cat(out, "/", max); s_cat(out, fm_pnames[i], max); }
}

static void fm_classify(fm_ent_t *e, int on_sys_f32) {
    if (e->is_dir) { e->ftype = 1; return; }
    if (on_sys_f32 && e->size >= 16 && e->clus >= 2) {
        uint8_t sec[512];
        if (ahci_read(f32_clus_lba(e->clus), sec)) {
            if (memcmp(sec, "SMK1", 4) == 0) { e->ftype = 2; return; }
            if (memcmp(sec, "SBIN", 4) == 0) { e->ftype = 3; return; }
        }
    }
    if (fm_has_ext(e->name, ".sm")) { e->ftype = 4; return; }
    if (fm_has_ext(e->name, ".txt") || fm_has_ext(e->name, ".cfg") ||
        fm_has_ext(e->name, ".md")  || fm_has_ext(e->name, ".html")) { e->ftype = 5; return; }
    e->ftype = 0;
}

static void fm_add_cb(const f32_meta_t *m, void *v) {
    (void)v; if (fm_cnt >= FM_MAX) return;
    if (m->name[0] == '.' && (m->name[1] == 0 || (m->name[1] == '.' && m->name[2] == 0))) return;
    fm_ent_t *e = &fm_ents[fm_cnt++]; memset(e, 0, sizeof(*e));
    s_copy(e->name, m->name, 48); e->clus = f32_entry_clus(m->raw); e->size = rd32(m->raw + 28);
    e->is_dir = (m->raw[11] & 0x10) != 0; e->meta = *m;
    fm_classify(e, fm_mode == 0);
}

static void fm_sort(void) {
    /* Folders first, then files alphabetically */
    for (int i = 0; i < fm_cnt - 1; i++) {
        for (int j = i + 1; j < fm_cnt; j++) {
            int swap = 0;
            if (fm_ents[j].is_dir && !fm_ents[i].is_dir) swap = 1;
            else if (fm_ents[j].is_dir == fm_ents[i].is_dir) {
                const char *a = fm_ents[i].name, *b = fm_ents[j].name;
                while (*a && *b && *a == *b) { a++; b++; }
                char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
                char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
                if (cb < ca) swap = 1;
            }
            if (swap) { fm_ent_t tmp = fm_ents[i]; fm_ents[i] = fm_ents[j]; fm_ents[j] = tmp; }
        }
    }
}

static void fm_refresh(void) {
    fm_cnt = 0; fm_sel = -1; fm_hov = -1; fm_scroll = 0; fm_need = 1;
    if (fm_mode == 1) {
        for (int i = 0; i < ext_cnt && fm_cnt < FM_MAX; i++) {
            fm_ent_t *e = &fm_ents[fm_cnt++]; memset(e, 0, sizeof(*e));
            s_copy(e->name, ext_vols[i].name, 48); e->clus = (uint32_t)i; e->is_dir = 1; e->ftype = 1;
        }
    } else if (fm_mode == 2 && fm_ext_vol >= 0) {
        ext_iter_dir(&ext_vols[fm_ext_vol], fm_ext_cwd, fm_add_cb, NULL);
    } else if (fm_mode == 3 && emu_nodes) {
        for (int i = 1; i < EMU_MAX && fm_cnt < FM_MAX; i++) if (emu_nodes[i].used && emu_nodes[i].parent == emu_cwd) {
            fm_ent_t *e = &fm_ents[fm_cnt++]; memset(e, 0, sizeof(*e));
            s_copy(e->name, emu_nodes[i].name, 48); e->clus = (uint32_t)i; e->size = emu_nodes[i].size;
            e->is_dir = emu_nodes[i].is_dir; fm_classify(e, 0);
        }
    } else if (f32_mounted) {
        if (fm_depth == 0) {
            fm_ent_t *e = &fm_ents[fm_cnt++]; memset(e, 0, sizeof(*e));
            s_copy(e->name, "ext", 48); e->clus = 0xFFFFFFFFU; e->is_dir = 1; e->ftype = 1;
        }
        f32_iter_dir(fm_clus, fm_add_cb, NULL);
    }
    fm_sort();
}

static void fm_go_path(const char *path) {
    if (s_eq(path, "/ext")) { fm_mode = 1; fm_ext_vol = -1; fm_refresh(); return; }
    if (s_eq(path, "/home/emu")) { if (!emu_active) emu_enter(); fm_mode = 3; emu_cwd = 0; fm_refresh(); return; }
    if (!f32_mounted) return;
    fm_mode = 0; fm_clus = f32_root; fm_depth = 0;
    const char *p = path; if (*p == '/') p++;
    while (*p) {
        char seg[32]; int i = 0; while (*p && *p != '/' && i < 31) seg[i++] = *p++; seg[i] = 0; while (*p == '/') p++;
        if (!i) continue; f32_meta_t m;
        if (f32_find(fm_clus, seg, &m) && (m.raw[11] & 0x10)) {
            uint32_t nc = f32_entry_clus(m.raw); if (nc < 2) nc = f32_root;
            fm_clus = nc; if (fm_depth < 12) { fm_pclus[fm_depth] = nc; s_copy(fm_pnames[fm_depth], m.name, 32); fm_depth++; }
        }
    }
    fm_refresh();
}

static void fm_open(int id) {
    (void)id; fm_in_mode = 0; fm_in_len = 0; fm_in_buf[0] = 0; fm_msg[0] = 0;
    fm_go_path(emu_active ? "/home/emu" : "/home/sasy");
}

static void fm_draw_icon(const smk_win_t *w, int x, int y, uint8_t ft) {
    if (ft == 1) { /* Folder */
        w_rrect(w, x, y + 2, 9, 5, 1, 0xF59E0B);
        w_rrect(w, x, y + 5, 18, 12, 3, 0xFBBF24);
        w_fill(w, x + 2, y + 10, 14, 1, 0xFEF3C7, 140);
    } else if (ft == 2) { /* SMK1 App */
        w_rrect(w, x + 1, y + 2, 16, 16, 4, 0x0EA5E9);
        w_rrect(w, x + 5, y + 6, 8, 8, 2, 0x070B17);
    } else if (ft == 3) { /* SBIN system command */
        w_rrect(w, x + 1, y + 2, 16, 16, 4, 0x475569);
        w_fill(w, x + 5, y + 9, 8, 2, 0x38BDF8, 255);
    } else if (ft == 4) { /* .sm source */
        w_rrect(w, x + 2, y + 1, 14, 18, 3, 0x6D28D9);
        w_fill(w, x + 5, y + 6, 8, 2, 0xE9D5FF, 220);
        w_fill(w, x + 5, y + 11, 6, 2, 0xC4B5FD, 220);
    } else if (ft == 5) { /* text / cfg */
        w_rrect(w, x + 2, y + 1, 14, 18, 3, 0x059669);
        w_fill(w, x + 5, y + 6, 8, 2, 0xD1FAE5, 220);
        w_fill(w, x + 5, y + 11, 8, 2, 0xA7F3D0, 200);
    } else { /* generic file */
        w_rrect(w, x + 2, y + 1, 14, 18, 3, 0x64748B);
        w_fill(w, x + 5, y + 6, 8, 2, 0xE2E8F0, 180);
    }
}

static void fm_draw(int id) {
    smk_win_t *w = &wins[id]; int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    /* Top Fluent toolbar */
    w_fill(w, cx, cy, cw, 44, 0x111A2E, 255);
    w_fill(w, cx, cy + 44, cw, 1, C_BORDER_A, 85);
    w_rrect(w, cx + 10, cy + 8, 30, 28, 7, 0x1E293B); w_text(w, cx + 19, cy + 15, "<", C_TEXT, 2);
    w_rrect(w, cx + 46, cy + 8, 30, 28, 7, 0x1E293B); w_text(w, cx + 55, cy + 15, "/", C_ACCENT, 2);
    w_rrect(w, cx + 82, cy + 8, 30, 28, 7, 0x1E293B); w_text(w, cx + 91, cy + 15, "R", C_OK, 2);

    int abx = cx + 120, abw = cw - 418; if (abw < 100) abw = 100;
    w_rrect(w, abx, cy + 8, abw, 28, 7, 0x0A1020);
    w_border(w, abx, cy + 8, abw, 28, 7, fm_in_mode ? C_ACCENT : 0x2B3B5C);
    if (fm_in_mode) {
        char prm[72]; s_copy(prm, fm_in_mode==1?"File: ":fm_in_mode==2?"Dir: ":"Rename: ", 72); s_cat(prm, fm_in_buf, 72);
        w_text(w, abx + 10, cy + 15, prm, C_WARN, 2);
    } else {
        char path[96]; fm_cur_path(path, sizeof(path));
        w_text(w, abx + 10, cy + 15, path, C_TEXT, 2);
    }

    int bx = cx + cw - 288;
    w_rrect(w, bx,       cy + 8, 66, 28, 7, 0x142C2B); w_text(w, bx + 11,  cy + 18, "+File", C_OK, 1);
    w_rrect(w, bx + 72,  cy + 8, 62, 28, 7, 0x162640); w_text(w, bx + 84,  cy + 18, "+Dir",  C_ACCENT, 1);
    w_rrect(w, bx + 140, cy + 8, 68, 28, 7, 0x241F3B); w_text(w, bx + 153, cy + 18, "Rename", C_ACCENT2, 1);
    w_rrect(w, bx + 214, cy + 8, 66, 28, 7, 0x351B28); w_text(w, bx + 228, cy + 18, "Delete", C_ERR, 1);

    /* Left Quick Access Sidebar */
    int sbw = 178, ay = cy + 45, ah = ch - 73;
    w_fill(w, cx, ay, sbw, ah, 0x0E1526, 255);
    w_fill(w, cx + sbw, ay, 1, ah, 0x263554, 150);
    w_text(w, cx + 16, ay + 14, "QUICK ACCESS", C_DIM, 1);
    static const char *sbl[6] = { "Home", "Root (/)", "System", "Bin", "External", "Sandbox" };
    static const uint32_t sbc[6] = { 0x38BDF8, 0x94A3B8, 0xFBBF24, 0xA78BFA, 0x34D399, 0xFB923C };
    for (int i = 0; i < 6; i++) {
        int ry = ay + 36 + i * 34;
        int act = (i==0 && fm_mode==0 && fm_clus==sys_home_sasy_clus) || (i==1 && fm_mode==0 && fm_depth==0) ||
                  (i==2 && fm_mode==0 && fm_clus==sys_system_clus)    || (i==3 && fm_mode==0 && fm_clus==sys_bin_clus) ||
                  (i==4 && (fm_mode==1 || fm_mode==2))                || (i==5 && fm_mode==3);
        if (act) { w_rrect(w, cx + 8, ry, sbw - 16, 28, 7, 0x1B2945); w_fill(w, cx + 8, ry + 6, 3, 16, sbc[i], 255); }
        w_rrect(w, cx + 18, ry + 9, 10, 10, 3, sbc[i]);
        w_text(w, cx + 36, ry + 10, sbl[i], act ? 0xFFFFFF : C_TEXT, 1);
    }

    /* Main File Table */
    int lx = cx + sbw + 1, lw = cw - sbw - 1, rh = 30;
    w_fill(w, lx, ay, lw, ah, 0x0B101E, 255);
    w_fill(w, lx, ay, lw, 26, 0x131D33, 255);
    w_fill(w, lx, ay + 26, lw, 1, 0x263554, 150);
    w_text(w, lx + 40, ay + 9, "NAME", C_DIM, 1);
    w_text(w, lx + lw - 190, ay + 9, "TYPE", C_DIM, 1);
    w_text(w, lx + lw - 86, ay + 9, "SIZE", C_DIM, 1);

    int vis = (ah - 27) / rh; if (vis < 1) vis = 1;
    int max_s = fm_cnt > vis ? fm_cnt - vis : 0; if (fm_scroll > max_s) fm_scroll = max_s;
    int rw_use = (fm_cnt > vis) ? lw - 16 : lw - 8;
    for (int i = 0; i < vis; i++) {
        int idx = fm_scroll + i; if (idx >= fm_cnt) break;
        fm_ent_t *e = &fm_ents[idx]; int ry = ay + 28 + i * rh;
        if (idx == fm_sel) { w_rrect(w, lx + 6, ry + 1, rw_use, rh - 2, 6, 0x1B3B5E); w_border(w, lx + 6, ry + 1, rw_use, rh - 2, 6, C_ACCENT); }
        else if (idx == fm_hov) w_rrect(w, lx + 6, ry + 1, rw_use, rh - 2, 6, 0x162035);
        fm_draw_icon(w, lx + 14, ry + 5, e->ftype);
        char tr[34]; s_copy(tr, e->name, 33);
        w_text(w, lx + 40, ry + 8, tr, e->ftype==1?0xFDE68A:e->ftype==2?C_ACCENT:e->ftype==4?0xDDD6FE:C_TEXT, 2);
        const char *tp = e->ftype==1?"Folder":e->ftype==2?"SMK1 App":e->ftype==3?"Sys Bin":e->ftype==4?"Source":e->ftype==5?"Text":"File";
        w_text(w, lx + lw - 190, ry + 11, tp, C_DIM, 1);
        if (!e->is_dir) { char sb[16]; fm_fmt_size(e->size, sb); w_text(w, lx + lw - 86, ry + 11, sb, C_DIM, 1); }
    }
    if (!fm_cnt) w_text(w, lx + 40, ay + 54, "(empty folder)", C_DIM, 2);
    if (fm_cnt > vis) {
        int sbx = lx + lw - 10, sby = ay + 30, sbh = ah - 36, th = (sbh * vis) / fm_cnt; if (th < 20) th = 20;
        w_rrect(w, sbx, sby, 6, sbh, 3, 0x131B2E);
        w_rrect(w, sbx, sby + ((sbh - th) * fm_scroll) / max_s, 6, th, 3, C_ACCENT);
    }

    /* Bottom status bar with real FAT32 free gauge */
    int sy = cy + ch - 28;
    w_fill(w, cx, sy, cw, 28, 0x111A2E, 255); w_fill(w, cx, sy, cw, 1, 0x263554, 150);
    if (fm_msg[0] && sasy_ticks < fm_msg_t) w_text(w, cx + 14, sy + 10, fm_msg, C_OK, 1);
    else {
        char st[80], nb[16]; u64_str((uint64_t)fm_cnt, nb); s_copy(st, nb, 80); s_cat(st, " items", 80);
        if (fm_sel >= 0 && fm_sel < fm_cnt) { s_cat(st, "  |  ", 80); s_cat(st, fm_ents[fm_sel].name, 80); if (!fm_ents[fm_sel].is_dir) { fm_fmt_size(fm_ents[fm_sel].size, nb); s_cat(st, " (", 80); s_cat(st, nb, 80); s_cat(st, ")", 80); } }
        else s_cat(st, "  |  Double-click to open", 80);
        w_text(w, cx + 14, sy + 10, st, C_DIM, 1);
    }
    if (f32_mounted && fm_mode == 0 && f32_totclus > 0) {
        uint64_t tot = ((uint64_t)f32_totclus * f32_spc * 512ULL) >> 20;
        uint64_t fr  = ((uint64_t)f32_free_clusters() * f32_spc * 512ULL) >> 20;
        char fs[36], nb[12]; u64_str(fr, nb); s_copy(fs, nb, 36); s_cat(fs, "/", 36); u64_str(tot, nb); s_cat(fs, nb, 36); s_cat(fs, " MB free", 36);
        w_text(w, cx + cw - (int)s_len(fs) * 6 - 14, sy + 10, fs, C_OK, 1);
    }
    fm_need = 0;
}

static void fm_activate(int idx) {
    if (idx < 0 || idx >= fm_cnt) return; fm_ent_t *e = &fm_ents[idx];
    if (e->is_dir) {
        if (fm_mode == 0 && e->clus == 0xFFFFFFFFU) { fm_mode = 1; fm_ext_vol = -1; fm_refresh(); return; }
        if (fm_mode == 1) { fm_mode = 2; fm_ext_vol = (int)e->clus; fm_ext_cwd = ext_vols[fm_ext_vol].root_clus; fm_edepth = 0; fm_refresh(); return; }
        if (fm_mode == 2) { ext_vol_t *v = &ext_vols[fm_ext_vol]; uint32_t nc = e->clus < 2 ? v->root_clus : e->clus; fm_ext_cwd = nc; if (fm_edepth < 12) { fm_epclus[fm_edepth] = nc; s_copy(fm_epnames[fm_edepth], e->name, 32); fm_edepth++; } fm_refresh(); return; }
        if (fm_mode == 3) { emu_cwd = (int16_t)e->clus; fm_refresh(); return; }
        uint32_t nc = e->clus < 2 ? f32_root : e->clus; fm_clus = nc; if (fm_depth < 12) { fm_pclus[fm_depth] = nc; s_copy(fm_pnames[fm_depth], e->name, 32); fm_depth++; } fm_refresh();
    } else if (e->ftype == 2 && fm_mode == 0) {
        f32_cwd = fm_clus; f32_depth = fm_depth; memcpy(f32_path_clus, fm_pclus, sizeof(fm_pclus)); memcpy(f32_path_names, fm_pnames, sizeof(fm_pnames));
        cmd_smk_run(e->name);
    } else if (fm_mode == 0 && e->ftype != 3) {
        f32_cwd = fm_clus; f32_depth = fm_depth; memcpy(f32_path_clus, fm_pclus, sizeof(fm_pclus)); memcpy(f32_path_names, fm_pnames, sizeof(fm_pnames));
        smk_open_editor(e->name);
    } else fm_say("System binary (use shell)");
}

static int fm_mouse(int id, int mx, int my, int press, int dz) {
    smk_win_t *w = &wins[id]; int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    int sbw = 178, ay = cy + 45, ah = ch - 73, lx = cx + sbw + 1, rh = 30;
    if (dz) { fm_scroll += (dz > 0 ? 2 : -2); if (fm_scroll < 0) fm_scroll = 0; fm_need = 1; return 1; }
    if (mx >= lx && my >= ay + 28 && my < ay + ah) {
        int nh = fm_scroll + (my - (ay + 28)) / rh; if (nh >= fm_cnt) nh = -1;
        if (nh != fm_hov) { fm_hov = nh; fm_need = 1; }
        if (press && nh >= 0) {
            if (nh == fm_last_idx && sasy_ticks - fm_last_tick < 45) { fm_last_idx = -1; fm_activate(nh); }
            else { fm_sel = nh; fm_last_idx = nh; fm_last_tick = sasy_ticks; fm_need = 1; }
        }
        return 1;
    }
    if (!press) return 1;
    if (my >= cy && my < cy + 44) {
        int bx = cx + cw - 288;
        if (mx >= cx + 10 && mx < cx + 40) {
            if (fm_mode == 1) fm_go_path("/");
            else if (fm_mode == 2) { if (fm_edepth > 0) { fm_edepth--; fm_ext_cwd = fm_edepth ? fm_epclus[fm_edepth - 1] : ext_vols[fm_ext_vol].root_clus; fm_refresh(); } else { fm_mode = 1; fm_refresh(); } }
            else if (fm_mode == 3) { if (emu_nodes && emu_nodes[emu_cwd].parent >= 0) emu_cwd = emu_nodes[emu_cwd].parent; fm_refresh(); }
            else if (fm_depth > 0) { fm_depth--; fm_clus = fm_depth ? fm_pclus[fm_depth - 1] : f32_root; fm_refresh(); }
        } else if (mx >= cx + 46 && mx < cx + 76) fm_go_path("/");
        else if (mx >= cx + 82 && mx < cx + 112) fm_refresh();
        else if (mx >= bx && mx < bx + 66)       { fm_in_mode = 1; fm_in_len = 0; fm_in_buf[0] = 0; fm_need = 1; }
        else if (mx >= bx + 72 && mx < bx + 134) { fm_in_mode = 2; fm_in_len = 0; fm_in_buf[0] = 0; fm_need = 1; }
        else if (mx >= bx + 140 && mx < bx + 208 && fm_sel >= 0 && fm_sel < fm_cnt) { fm_in_mode = 3; s_copy(fm_in_buf, fm_ents[fm_sel].name, 44); fm_in_len = (int)s_len(fm_in_buf); fm_need = 1; }
        else if (mx >= bx + 214 && mx < bx + 280 && fm_sel >= 0 && fm_sel < fm_cnt) {
            fm_ent_t *e = &fm_ents[fm_sel];
            if (fm_mode == 0 && e->clus != 0xFFFFFFFFU) { f32_rm_meta(&e->meta); ahci_flush(); smk_scan_apps(); fm_say("Deleted"); }
            else if (fm_mode == 2 && fm_ext_vol >= 0) { ext_rm_meta(&ext_vols[fm_ext_vol], &e->meta); fm_say("Deleted"); }
            else if (fm_mode == 3 && emu_nodes && e->clus > 0) { emu_nodes[e->clus].used = 0; fm_say("Deleted (EMU)"); }
            fm_refresh();
        }
        return 1;
    }
    if (mx >= cx && mx < cx + sbw && my >= ay + 36) {
        int i = (my - (ay + 36)) / 34;
        if (i == 0) fm_go_path("/home/sasy"); else if (i == 1) fm_go_path("/");
        else if (i == 2) fm_go_path("/system"); else if (i == 3) fm_go_path("/bin");
        else if (i == 4) fm_go_path("/ext"); else if (i == 5) fm_go_path("/home/emu");
    }
    return 1;
}

static void fm_key(int id, uint16_t k) {
    if (fm_in_mode) {
        if (k == 27) { fm_in_mode = 0; fm_need = 1; return; }
        if (k == '\b' && fm_in_len > 0) { fm_in_buf[--fm_in_len] = 0; fm_need = 1; return; }
        if ((k == '\n' || k == '\r') && fm_in_len > 0) {
            if (fm_mode == 0 && !sys_is_bin_dir(fm_clus)) {
                if (fm_in_mode == 1) { f32_create_entry_lfn(fm_clus, fm_in_buf, 0x20, 0, 0); fm_say("File created"); }
                else if (fm_in_mode == 2) { f32_ensure_dir(fm_clus, fm_in_buf); fm_say("Folder created"); }
                else if (fm_in_mode == 3 && fm_sel >= 0) {
                    fm_ent_t *e = &fm_ents[fm_sel];
                    if (f32_create_entry_lfn(fm_clus, fm_in_buf, e->meta.raw[11], f32_entry_clus(e->meta.raw), rd32(e->meta.raw + 28))) {
                        for (int i = 0; i < e->meta.nslots; i++) if (ahci_read(e->meta.slots[i].lba, f32_sec)) { f32_sec[e->meta.slots[i].off] = 0xE5; ahci_write(e->meta.slots[i].lba, f32_sec); }
                        fm_say("Renamed");
                    }
                }
                ahci_flush();
            } else if (fm_mode == 0 && sys_is_bin_dir(fm_clus)) fm_say("/bin: binaries only");
            else if (fm_mode == 2 && fm_ext_vol >= 0) {
                ext_vol_t *v = &ext_vols[fm_ext_vol];
                if (fm_in_mode == 1) ext_create_entry(v, fm_ext_cwd, fm_in_buf, 0x20, 0, 0);
                else if (fm_in_mode == 2) { uint32_t nc = ext_alloc_clus(v); if (nc) ext_create_entry(v, fm_ext_cwd, fm_in_buf, 0x10, nc, 0); }
            } else if (fm_mode == 3 && emu_nodes) {
                if (fm_in_mode == 3 && fm_sel >= 0) s_copy(emu_nodes[fm_ents[fm_sel].clus].name, fm_in_buf, EMU_NAME);
                else emu_alloc(emu_cwd, fm_in_buf, (uint8_t)(fm_in_mode == 2));
            }
            fm_in_mode = 0; fm_refresh(); return;
        }
        if (k >= 32 && k <= 126 && fm_in_len < 40) { fm_in_buf[fm_in_len++] = (char)k; fm_in_buf[fm_in_len] = 0; fm_need = 1; }
        return;
    }
    if (k == 27) wm_close(id);
    else if (k == KEY_UP && fm_sel > 0) { fm_sel--; fm_need = 1; }
    else if (k == KEY_DOWN && fm_sel + 1 < fm_cnt) { fm_sel++; fm_need = 1; }
    else if ((k == '\n' || k == '\r') && fm_sel >= 0) fm_activate(fm_sel);
}

#endif
