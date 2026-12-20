#ifndef SASY_SECNET_H
#define SASY_SECNET_H

#include <stdint.h>
#include <stddef.h>
#include <bearssl.h>
#include "tls.h"
#include "fat32.h"
#include "mem.h"

static char sn_lo(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static int sn_ci_has(const char *hay, const char *ndl) {
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (ndl[j] && hay[i + j] && sn_lo(hay[i + j]) == sn_lo(ndl[j])) j++;
        if (!ndl[j]) return 1;
    }
    return 0;
}
static int sn_atoi(const char *s) {
    int v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0'); return v;
}

/* Real cryptographic hashes via already-linked BearSSL */
static void cmd_hash(const char *args) {
    if (!f32_mounted) { t_ln("No FAT32 disk.", C_ERR); return; }
    char alg[16], file[64];
    const char *r = next_w(args, alg, 16); next_w(r, file, 64);
    if (!*alg || !*file) { t_ln("Usage: hash <sha256|sha1|md5> <file>", C_ERR); return; }
    f32_meta_t m; if (!f32_find(f32_cwd, file, &m) || (m.raw[11] & 0x10)) { t_ln("File not found.", C_ERR); return; }
    uint32_t got = 0; uint8_t *buf = f32_read_alloc(f32_entry_clus(m.raw), rd32(m.raw + 28), &got);
    if (!buf) { t_ln("Out of heap.", C_ERR); return; }

    unsigned char dig[32]; int dlen = 0;
    if (s_eq(alg, "sha256")) {
        br_sha256_context ctx; br_sha256_init(&ctx); br_sha256_update(&ctx, buf, got); br_sha256_out(&ctx, dig); dlen = 32;
    } else if (s_eq(alg, "sha1")) {
        br_sha1_context ctx; br_sha1_init(&ctx); br_sha1_update(&ctx, buf, got); br_sha1_out(&ctx, dig); dlen = 20;
    } else if (s_eq(alg, "md5")) {
        br_md5_context ctx; br_md5_init(&ctx); br_md5_update(&ctx, buf, got); br_md5_out(&ctx, dig); dlen = 16;
    } else {
        kfree(buf); t_ln("Algorithms: sha256 | sha1 | md5", C_ERR); return;
    }
    kfree(buf);
    char hb[4];
    for (int i = 0; i < dlen; i++) { hex2(dig[i], hb); t_puts(hb, C_OK); }
    t_puts("  ", C_DIM); t_ln(file, C_TEXT);
}

/* Authorized TCP port probe (+ optional banner grab) */
static int tcp_probe_one(uint32_t dip, uint16_t port, char *banner, int bmax) {
    uint8_t dmac[6]; if (!net_resolve_arp(dip, dmac)) return -1;
    uint16_t sp = (uint16_t)(52000U + ((rdtsc() ^ sasy_ticks ^ port) & 0x0FFFU));
    uint32_t seq = (uint32_t)(rdtsc() ^ port);
    net_tcp_send(dmac, dip, sp, port, seq, 0, 0x02, NULL, 0);
    uint8_t rx[1600]; uint64_t end = timer_ms() + 900;
    while (timer_ms() < end) {
        int n = e1k_recv(rx, sizeof(rx));
        if (n >= 42 && rx[12] == 8 && rx[13] == 6) { net_handle_arp(rx, n); continue; }
        if (n >= 54 && rx[12] == 8 && rx[13] == 0 && rx[23] == 6) {
            uint8_t ihl = (uint8_t)((rx[14] & 15) * 4); uint8_t *rt = rx + 14 + ihl;
            if ((((uint16_t)rt[2] << 8) | rt[3]) != sp) continue;
            if ((rt[13] & 0x12) == 0x12) {
                uint32_t ack = (((uint32_t)rt[4]<<24)|((uint32_t)rt[5]<<16)|((uint32_t)rt[6]<<8)|rt[7]) + 1;
                net_tcp_send(dmac, dip, sp, port, seq + 1, ack, 0x10, NULL, 0);
                if (banner && bmax > 0) {
                    banner[0] = 0; uint64_t bend = timer_ms() + 300;
                    while (timer_ms() < bend) {
                        int m = e1k_recv(rx, sizeof(rx));
                        if (m >= 54 && rx[12] == 8 && rx[13] == 0 && rx[23] == 6) {
                            uint16_t ipl = ((uint16_t)rx[16] << 8) | rx[17];
                            uint8_t il = (uint8_t)((rx[14] & 15) * 4), *bt = rx + 14 + il, tl = (uint8_t)((bt[12] >> 4) * 4);
                            int pl = (int)ipl - il - tl;
                            if ((((uint16_t)bt[2]<<8)|bt[3]) == sp && pl > 0) {
                                int cp = pl < bmax - 1 ? pl : bmax - 1;
                                for (int i = 0; i < cp; i++) { char c = (char)bt[tl + i]; banner[i] = (c >= 32 && c <= 126) ? c : ' '; }
                                banner[cp] = 0; break;
                            }
                        } cpu_hlt();
                    }
                }
                net_tcp_send(dmac, dip, sp, port, seq + 1, ack, 0x04, NULL, 0); /* RST */
                return 1; /* OPEN */
            }
            if (rt[13] & 0x04) return 0; /* CLOSED */
        } cpu_hlt();
    }
    return -1; /* TIMEOUT / FILTERED */
}

