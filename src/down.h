#ifndef SASY_DOWN_H
#define SASY_DOWN_H

#include "web.h"

static void down_parse_url(const char *in, int *is_tls, char host[64], uint16_t *port, char path[128]) {
    const char *p = in;
    if (s_starts(p, "https://")) { *is_tls = 1; p += 8; }
    else if (s_starts(p, "http://")) { *is_tls = 0; p += 7; }
    *port = *is_tls ? 443 : 80;
    int hi = 0;
    while (*p && *p != '/' && *p != ':' && hi < 63) host[hi++] = *p++;
    host[hi] = 0;
    if (*p == ':') { p++; int pt = sn_atoi(p); if (pt > 0 && pt <= 65535) *port = (uint16_t)pt; while (*p && *p != '/') p++; }
    if (*p == '/') s_copy(path, p, 128); else s_copy(path, "/", 128);
}

static void down_auto_name(const char *path, char out[64]) {
    const char *last = path;
    for (const char *p = path; *p; p++) if (*p == '/') last = p + 1;
    int i = 0;
    while (last[i] && last[i] != '?' && last[i] != '#' && i < 60) { out[i] = last[i]; i++; }
    out[i] = 0;
    if (i == 0) s_copy(out, "index.html", 64);
}

static uint32_t down_dechunk(uint8_t *b, uint32_t len) {
    uint32_t p = 0, out = 0;
    while (p < len) {
        uint32_t sz = 0; int digits = 0;
        while (p < len && b[p] != '\r' && b[p] != '\n' && b[p] != ';') {
            char c = (char)b[p++]; uint32_t d;
            if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
            else return out;
            sz = (sz << 4) | d; digits++;
        }
        while (p < len && b[p] != '\n') p++;
        if (p < len && b[p] == '\n') p++;
        if (!digits || sz == 0) break;
        if (p + sz > len) sz = len - p;
        for (uint32_t k = 0; k < sz; k++) b[out++] = b[p++];
        if (p < len && b[p] == '\r') p++;
        if (p < len && b[p] == '\n') p++;
    }
    return out;
}

