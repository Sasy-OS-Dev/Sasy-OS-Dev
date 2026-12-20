#ifndef SASY_WEB_H
#define SASY_WEB_H

#include "tls.h"
#include "secnet.h"

#define WB_MAX_SPANS 240
typedef struct {
    char text[84];
    char href[84];
    uint8_t scale, is_link, is_code, br_before, is_hr;
    uint32_t col;
} wb_span_t;

static wb_span_t *wb_spans = NULL;
static int wb_n = 0, wb_scroll = 0, wb_win = -1;
static int wb_addr_focus = 0, wb_addr_len = 0, wb_tls = 0;
static uint16_t wb_port = 80;
static char wb_url[128], wb_host[64], wb_path[80], wb_title[48], wb_status[48];
static char wb_hist[8][128]; static int wb_hcnt = 0;

typedef struct { int x, y, w, h; char href[84]; } wb_lbox_t;
static wb_lbox_t wb_links[48]; static int wb_lcnt = 0;

static void web_free(void) {
    if (wb_spans) { kfree(wb_spans); wb_spans = NULL; }
    wb_n = 0; wb_win = -1; wb_need = 0;
}

static void wb_add_span(const char *txt, const char *href, uint8_t sc, uint32_t col, uint8_t link, uint8_t code, uint8_t br, uint8_t hr) {
    if (!wb_spans || wb_n >= WB_MAX_SPANS) return;
    wb_span_t *s = &wb_spans[wb_n++]; memset(s, 0, sizeof(*s));
    s_copy(s->text, txt, 84); if (href) s_copy(s->href, href, 84);
    s->scale = sc; s->col = col; s->is_link = link; s->is_code = code; s->br_before = br; s->is_hr = hr;
}

static void wb_parse_url(const char *in, int def_tls) {
    const char *p = in;
    if (s_starts(p, "https://")) { wb_tls = 1; p += 8; }
    else if (s_starts(p, "http://")) { wb_tls = 0; p += 7; }
    else wb_tls = def_tls;
    wb_port = wb_tls ? 443 : 80;
    int hi = 0;
    while (*p && *p != '/' && *p != ':' && hi < 63) wb_host[hi++] = *p++;
    wb_host[hi] = 0;
    if (*p == ':') { p++; int pt = sn_atoi(p); if (pt > 0 && pt <= 65535) wb_port = (uint16_t)pt; while (*p && *p != '/') p++; }
    if (*p == '/') s_copy(wb_path, p, 80); else s_copy(wb_path, "/", 80);
    s_copy(wb_url, wb_tls ? "https://" : "http://", 128);
    s_cat(wb_url, wb_host, 128); s_cat(wb_url, wb_path, 128);
    wb_addr_len = (int)s_len(wb_url);
}