static void cmd_portcheck(const char *args) {
    if (!net_ready) { t_ln("NIC offline.", C_ERR); return; }
    char host[64], ps[12]; const char *r = next_w(args, host, 64); next_w(r, ps, 12);
    int port = sn_atoi(ps);
    if (!*host || port <= 0 || port > 65535) { t_ln("Usage: portcheck <host|ip> <port>", C_ERR); return; }
    uint32_t dip = 0; if (!parse_ip(host, &dip) && !net_dns_query(host, &dip)) { t_ln("DNS failed.", C_ERR); return; }
    char ban[64] = ""; int st = tcp_probe_one(dip, (uint16_t)port, ban, sizeof(ban));
    t_puts("Port ", C_DIM); t_puts(ps, C_TEXT); t_puts(": ", C_DIM);
    if (st == 1) { t_puts("OPEN", C_OK); if (ban[0]) { t_puts("  [", C_DIM); t_puts(ban, C_ACCENT); t_puts("]", C_DIM); } t_putc('\n', C_TEXT); }
    else if (st == 0) t_ln("CLOSED (RST)", C_WARN);
    else t_ln("FILTERED / TIMEOUT", C_ERR);
}

static void cmd_portscan(const char *args) {
    if (!net_ready) { t_ln("NIC offline.", C_ERR); return; }
    char host[64], p1[12], p2[12];
    const char *r = next_w(args, host, 64); r = next_w(r, p1, 12); next_w(r, p2, 12);
    int a = sn_atoi(p1), b = sn_atoi(p2);
    if (!*host || a <= 0 || b < a || b > 65535) { t_ln("Usage: portscan <host|ip> <start> <end>", C_ERR); return; }
    if (b - a > 63) { b = a + 63; t_ln("[info] Range capped to 64 ports.", C_DIM); }
    uint32_t dip = 0; if (!parse_ip(host, &dip) && !net_dns_query(host, &dip)) { t_ln("DNS failed.", C_ERR); return; }
    char ips[20], pb[8], ban[48]; ip_str(dip, ips);
    t_puts("Scanning ", C_ACCENT); t_ln(ips, C_TEXT);
    int found = 0; uint16_t k;
    for (int p = a; p <= b; p++) {
        xhci_poll(); xhci_poll(); if (kbd_pop(&k) && k == KEY_CTRL_C) { t_ln("^C", C_DIM); break; }
        ban[0] = 0;
        if (tcp_probe_one(dip, (uint16_t)p, ban, sizeof(ban)) == 1) {
            u64_str((uint64_t)p, pb); t_puts("  ", C_TEXT); t_puts(pb, C_OK); t_puts("/tcp OPEN", C_OK);
            if (ban[0]) { t_puts("  ", C_DIM); t_puts(ban, C_ACCENT); }
            t_putc('\n', C_TEXT); found++;
        }
    }
    if (!found) t_ln("No open ports found in range.", C_DIM);
}