static void cmd_down(const char *args) {
    if (!net_ready) { t_ln("NIC offline.", C_ERR); return; }
    char w[5][192]; int nw = 0; const char *r = args;
    while (nw < 5) { r = next_w(r, w[nw], 192); if (!w[nw][0]) break; nw++; }

    int insecure = 0; char url[192] = "", outf[64] = "";
    for (int i = 0; i < nw; i++) {
        if (s_eq(w[i], "-k")) insecure = 1;
        else if (s_eq(w[i], "-o") && i + 1 < nw) s_copy(outf, w[++i], 64);
        else if (!url[0]) s_copy(url, w[i], 192);
        else if (w[i][0] == '/' && !s_starts(url, "http")) s_cat(url, w[i], 192);
    }
    if (!url[0]) { t_ln("Usage: down [-k] <url> [-o file]", C_ERR); return; }

    int is_tls = s_starts(url, "https://") ? 1 : 0;
    char host[64] = "", path[128] = ""; uint16_t port = 80;
    down_parse_url(url, &is_tls, host, &port, path);
    if (!outf[0]) down_auto_name(path, outf);

    uint32_t dip = 0;
    if (!parse_ip(host, &dip) && !net_dns_query(host, &dip)) { t_ln("DNS lookup failed.", C_ERR); return; }

    uint32_t max_sz = 524288; /* 512 KB */
    uint8_t *buf = (uint8_t *)kmalloc(max_sz);
    if (!buf) { t_ln("Out of heap.", C_ERR); return; }
    uint32_t got = 0; int tls_err = 0;

    t_puts("Downloading ", C_DIM); t_puts(host, C_ACCENT); t_ln(path, C_DIM);

    for (int hop = 0; hop < 3; hop++) {
        got = 0; tls_err = 0;
        if (!is_tls) {
            sasy_tcp_t *tcp = (sasy_tcp_t *)kmalloc(sizeof(sasy_tcp_t));
            if (tcp && sasy_tcp_connect(tcp, dip, port)) {
                char req[320] = ""; s_cat(req,"GET ",320); s_cat(req,path,320); s_cat(req," HTTP/1.0\r\nHost: ",320);
                s_cat(req,host,320); s_cat(req,"\r\nUser-Agent: SASY-down\r\nConnection: close\r\n\r\n",320);
                sasy_tcp_send(tcp, (const unsigned char *)req, s_len(req));
                while (got < max_sz - 1) { int n = sasy_tcp_recv(tcp, buf + got, max_sz - 1 - got, 4000); if (n <= 0) break; got += (uint32_t)n; }
                sasy_tcp_close(tcp);
            }
            if (tcp) kfree(tcp);
        } else {
            sasy_tcp_t *tcp = (sasy_tcp_t *)kmalloc(sizeof(sasy_tcp_t));
            br_ssl_client_context *sc = (br_ssl_client_context *)kmalloc(sizeof(br_ssl_client_context));
            br_x509_minimal_context *xc = (br_x509_minimal_context *)kmalloc(sizeof(br_x509_minimal_context));
            unsigned char *io = (unsigned char *)kmalloc(BR_SSL_BUFSIZE_BIDI);
            if (tcp && sc && xc && io && sasy_tcp_connect(tcp, dip, port)) {
                br_ssl_client_init_full(sc, xc, NULL, 0);
                rtc_time_t rt; rtc_read_offset(&rt, 0);
                br_x509_minimal_set_time(xc, rtc_to_br_days(&rt), (uint32_t)rt.hour*3600U+(uint32_t)rt.min*60U+rt.sec);
                sasy_na_ctx_t na = { &sasy_na_vtable, &xc->vtable };
                if (insecure) br_ssl_engine_set_x509(&sc->eng, &na.vtable);
                unsigned char ent[32]; tls_seed_entropy(ent);
                br_ssl_engine_inject_entropy(&sc->eng, ent, 32);
                br_ssl_engine_set_buffer(&sc->eng, io, BR_SSL_BUFSIZE_BIDI, 1);
                br_ssl_client_reset(sc, host, 0);
                char req[320] = ""; s_cat(req,"GET ",320); s_cat(req,path,320); s_cat(req," HTTP/1.0\r\nHost: ",320);
                s_cat(req,host,320); s_cat(req,"\r\nUser-Agent: SASY-down\r\nConnection: close\r\n\r\n",320);
                size_t rl = s_len(req), ro = 0;
                for (int it = 0; it < 12000 && got < max_sz - 1; it++) {
                    unsigned st = br_ssl_engine_current_state(&sc->eng);
                    if (st & BR_SSL_CLOSED) { tls_err = br_ssl_engine_last_error(&sc->eng); break; }
                    if (st & BR_SSL_SENDREC) { size_t l=0; unsigned char *b=br_ssl_engine_sendrec_buf(&sc->eng,&l); int w=sasy_tcp_send(tcp,b,l); if(w<=0) break; br_ssl_engine_sendrec_ack(&sc->eng,(size_t)w); continue; }
                    if (st & BR_SSL_RECVAPP) { size_t l=0; unsigned char *b=br_ssl_engine_recvapp_buf(&sc->eng,&l); for(size_t k=0;k<l&&got<max_sz-1;k++) buf[got++]=b[k]; br_ssl_engine_recvapp_ack(&sc->eng,l); continue; }
                    if ((st & BR_SSL_SENDAPP) && ro < rl) { size_t l=0; unsigned char *b=br_ssl_engine_sendapp_buf(&sc->eng,&l); size_t cp=rl-ro<l?rl-ro:l; memcpy(b,req+ro,cp); ro+=cp; br_ssl_engine_sendapp_ack(&sc->eng,cp); if(ro==rl) br_ssl_engine_flush(&sc->eng,0); continue; }
                    if (st & BR_SSL_RECVREC) { size_t l=0; unsigned char *b=br_ssl_engine_recvrec_buf(&sc->eng,&l); int rd=sasy_tcp_recv(tcp,b,l,4000); if(rd<0) break; if(rd>0) br_ssl_engine_recvrec_ack(&sc->eng,(size_t)rd); continue; }
                    break;
                }
                sasy_tcp_close(tcp);
            }
            if (tcp) kfree(tcp); if (sc) kfree(sc); if (xc) kfree(xc); if (io) kfree(io);
        }

        if (tls_err == BR_ERR_X509_NOT_TRUSTED) { t_ln("No CA anchors loaded (retry with: down -k ...).", C_WARN); kfree(buf); return; }
        if (got > 12 && buf[9] == '3' && buf[10] == '0') {
            char loc[192] = ""; char *s = (char *)buf;
            for (uint32_t k = 0; k + 10 < got && k < 2048; k++) {
                if (sn_lo(s[k])=='l'&&sn_lo(s[k+1])=='o'&&sn_lo(s[k+2])=='c'&&sn_lo(s[k+3])=='a'&&sn_lo(s[k+4])=='t'&&sn_lo(s[k+5])=='i'&&sn_lo(s[k+6])=='o'&&sn_lo(s[k+7])=='n'&&s[k+8]==':') {
                    uint32_t q = k + 9; while (q < got && s[q] == ' ') q++;
                    int li = 0; while (q < got && s[q] != '\r' && s[q] != '\n' && li < 191) loc[li++] = s[q++];
                    loc[li] = 0; break;
                }
            }
            if (loc[0]) { down_parse_url(loc, &is_tls, host, &port, path); if (!parse_ip(host, &dip) && !net_dns_query(host, &dip)) break; continue; }
        }
        break;
    }

    if (!got) { t_ln("Download failed (0 bytes).", C_ERR); kfree(buf); return; }

    /* Separate HTTP headers from body */
    uint32_t h_end = 0; int chunked = 0;
    for (uint32_t i = 0; i + 3 < got; i++) {
        if (i + 7 < got && sn_lo(buf[i])=='c'&&sn_lo(buf[i+1])=='h'&&sn_lo(buf[i+2])=='u'&&sn_lo(buf[i+3])=='n'&&sn_lo(buf[i+4])=='k') chunked = 1;
        if (buf[i]=='\r'&&buf[i+1]=='\n'&&buf[i+2]=='\r'&&buf[i+3]=='\n') { h_end = i + 4; break; }
        if (buf[i]=='\n'&&buf[i+1]=='\n') { h_end = i + 2; break; }
    }
    if (!h_end) { t_ln("Invalid HTTP response.", C_ERR); kfree(buf); return; }
    if (got > 12 && buf[9] >= '4') {
        t_puts("HTTP status ", C_ERR); for (uint32_t i = 9; i < 12 && i < got; i++) t_putc((char)buf[i], C_ERR);
        t_putc('\n', C_ERR); kfree(buf); return;
    }

    uint8_t *body = buf + h_end;
    uint32_t blen = got - h_end;
    if (chunked) blen = down_dechunk(body, blen);

    int saved = 0;
    if (emu_active) {
        int id = emu_find(emu_cwd, outf); if (id < 0) id = emu_alloc(emu_cwd, outf, 0);
        if (id >= 0) {
            uint32_t cp = blen >= EMU_DATA ? EMU_DATA - 1 : blen;
            memcpy(emu_nodes[id].data, body, cp); emu_nodes[id].data[cp] = 0; emu_nodes[id].size = cp; saved = 1;
        }
    } else if (ext_cur_vol >= 0) {
        saved = ext_write_file(&ext_vols[ext_cur_vol], outf, body, blen, 0);
    } else if (f32_mounted) {
        if (sys_is_bin_dir(f32_cwd) && !sys_is_valid_bin_buf(body, blen)) {
            t_ln("/bin accepts only valid binaries (SMK1/SBIN).", C_ERR); kfree(buf); return;
        }
        saved = f32_write_stream(outf, body, blen, 0);
        if (saved) { ahci_flush(); smk_scan_apps(); draw_footer(1); }
    }

    if (saved) {
        char nb[16]; u64_str(blen, nb);
        t_puts("Saved ", C_OK); t_puts(outf, C_TEXT); t_puts(" (", C_DIM); t_puts(nb, C_ACCENT); t_ln(" bytes)", C_DIM);
    } else t_ln("Save failed.", C_ERR);
    kfree(buf);
}

#endif