static int is_hex_line(const char *s, uint32_t len) { if (!len || len > 8) return 0; for (uint32_t i = 0; i < len; i++) { char c = s[i]; if (!((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F'))) return 0; } return 1; }
static void wb_parse_html(const char *raw, uint32_t len) {
    if (!wb_spans) wb_spans = (wb_span_t *)kmalloc(sizeof(wb_span_t) * WB_MAX_SPANS);
    if (!wb_spans) return;
    wb_n = 0; wb_scroll = 0; s_copy(wb_title, wb_host, 48);

    uint32_t i = 0; int chunked = 0;
    while (i + 3 < len) {
        if (raw[i]=='\r'&&raw[i+1]=='\n'&&raw[i+2]=='\r'&&raw[i+3]=='\n') { i += 4; break; }
        if (raw[i]=='\n'&&raw[i+1]=='\n') { i += 2; break; }
        if (i + 7 < len && sn_lo(raw[i])=='c'&&sn_lo(raw[i+1])=='h'&&sn_lo(raw[i+2])=='u'&&sn_lo(raw[i+3])=='n'&&sn_lo(raw[i+4])=='k') chunked = 1;
        i++;
    }
    if (i + 3 >= len) i = 0;

    int in_tag = 0, skip = 0, in_body = 0, in_title = 0, in_pre = 0, in_a = 0, pending_br = 0;
    uint8_t cur_sc = 2; uint32_t cur_col = 0x1E293B;
    char tagraw[160], cur_href[84] = "", tok[84]; int trl = 0, tl = 0;

    while (i < len && wb_n < WB_MAX_SPANS - 2) {
        if (chunked && !in_tag && (i == 0 || raw[i-1] == '\n')) {
            uint32_t j = i; while (j < len && raw[j] != '\r' && raw[j] != '\n' && (j - i) < 12) j++;
            if (j < len && raw[j] == '\r' && is_hex_line(raw + i, j - i)) { i = j + 2; continue; }
        }
        char c = raw[i++];
        if (c == '<') {
            if (tl > 0) { tok[tl] = 0; if (in_title) s_copy(wb_title, tok, 48); else if (in_body && !skip) { wb_add_span(tok, in_a?cur_href:NULL, cur_sc, in_a?0x2563EB:cur_col, (uint8_t)in_a, (uint8_t)in_pre, (uint8_t)pending_br, 0); pending_br = 0; } tl = 0; }
            in_tag = 1; trl = 0; continue;
        }
        if (in_tag) {
            if (c == '>') {
                tagraw[trl] = 0; in_tag = 0;
                char tname[16]; int ti = 0;
                while (tagraw[ti] && tagraw[ti] != ' ' && tagraw[ti] != '\t' && ti < 15) { tname[ti] = sn_lo(tagraw[ti]); ti++; }
                tname[ti] = 0;
                if (s_eq(tname,"/script")||s_eq(tname,"/style")||s_eq(tname,"/svg")||s_eq(tname,"/noscript")) skip = 0;
                else if (s_eq(tname,"script")||s_eq(tname,"style")||s_eq(tname,"svg")||s_eq(tname,"noscript")) skip = 1;
                else if (s_eq(tname,"body")) in_body = 1;
                else if (s_eq(tname,"title")) in_title = 1;
                else if (s_eq(tname,"/title")) in_title = 0;
                else if (s_eq(tname,"pre")||s_eq(tname,"code")) { in_pre = 1; pending_br = 1; }
                else if (s_eq(tname,"/pre")||s_eq(tname,"/code")) { in_pre = 0; pending_br = 1; }
                else if (s_eq(tname,"h1")) { cur_sc = 3; cur_col = 0x0F172A; pending_br = 1; }
                else if (s_eq(tname,"h2")||s_eq(tname,"h3")) { cur_sc = 2; cur_col = 0x1D4ED8; pending_br = 1; }
                else if (s_eq(tname,"/h1")||s_eq(tname,"/h2")||s_eq(tname,"/h3")) { cur_sc = 2; cur_col = 0x1E293B; pending_br = 1; }
                else if (s_eq(tname,"p")||s_eq(tname,"/p")||s_eq(tname,"br")||s_eq(tname,"/div")) pending_br = 1;
                else if (s_eq(tname,"li")) { pending_br = 1; wb_add_span("* ", NULL, 2, 0x0284C7, 0, 0, 1, 0); pending_br = 0; }
                else if (s_eq(tname,"hr")) { wb_add_span("", NULL, 1, 0xCBD5E1, 0, 0, 1, 1); pending_br = 1; }
                else if (s_eq(tname,"a")) {
                    in_a = 1; cur_href[0] = 0;
                    for (int k = 0; tagraw[k]; k++) {
                        if (sn_lo(tagraw[k])=='h'&&sn_lo(tagraw[k+1])=='r'&&sn_lo(tagraw[k+2])=='e'&&sn_lo(tagraw[k+3])=='f'&&tagraw[k+4]=='=') {
                            int q = k + 5; char qc = (tagraw[q]=='"'||tagraw[q]=='\'') ? tagraw[q++] : 0;
                            int hi = 0; while (tagraw[q] && (qc ? tagraw[q]!=qc : tagraw[q]!=' ') && hi < 83) cur_href[hi++] = tagraw[q++];
                            cur_href[hi] = 0; break;
                        }
                    }
                } else if (s_eq(tname,"/a")) in_a = 0;
            } else if (trl < 159) tagraw[trl++] = c;
            continue;
        }
        if (skip || (!in_body && !in_title)) continue;
        if (c == '\r' || c == '\n' || c == '\t') c = ' ';
        if (c == '&') {
            if (s_starts(raw+i,"amp;"))  { c='&'; i+=4; }
            else if (s_starts(raw+i,"lt;"))  { c='<'; i+=3; }
            else if (s_starts(raw+i,"gt;"))  { c='>'; i+=3; }
            else if (s_starts(raw+i,"nbsp;")){ c=' '; i+=5; }
            else if (s_starts(raw+i,"quot;")){ c='"'; i+=5; }
        }
        if (c < 32 || c > 126) continue;
        if (c == ' ' && tl == 0 && !in_title) continue;
        if (tl < 82) tok[tl++] = c;
        if ((c == ' ' && !in_title && tl >= 1) || tl >= 76) {
            tok[tl] = 0;
            wb_add_span(tok, in_a?cur_href:NULL, cur_sc, in_a?0x2563EB:cur_col, (uint8_t)in_a, (uint8_t)in_pre, (uint8_t)pending_br, 0);
            pending_br = 0; tl = 0;
        }
    }
    if (tl > 0) { tok[tl] = 0; wb_add_span(tok, in_a?cur_href:NULL, cur_sc, in_a?0x2563EB:cur_col, (uint8_t)in_a, (uint8_t)in_pre, (uint8_t)pending_br, 0); }
    wb_need = 1;
}

static void web_fetch(const char *url_or_rel, int def_tls, int push_hist) {
    char target[128];
    if (s_starts(url_or_rel, "http://") || s_starts(url_or_rel, "https://") || !*wb_host) {
        s_copy(target, url_or_rel, 128);
    } else if (url_or_rel[0] == '/') {
        s_copy(target, wb_tls?"https://":"http://", 128); s_cat(target, wb_host, 128); s_cat(target, url_or_rel, 128);
    } else {
        s_copy(target, url_or_rel, 128);
    }
    if (push_hist && wb_hcnt < 8 && *wb_url) s_copy(wb_hist[wb_hcnt++], wb_url, 128);

    wb_parse_url(target, def_tls);
    if (wb_win >= 0 && wins[wb_win].active) {
        s_copy(wins[wb_win].title, "Web - ", 48); s_cat(wins[wb_win].title, wb_host, 48);
        wins[wb_win].frame_dirty = 1;
    }

    uint32_t dip = 0, got = 0;
    if (!parse_ip(wb_host, &dip) && !net_dns_query(wb_host, &dip)) { s_copy(wb_status, "DNS failed", 48); wb_need = 1; return; }
    if (dip == net_ip || (dip >> 24) == 127) {
        if (srv_active && wb_port == (uint16_t)srv_port) {
            const char *loc = "HTTP/1.0 200 OK\r\n\r\n<html><head><title>SASY Edge Server</title></head><body><h1>SASY Edge Server</h1><p>Running live on local loopback.</p><hr><p>System active and serving requests.</p></body></html>";
            wb_parse_html(loc, (uint32_t)s_len(loc)); s_copy(wb_status, "Local 200 OK", 48); return;
        }
        s_copy(wb_status, "Connection refused", 48); wb_need = 1; return;
    }

    uint8_t *buf = (uint8_t *)kmalloc(131072); if (!buf) return;
    memset(buf, 0, 131072);

    for (int hop = 0; hop < 3; hop++) {
        got = 0;
        if (!wb_tls) {
            sasy_tcp_t *tcp = (sasy_tcp_t *)kmalloc(sizeof(sasy_tcp_t));
            if (tcp && sasy_tcp_connect(tcp, dip, wb_port)) {
                char req[256] = ""; s_cat(req,"GET ",256); s_cat(req,wb_path,256); s_cat(req," HTTP/1.0\r\nHost: ",256);
                s_cat(req,wb_host,256); s_cat(req,"\r\nConnection: close\r\n\r\n",256);
                sasy_tcp_send(tcp, (const unsigned char *)req, s_len(req));
                while (got < 131070) { int n = sasy_tcp_recv(tcp, buf + got, 131070 - got, 3000); if (n <= 0) break; got += (uint32_t)n; }
                sasy_tcp_close(tcp);
            } if (tcp) kfree(tcp);
        } else {
            sasy_tcp_t *tcp = (sasy_tcp_t *)kmalloc(sizeof(sasy_tcp_t));
            br_ssl_client_context *sc = (br_ssl_client_context *)kmalloc(sizeof(br_ssl_client_context));
            br_x509_minimal_context *xc = (br_x509_minimal_context *)kmalloc(sizeof(br_x509_minimal_context));
            unsigned char *io = (unsigned char *)kmalloc(BR_SSL_BUFSIZE_BIDI);
            if (tcp && sc && xc && io && sasy_tcp_connect(tcp, dip, wb_port)) {
                br_ssl_client_init_full(sc, xc, NULL, 0);
                rtc_time_t rt; rtc_read_offset(&rt, 0);
                br_x509_minimal_set_time(xc, rtc_to_br_days(&rt), (uint32_t)rt.hour*3600U+(uint32_t)rt.min*60U+rt.sec);
                sasy_na_ctx_t na = { &sasy_na_vtable, &xc->vtable };
                br_ssl_engine_set_x509(&sc->eng, &na.vtable);
                unsigned char ent[32]; tls_seed_entropy(ent);
                br_ssl_engine_inject_entropy(&sc->eng, ent, 32);
                br_ssl_engine_set_buffer(&sc->eng, io, BR_SSL_BUFSIZE_BIDI, 1);
                br_ssl_client_reset(sc, wb_host, 0);
                char req[256] = ""; s_cat(req,"GET ",256); s_cat(req,wb_path,256); s_cat(req," HTTP/1.0\r\nHost: ",256);
                s_cat(req,wb_host,256); s_cat(req,"\r\nUser-Agent: SASY\r\nConnection: close\r\n\r\n",256);
                size_t rl = s_len(req), ro = 0;
                for (int it = 0; it < 4000 && got < 131070; it++) {
                    unsigned st = br_ssl_engine_current_state(&sc->eng);
                    if (st & BR_SSL_CLOSED) break;
                    if (st & BR_SSL_SENDREC) { size_t l=0; unsigned char *b=br_ssl_engine_sendrec_buf(&sc->eng,&l); int w=sasy_tcp_send(tcp,b,l); if(w<=0) break; br_ssl_engine_sendrec_ack(&sc->eng,(size_t)w); continue; }
                    if (st & BR_SSL_RECVAPP) { size_t l=0; unsigned char *b=br_ssl_engine_recvapp_buf(&sc->eng,&l); for(size_t k=0;k<l&&got<131070;k++) buf[got++]=b[k]; br_ssl_engine_recvapp_ack(&sc->eng,l); continue; }
                    if ((st & BR_SSL_SENDAPP) && ro < rl) { size_t l=0; unsigned char *b=br_ssl_engine_sendapp_buf(&sc->eng,&l); size_t cp=rl-ro<l?rl-ro:l; memcpy(b,req+ro,cp); ro+=cp; br_ssl_engine_sendapp_ack(&sc->eng,cp); if(ro==rl) br_ssl_engine_flush(&sc->eng,0); continue; }
                    if (st & BR_SSL_RECVREC) { size_t l=0; unsigned char *b=br_ssl_engine_recvrec_buf(&sc->eng,&l); int rd=sasy_tcp_recv(tcp,b,l,3000); if(rd<0) break; if(rd>0) br_ssl_engine_recvrec_ack(&sc->eng,(size_t)rd); continue; }
                    break;
                }
                sasy_tcp_close(tcp);
            }
            if (tcp) kfree(tcp); if (sc) kfree(sc); if (xc) kfree(xc); if (io) kfree(io);
        }
        /* Handle 301/302 Location redirect cleanly */
        if (got > 12 && buf[9] == '3' && (buf[10] == '0')) {
            char loc[128] = ""; char *s = (char *)buf;
            for (uint32_t k = 0; k + 10 < got && k < 2048; k++) {
                if (sn_lo(s[k])=='l'&&sn_lo(s[k+1])=='o'&&sn_lo(s[k+2])=='c'&&sn_lo(s[k+3])=='a'&&sn_lo(s[k+4])=='t'&&sn_lo(s[k+5])=='i'&&sn_lo(s[k+6])=='o'&&sn_lo(s[k+7])=='n'&&s[k+8]==':') {
                    uint32_t q = k + 9; while (q < got && s[q] == ' ') q++;
                    int li = 0; while (q < got && s[q] != '\r' && s[q] != '\n' && li < 127) loc[li++] = s[q++];
                    loc[li] = 0; break;
                }
            }
            if (loc[0]) {
                wb_parse_url(loc, wb_tls);
                if (!parse_ip(wb_host, &dip) && !net_dns_query(wb_host, &dip)) break;
                continue;
            }
        }
        break;
    }

    if (got > 0) {
        wb_parse_html((char *)buf, got);
        char nb[16]; u64_str(got, nb); s_copy(wb_status, wb_tls ? "TLS 1.2 | " : "HTTP | ", 48);
        s_cat(wb_status, nb, 48); s_cat(wb_status, " B", 48);
    } else { s_copy(wb_status, "Load failed", 48); wb_need = 1; }
    kfree(buf);
}

static void web_draw(int id) {
    smk_win_t *w = &wins[id]; int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    /* Browser top address bar */
    w_fill(w, cx, cy, cw, 44, 0x10182B, 255); w_fill(w, cx, cy + 44, cw, 1, C_BORDER_A, 90);
    w_rrect(w, cx + 10, cy + 8, 30, 28, 7, 0x1E293B); w_text(w, cx + 19, cy + 15, "<", wb_hcnt>0?C_TEXT:C_DIM, 2);
    int abx = cx + 48, abw = cw - 122; if (abw < 100) abw = 100;
    w_rrect(w, abx, cy + 8, abw, 28, 7, 0x0A1020);
    w_border(w, abx, cy + 8, abw, 28, 7, wb_addr_focus ? C_ACCENT : 0x2B3B5C);
    w_text(w, abx + 10, cy + 15, wb_url, C_TEXT, 2);
    if (wb_addr_focus) w_fill(w, abx + 10 + wb_addr_len * 12 + 2, cy + 12, 2, 20, C_ACCENT, 255);
    w_rrect(w, cx + cw - 66, cy + 8, 56, 28, 7, C_ACCENT); w_text(w, cx + cw - 52, cy + 15, "Go", 0x070B17, 2);

    /* Paper HTML Canvas */
    int py0 = cy + 45, ph = ch - 69;
    w_fill(w, cx, py0, cw, ph, 0xF8FAFC, 255);
    wb_lcnt = 0;
    int px = cx + 28, max_x = cx + cw - 28, y = py0 + 20 - wb_scroll, cur_lh = 22;

    for (int i = 0; i < wb_n; i++) {
        wb_span_t *s = &wb_spans[i];
        int cw_s = 6 * (int)s->scale, lh = (s->scale == 3 ? 34 : 22);
        if (s->is_hr) {
            y += 14; px = cx + 28;
            if (y >= py0 && y < py0 + ph) w_fill(w, cx + 28, y, cw - 56, 1, 0xCBD5E1, 255);
            y += 14; continue;
        }
        if (s->br_before && px > cx + 28) { y += cur_lh + 6; px = cx + 28; }
        int tw = (int)s_len(s->text) * cw_s;
        if (px + tw > max_x && px > cx + 28) { y += lh + 2; px = cx + 28; }
        cur_lh = lh;
        if (y + lh >= py0 && y < py0 + ph) {
            if (s->is_code) w_rrect(w, px - 2, y - 2, tw + 4, lh, 3, 0xE2E8F0);
            w_text(w, px, y, s->text, s->col, (int)s->scale);
            if (s->is_link) {
                w_fill(w, px, y + 7 * (int)s->scale + 2, tw, 1, 0x2563EB, 220);
                if (wb_lcnt < 48) { wb_links[wb_lcnt] = (wb_lbox_t){px, y, tw, lh, ""}; s_copy(wb_links[wb_lcnt].href, s->href, 84); wb_lcnt++; }
            }
        }
        px += tw;
    }

    /* Status footer */
    int sy = cy + ch - 24;
    w_fill(w, cx, sy, cw, 24, 0x10182B, 255);
    w_text(w, cx + 12, sy + 8, wb_status[0] ? wb_status : "Wheel scroll  |  Click links  |  ESC close", C_DIM, 1);
    w_text(w, cx + cw - (int)s_len(wb_title) * 6 - 12, sy + 8, wb_title, C_ACCENT, 1);
    wb_need = 0;
}

static int web_mouse(int id, int mx, int my, int press, int dz) {
    smk_win_t *w = &wins[id]; int cx, cy, cw, ch; wm_client(w, &cx, &cy, &cw, &ch);
    if (dz) { wb_scroll += (dz > 0 ? 40 : -40); if (wb_scroll < 0) wb_scroll = 0; wb_need = 1; return 1; }
    if (!press) {
        for (int i = 0; i < wb_lcnt; i++) {
            if (mx >= wb_links[i].x && my >= wb_links[i].y && mx < wb_links[i].x + wb_links[i].w && my < wb_links[i].y + wb_links[i].h) {
                gfx_cursor_update(mx, my, CURSOR_HAND); return 1;
            }
        }
        return 1;
    }
    if (my >= cy && my < cy + 44) {
        if (mx >= cx + 10 && mx < cx + 40 && wb_hcnt > 0) { web_fetch(wb_hist[--wb_hcnt], wb_tls, 0); return 1; }
        if (mx >= cx + cw - 66 && mx < cx + cw - 10) { wb_addr_focus = 0; web_fetch(wb_url, wb_tls, 1); return 1; }
        wb_addr_focus = (mx >= cx + 48 && mx < cx + cw - 74); wb_need = 1; return 1;
    }
    wb_addr_focus = 0;
    for (int i = 0; i < wb_lcnt; i++) {
        if (mx >= wb_links[i].x && my >= wb_links[i].y && mx < wb_links[i].x + wb_links[i].w && my < wb_links[i].y + wb_links[i].h) {
            web_fetch(wb_links[i].href, wb_tls, 1); return 1;
        }
    }
    return 1;
}

static void web_key(int id, uint16_t k) {
    if (k == 27) { wm_close(id); return; }
    if (wb_addr_focus) {
        if (k == '\b' && wb_addr_len > 0) { wb_url[--wb_addr_len] = 0; wb_need = 1; return; }
        if (k == '\n' || k == '\r') { wb_addr_focus = 0; web_fetch(wb_url, wb_tls, 1); return; }
        if (k >= 32 && k <= 126 && wb_addr_len < 126) { wb_url[wb_addr_len++] = (char)k; wb_url[wb_addr_len] = 0; wb_need = 1; }
        return;
    }
    if (k == KEY_DOWN) { wb_scroll += 40; wb_need = 1; }
    else if (k == KEY_UP) { wb_scroll -= 40; if (wb_scroll < 0) wb_scroll = 0; wb_need = 1; }
}

static void cmd_web(const char *args) {
    if (!net_ready) { t_ln("NIC offline.", C_ERR); return; }
    char a1[64], a2[64], a3[64]; const char *r = next_w(args, a1, 64);
    int tls = 0; char url[128] = "";
    if (s_eq(a1, "-k")) { tls = 1; r = next_w(r, a2, 64); next_w(r, a3, 64); s_copy(url, a2, 128); if (*a3) s_cat(url, a3, 128); }
    else { next_w(r, a2, 64); s_copy(url, a1, 128); if (*a2) s_cat(url, a2, 128); }
    if (!*url) { t_ln("Usage: web [-k] <host[:port]> [path]", C_ERR); return; }

    if (wb_win < 0 || !wins[wb_win].active || wins[wb_win].mode != 6) {
        wb_win = wm_alloc_slot("Web"); if (wb_win < 0) return;
        wins[wb_win].mode = 6; wins[wb_win].rw = 960; wins[wb_win].rh = 560;
    }
    wb_hcnt = 0; wb_url[0] = 0; wb_host[0] = 0;
    web_fetch(url, tls, 0);
    w_draw_frame(wb_win, 1); web_draw(wb_win);
    gfx_blit_rect(wins[wb_win].wx, wins[wb_win].wy, wins[wb_win].ww, wins[wb_win].wh);
    wins[wb_win].frame_blit = 0; draw_cur(cr, cc, 0); draw_footer(1);
}

#endif