/* Defensive HTTP/HTTPS Security Header Inspector */
static void cmd_headers(const char *args) {
    if (!net_ready) { t_ln("NIC offline.", C_ERR); return; }
    char a1[64], a2[64], a3[64];
    const char *r = next_w(args, a1, 64); int tls = 0; const char *host = a1, *path = a2;
    if (s_eq(a1, "-k")) { tls = 1; r = next_w(r, a2, 64); next_w(r, a3, 64); host = a2; path = a3; }
    else next_w(r, a2, 64);
    if (!*host) { t_ln("Usage: headers [-k] <host> [path]", C_ERR); return; }
    if (!*path) path = "/";
    uint32_t dip = 0; if (!parse_ip(host, &dip) && !net_dns_query(host, &dip)) { t_ln("DNS failed.", C_ERR); return; }
    char *hdrs = (char *)kmalloc(4096); if (!hdrs) return;
    memset(hdrs, 0, 4096); uint32_t got = 0;

    if (!tls) {
        net_http_get(host, dip, path, (uint8_t *)hdrs, 4095, &got);
    } else {
        sasy_tcp_t *tcp = (sasy_tcp_t *)kmalloc(sizeof(sasy_tcp_t));
        br_ssl_client_context *sc = (br_ssl_client_context *)kmalloc(sizeof(br_ssl_client_context));
        br_x509_minimal_context *xc = (br_x509_minimal_context *)kmalloc(sizeof(br_x509_minimal_context));
        unsigned char *io = (unsigned char *)kmalloc(BR_SSL_BUFSIZE_BIDI);
        if (tcp && sc && xc && io && sasy_tcp_connect(tcp, dip, 443)) {
            br_ssl_client_init_full(sc, xc, NULL, 0);
            rtc_time_t rt; rtc_read_offset(&rt, 0);
            br_x509_minimal_set_time(xc, rtc_to_br_days(&rt), (uint32_t)rt.hour*3600U+(uint32_t)rt.min*60U+rt.sec);
            sasy_na_ctx_t na = { &sasy_na_vtable, &xc->vtable };
            br_ssl_engine_set_x509(&sc->eng, &na.vtable);
            unsigned char ent[32]; tls_seed_entropy(ent);
            br_ssl_engine_inject_entropy(&sc->eng, ent, 32);
            br_ssl_engine_set_buffer(&sc->eng, io, BR_SSL_BUFSIZE_BIDI, 1);
            br_ssl_client_reset(sc, host, 0);
            char req[256] = ""; s_cat(req,"HEAD ",256); s_cat(req,path,256); s_cat(req," HTTP/1.0\r\nHost: ",256);
            s_cat(req,host,256); s_cat(req,"\r\nConnection: close\r\n\r\n",256);
            size_t rl = s_len(req), ro = 0;
            for (int it = 0; it < 2000; it++) {
                unsigned st = br_ssl_engine_current_state(&sc->eng);
                if (st & BR_SSL_CLOSED) break;
                if (st & BR_SSL_SENDREC) { size_t l=0; unsigned char *b=br_ssl_engine_sendrec_buf(&sc->eng,&l); int w=sasy_tcp_send(tcp,b,l); if(w<=0) break; br_ssl_engine_sendrec_ack(&sc->eng,(size_t)w); continue; }
                if (st & BR_SSL_RECVAPP) { size_t l=0; unsigned char *b=br_ssl_engine_recvapp_buf(&sc->eng,&l); for(size_t i=0;i<l&&got<4090;i++) hdrs[got++]=(char)b[i]; br_ssl_engine_recvapp_ack(&sc->eng,l); continue; }
                if ((st & BR_SSL_SENDAPP) && ro < rl) { size_t l=0; unsigned char *b=br_ssl_engine_sendapp_buf(&sc->eng,&l); size_t cp=rl-ro<l?rl-ro:l; memcpy(b,req+ro,cp); ro+=cp; br_ssl_engine_sendapp_ack(&sc->eng,cp); if(ro==rl) br_ssl_engine_flush(&sc->eng,0); continue; }
                if (st & BR_SSL_RECVREC) { size_t l=0; unsigned char *b=br_ssl_engine_recvrec_buf(&sc->eng,&l); int rd=sasy_tcp_recv(tcp,b,l,3000); if(rd<0) break; if(rd>0) br_ssl_engine_recvrec_ack(&sc->eng,(size_t)rd); continue; }
                break;
            }
            sasy_tcp_close(tcp);
        }
        if (tcp) kfree(tcp); if (sc) kfree(sc); if (xc) kfree(xc); if (io) kfree(io);
    }

    if (!got) { kfree(hdrs); t_ln("No response.", C_ERR); return; }
    for (uint32_t i = 0; i < got; i++) {
        if (hdrs[i] == '\r' && i + 3 < got && hdrs[i+1] == '\n' && hdrs[i+2] == '\r' && hdrs[i+3] == '\n') { hdrs[i] = 0; break; }
    }
    for (uint32_t i = 0; hdrs[i] && i < 600; i++) if (hdrs[i] != '\r') t_putc(hdrs[i], C_TEXT);
    t_putc('\n', C_TEXT);
    static const char *checks[4] = { "strict-transport-security", "content-security-policy", "x-frame-options", "x-content-type-options" };
    for (int c = 0; c < 4; c++) {
        int ok = sn_ci_has(hdrs, checks[c]);
        t_puts(ok ? " [OK]   " : " [MISS] ", ok ? C_OK : C_WARN);
        t_ln(checks[c], C_DIM);
    }
    kfree(hdrs);
}

/* TLS Certificate / Protocol Version Inspector */
static void cmd_cert(const char *host) {
    if (!net_ready || !*host) { t_ln("Usage: cert <host>", C_ERR); return; }
    uint32_t dip = 0; if (!parse_ip(host, &dip) && !net_dns_query(host, &dip)) { t_ln("DNS failed.", C_ERR); return; }
    sasy_tcp_t *tcp = (sasy_tcp_t *)kmalloc(sizeof(sasy_tcp_t));
    br_ssl_client_context *sc = (br_ssl_client_context *)kmalloc(sizeof(br_ssl_client_context));
    br_x509_minimal_context *xc = (br_x509_minimal_context *)kmalloc(sizeof(br_x509_minimal_context));
    unsigned char *io = (unsigned char *)kmalloc(BR_SSL_BUFSIZE_BIDI);
    if (tcp && sc && xc && io && sasy_tcp_connect(tcp, dip, 443)) {
        br_ssl_client_init_full(sc, xc, NULL, 0);
        rtc_time_t rt; rtc_read_offset(&rt, 0);
        br_x509_minimal_set_time(xc, rtc_to_br_days(&rt), (uint32_t)rt.hour*3600U+(uint32_t)rt.min*60U+rt.sec);
        sasy_na_ctx_t na = { &sasy_na_vtable, &xc->vtable };
        br_ssl_engine_set_x509(&sc->eng, &na.vtable);
        unsigned char ent[32]; tls_seed_entropy(ent);
        br_ssl_engine_inject_entropy(&sc->eng, ent, 32);
        br_ssl_engine_set_buffer(&sc->eng, io, BR_SSL_BUFSIZE_BIDI, 1);
        br_ssl_client_reset(sc, host, 0);
        for (int it = 0; it < 600; it++) {
            unsigned st = br_ssl_engine_current_state(&sc->eng);
            if (st & (BR_SSL_CLOSED | BR_SSL_SENDAPP)) break;
            if (st & BR_SSL_SENDREC) { size_t l=0; unsigned char *b=br_ssl_engine_sendrec_buf(&sc->eng,&l); sasy_tcp_send(tcp,b,l); br_ssl_engine_sendrec_ack(&sc->eng,l); continue; }
            if (st & BR_SSL_RECVREC) { size_t l=0; unsigned char *b=br_ssl_engine_recvrec_buf(&sc->eng,&l); int rd=sasy_tcp_recv(tcp,b,l,3000); if(rd<=0) break; br_ssl_engine_recvrec_ack(&sc->eng,(size_t)rd); continue; }
            break;
        }
        unsigned ver = br_ssl_engine_get_version(&sc->eng);
        t_puts("Host:     ", C_ACCENT2); t_ln(host, C_TEXT);
        t_puts("Protocol: ", C_ACCENT2);
        t_ln(ver == BR_TLS12 ? "TLS 1.2" : ver == BR_TLS11 ? "TLS 1.1" : ver == BR_TLS10 ? "TLS 1.0" : "Handshake incomplete", ver == BR_TLS12 ? C_OK : C_WARN);
        t_puts("X.509:    ", C_ACCENT2); t_ln(xc->err == 0 || xc->err == BR_ERR_X509_NOT_TRUSTED ? "Parsed OK (no root CA bundle loaded)" : "Validation error", C_ACCENT);
        sasy_tcp_close(tcp);
    } else t_ln("Connect :443 failed.", C_ERR);
    if (tcp) kfree(tcp); if (sc) kfree(sc); if (xc) kfree(xc); if (io) kfree(io);
}

static int srv_active = 0, srv_port = 8080;
static uint32_t srv_reqs = 0;

static void srv_tick(void) {
    if (!srv_active || !net_ready) return;
    uint8_t rx[1600];
    for (int p = 0; p < 6; p++) {
        int n = e1k_recv(rx, sizeof(rx));
        if (n <= 0) break;
        if (n >= 42 && rx[12] == 8 && rx[13] == 6) { net_handle_arp(rx, n); continue; }
        if (n >= 54 && rx[12] == 8 && rx[13] == 0 && rx[23] == 6) {
            uint8_t ihl = (uint8_t)((rx[14] & 15) * 4), *rt = rx + 14 + ihl;
            uint16_t dp = ((uint16_t)rt[2] << 8) | rt[3], sp = ((uint16_t)rt[0] << 8) | rt[1];
            if (dp != (uint16_t)srv_port) continue;
            uint32_t sip = ((uint32_t)rx[26]<<24)|((uint32_t)rx[27]<<16)|((uint32_t)rx[28]<<8)|rx[29];
            uint32_t sseq = ((uint32_t)rt[4]<<24)|((uint32_t)rt[5]<<16)|((uint32_t)rt[6]<<8)|rx[7];
            uint8_t flags = rt[13];
            if (flags & 0x02) {
                net_tcp_send(rx + 6, sip, (uint16_t)srv_port, sp, 0x5A590001U, sseq + 1, 0x12, NULL, 0);
            } else {
                int plen = (int)(((uint16_t)rx[16]<<8)|rx[17]) - ihl - ((rt[12]>>4)*4);
                if ((flags & 0x08) || plen > 0) {
                    uint32_t ack = sseq + (uint32_t)(plen > 0 ? plen : 0);
                    char body[512] = "", nb[24], st[32] = "HTTP #";
                    s_cat(body, "HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n", 512);
                    s_cat(body, "<html><body style='background:#0b101e;color:#e6edf7;font-family:monospace'>", 512);
                    s_cat(body, "<h1 style='color:#38bdf8'>SASY Edge Server</h1><p>CPU: ", 512); s_cat(body, cpu_brand, 512);
                    s_cat(body, "</p><p>RAM usable: ", 512); u64_str(sys_usable_mb, nb); s_cat(body, nb, 512);
                    s_cat(body, " MB</p><p>Uptime: ", 512); u64_str(pit_uptime_seconds(), nb); s_cat(body, nb, 512);
                    s_cat(body, " s</p><p>Requests: ", 512); u64_str(++srv_reqs, nb); s_cat(body, nb, 512);
                    s_cat(body, "</p></body></html>\n", 512);
                    net_tcp_send(rx + 6, sip, (uint16_t)srv_port, sp, 0x5A590002U, ack, 0x19, body, (uint16_t)s_len(body));
                    s_cat(st, nb, 32); s_cat(st, " 200 OK", 32); set_status(st);
                }
            }
        }
    }
}

static void cmd_serve(const char *args) {
    if (!net_ready) { t_ln("NIC offline.", C_ERR); return; }
    if (s_eq(args, "stop") || s_eq(args, "off")) { srv_active = 0; t_ln("HTTP server stopped.", C_WARN); return; }
    int port = *args ? sn_atoi(args) : 8080;
    if (port <= 0 || port > 65535) port = 8080;
    srv_port = port; srv_active = 1;
    char pb[12], ips[20]; u64_str((uint64_t)port, pb); ip_str(net_ip, ips);
    t_puts("HTTP server running (background) at http://", C_OK); t_puts(ips, C_ACCENT); t_puts(":", C_DIM); t_puts(pb, C_ACCENT);
    t_ln("  ('serve stop' to stop)", C_DIM);
}

#endif
