#ifndef SASY_TLS_H
#define SASY_TLS_H

#include <stdint.h>
#include <stddef.h>
#include <bearssl.h>
#include "hw.h"
#include "mem.h"
#include "net.h"

/* Real BearSSL X.509 no-anchor wrapper (used ONLY when -k is explicitly passed) */
typedef struct {
    const br_x509_class *vtable;
    const br_x509_class **inner;
} sasy_na_ctx_t;

static void na_start_chain(const br_x509_class **ctx, const char *sname) {
    sasy_na_ctx_t *c = (sasy_na_ctx_t *)ctx; (*c->inner)->start_chain(c->inner, sname);
}
static void na_start_cert(const br_x509_class **ctx, uint32_t len) {
    sasy_na_ctx_t *c = (sasy_na_ctx_t *)ctx; (*c->inner)->start_cert(c->inner, len);
}
static void na_append(const br_x509_class **ctx, const unsigned char *buf, size_t len) {
    sasy_na_ctx_t *c = (sasy_na_ctx_t *)ctx; (*c->inner)->append(c->inner, buf, len);
}
static void na_end_cert(const br_x509_class **ctx) {
    sasy_na_ctx_t *c = (sasy_na_ctx_t *)ctx; (*c->inner)->end_cert(c->inner);
}
static unsigned na_end_chain(const br_x509_class **ctx) {
    sasy_na_ctx_t *c = (sasy_na_ctx_t *)ctx;
    unsigned err = (*c->inner)->end_chain(c->inner);
    return (err == BR_ERR_X509_NOT_TRUSTED) ? 0U : err;
}
static const br_x509_pkey *na_get_pkey(const br_x509_class *const *ctx, unsigned *usages) {
    const sasy_na_ctx_t *c = (const sasy_na_ctx_t *)ctx;
    return (*c->inner)->get_pkey(c->inner, usages);
}

static const br_x509_class sasy_na_vtable = {
    sizeof(sasy_na_ctx_t),
    na_start_chain, na_start_cert, na_append, na_end_cert, na_end_chain, na_get_pkey
};

/* BearSSL day counter: days since 0000-01-01 (1970-01-01 = 719528) */
static uint32_t rtc_to_br_days(const rtc_time_t *rt) {
    int y = (int)rt->year, m = (int)rt->month, d = (int)rt->day;
    y -= (m <= 2);
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153U * (unsigned)(m + (m > 2 ? -3 : 9)) + 2U) / 5U + (unsigned)d - 1U;
    unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
    return (uint32_t)(era * 146097 + (int)doe + 60);
}

/* Mix hardware entropy (rdtsc + PIT + CMOS RTC + NIC MAC) */
static void tls_seed_entropy(unsigned char out[32]) {
    rtc_time_t rt; rtc_read_offset(&rt, 0);
    uint64_t x = rdtsc() ^ (sasy_ticks * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)rt.sec << 24) ^ ((uint64_t)rt.min << 16);
    for (int i = 0; i < 6; i++) x = (x * 6364136223846793005ULL + 1442695040888963407ULL) ^ net_mac[i];
    for (int i = 0; i < 32; i++) {
        x = (x ^ rdtsc()) * 6364136223846793005ULL + 1ULL;
        out[i] = (unsigned char)(x >> 56);
    }
}

/* Persistent streaming TCP connection for TLS records */
typedef struct {
    uint8_t dmac[6];
    uint32_t dip, seq, ack;
    uint16_t sp, dp;
    int closed;
    uint8_t rbuf[4096];
    uint32_t rlen, rpos;
} sasy_tcp_t;

static int sasy_tcp_connect(sasy_tcp_t *t, uint32_t dip, uint16_t dp) {
    memset(t, 0, sizeof(*t));
    if (!net_resolve_arp(dip, t->dmac)) return 0;
    t->dip = dip; t->dp = dp;
    t->sp = (uint16_t)(50000U + ((rdtsc() ^ sasy_ticks) & 0x1FFFU));
    t->seq = (uint32_t)(rdtsc() ^ 0xB5A59123U);
    net_tcp_send(t->dmac, t->dip, t->sp, t->dp, t->seq, 0, 0x02, NULL, 0);

    uint8_t rx[1600]; uint64_t end = timer_ms() + 4000;
    while (timer_ms() < end) {
        int n = e1k_recv(rx, sizeof(rx));
        if (n >= 42 && rx[12] == 8 && rx[13] == 6) { net_handle_arp(rx, n); continue; }
        if (n >= 54 && rx[12] == 8 && rx[13] == 0 && rx[23] == 6) {
            uint8_t ihl = (uint8_t)((rx[14] & 15) * 4);
            uint8_t *rt = rx + 14 + ihl;
            uint16_t rp = ((uint16_t)rt[2] << 8) | rt[3];
            if (rp == t->sp && (rt[13] & 0x12) == 0x12) {
                uint32_t sseq = ((uint32_t)rt[4]<<24)|((uint32_t)rt[5]<<16)|((uint32_t)rt[6]<<8)|rt[7];
                t->seq++; t->ack = sseq + 1;
                net_tcp_send(t->dmac, t->dip, t->sp, t->dp, t->seq, t->ack, 0x10, NULL, 0);
                return 1;
            }
            if (rp == t->sp && (rt[13] & 0x04)) return 0;
        }
        cpu_hlt();
    }
    return 0;
}

static int sasy_tcp_send(sasy_tcp_t *t, const unsigned char *buf, size_t len) {
    size_t off = 0;
    while (off < len && !t->closed) {
        uint16_t ch = (uint16_t)((len - off > 1300) ? 1300 : (len - off));
        net_tcp_send(t->dmac, t->dip, t->sp, t->dp, t->seq, t->ack, 0x18, buf + off, ch);
        t->seq += ch; off += ch;
    }
    return (int)off;
}

static int sasy_tcp_recv(sasy_tcp_t *t, unsigned char *buf, size_t max_len, uint64_t timeout_ms) {
    if (t->rpos < t->rlen) {
        size_t cp = t->rlen - t->rpos; if (cp > max_len) cp = max_len;
        memcpy(buf, t->rbuf + t->rpos, cp); t->rpos += (uint32_t)cp;
        if (t->rpos == t->rlen) { t->rpos = 0; t->rlen = 0; }
        return (int)cp;
    }
    if (t->closed) return -1;
    uint8_t rx[1600]; uint64_t end = timer_ms() + timeout_ms; uint16_t k;
    while (timer_ms() < end) {
        xhci_poll(); xhci_poll(); if (kbd_pop(&k) && k == KEY_CTRL_C) { t->closed = 1; return -1; }
        int n = e1k_recv(rx, sizeof(rx));
        if (n >= 42 && rx[12] == 8 && rx[13] == 6) { net_handle_arp(rx, n); continue; }
        if (n >= 54 && rx[12] == 8 && rx[13] == 0 && rx[23] == 6) {
            uint16_t iplen = ((uint16_t)rx[16] << 8) | rx[17];
            uint8_t ihl = (uint8_t)((rx[14] & 15) * 4);
            uint8_t *rt = rx + 14 + ihl;
            uint16_t rp = ((uint16_t)rt[2] << 8) | rt[3];
            if (rp != t->sp) continue;
            uint8_t thl = (uint8_t)((rt[12] >> 4) * 4);
            uint32_t sseq = ((uint32_t)rt[4]<<24)|((uint32_t)rt[5]<<16)|((uint32_t)rt[6]<<8)|rt[7];
            int plen = (int)iplen - ihl - thl;
            if (plen > 0 && sseq == t->ack) {
                t->ack += (uint32_t)plen;
                net_tcp_send(t->dmac, t->dip, t->sp, t->dp, t->seq, t->ack, 0x10, NULL, 0);
                size_t cp = (size_t)plen < max_len ? (size_t)plen : max_len;
                memcpy(buf, rt + thl, cp);
                if ((size_t)plen > cp) {
                    uint32_t rem = (uint32_t)((size_t)plen - cp);
                    if (rem > sizeof(t->rbuf)) rem = sizeof(t->rbuf);
                    memcpy(t->rbuf, rt + thl + cp, rem); t->rlen = rem; t->rpos = 0;
                }
                return (int)cp;
            }
            if (rt[13] & 0x05) { /* FIN or RST */
                if (rt[13] & 0x01) { t->ack++; net_tcp_send(t->dmac, t->dip, t->sp, t->dp, t->seq, t->ack, 0x11, NULL, 0); }
                t->closed = 1; return -1;
            }
        }
        cpu_hlt();
    }
    return 0;
}

static void sasy_tcp_close(sasy_tcp_t *t) {
    if (!t->closed) {
        net_tcp_send(t->dmac, t->dip, t->sp, t->dp, t->seq, t->ack, 0x11, NULL, 0);
        t->closed = 1;
    }
}

static void cmd_https(const char *args) {
    if (!net_ready) { t_ln("NIC offline.", C_ERR); return; }
    char a1[64], a2[64], a3[64];
    const char *r = next_w(args, a1, 64);
    int insecure = 0; const char *host = a1, *path = a2;
    if (s_eq(a1, "-k")) { insecure = 1; r = next_w(r, a2, 64); next_w(r, a3, 64); host = a2; path = a3; }
    else next_w(r, a2, 64);
    if (!*host) { t_ln("Usage: https [-k] <host> [path]", C_ERR); return; }
    if (!*path) path = "/";
    if (insecure) t_ln("[!] TLS: skipping CA chain check (-k)", C_WARN);

    uint32_t dip = 0;
    if (!parse_ip(host, &dip) && !net_dns_query(host, &dip)) { t_ln("DNS lookup failed.", C_ERR); return; }

    sasy_tcp_t *tcp = (sasy_tcp_t *)kmalloc(sizeof(sasy_tcp_t));
    br_ssl_client_context *sc = (br_ssl_client_context *)kmalloc(sizeof(br_ssl_client_context));
    br_x509_minimal_context *xc = (br_x509_minimal_context *)kmalloc(sizeof(br_x509_minimal_context));
    unsigned char *iobuf = (unsigned char *)kmalloc(BR_SSL_BUFSIZE_BIDI);
    if (!tcp || !sc || !xc || !iobuf) { t_ln("Out of heap.", C_ERR); goto done; }

    t_puts("TLS connecting to ", C_DIM); t_puts(host, C_ACCENT); t_ln(":443 ...", C_DIM);
    if (!sasy_tcp_connect(tcp, dip, 443)) { t_ln("TCP connect :443 failed.", C_ERR); goto done; }

    br_ssl_client_init_full(sc, xc, NULL, 0);
    rtc_time_t rt; rtc_read_offset(&rt, 0);
    br_x509_minimal_set_time(xc, rtc_to_br_days(&rt), (uint32_t)rt.hour * 3600U + (uint32_t)rt.min * 60U + rt.sec);

    sasy_na_ctx_t na;
    if (insecure) {
        na.vtable = &sasy_na_vtable;
        na.inner = &xc->vtable;
        br_ssl_engine_set_x509(&sc->eng, &na.vtable);
    }

    unsigned char ent[32]; tls_seed_entropy(ent);
    br_ssl_engine_inject_entropy(&sc->eng, ent, sizeof(ent));
    br_ssl_engine_set_buffer(&sc->eng, iobuf, BR_SSL_BUFSIZE_BIDI, 1);
    if (!br_ssl_client_reset(sc, host, 0)) { t_ln("TLS reset failed.", C_ERR); goto done; }

    /* Build HTTP/1.0 GET request */
    char req[256]; req[0] = 0;
    s_cat(req, "GET ", 256); s_cat(req, path, 256); s_cat(req, " HTTP/1.0\r\nHost: ", 256);
    s_cat(req, host, 256); s_cat(req, "\r\nUser-Agent: SASY-BearSSL\r\nConnection: close\r\n\r\n", 256);
    size_t req_len = s_len(req), req_off = 0;
    uint32_t shown = 0, total = 0; int closed_sent = 0;

    for (int iter = 0; iter < 4000; iter++) {
        unsigned st = br_ssl_engine_current_state(&sc->eng);
        if (st & BR_SSL_CLOSED) {
            int err = br_ssl_engine_last_error(&sc->eng);
            if (err != 0) {
                char eb[12]; u64_str((uint64_t)err, eb);
                t_puts("TLS error code: ", C_ERR); t_ln(eb, C_TEXT);
                if (err == BR_ERR_X509_NOT_TRUSTED) t_ln("No CA trust anchors loaded (retry with -k).", C_WARN);
            }
            break;
        }
        if (st & BR_SSL_SENDREC) {
            size_t len = 0; unsigned char *buf = br_ssl_engine_sendrec_buf(&sc->eng, &len);
            int w = sasy_tcp_send(tcp, buf, len);
            if (w <= 0) break;
            br_ssl_engine_sendrec_ack(&sc->eng, (size_t)w);
            continue;
        }
        if (st & BR_SSL_RECVAPP) {
            size_t len = 0; unsigned char *buf = br_ssl_engine_recvapp_buf(&sc->eng, &len);
            for (size_t i = 0; i < len; i++) {
                total++;
                if (shown < 1024 && buf[i] != '\r') {
                    char c = (char)buf[i];
                    t_putc((c >= 32 && c <= 126) || c == '\n' ? c : '.', C_TEXT);
                    shown++;
                }
            }
            br_ssl_engine_recvapp_ack(&sc->eng, len);
            continue;
        }
        if ((st & BR_SSL_SENDAPP) && req_off < req_len) {
            size_t len = 0; unsigned char *buf = br_ssl_engine_sendapp_buf(&sc->eng, &len);
            size_t cp = req_len - req_off; if (cp > len) cp = len;
            memcpy(buf, req + req_off, cp); req_off += cp;
            br_ssl_engine_sendapp_ack(&sc->eng, cp);
            if (req_off == req_len) br_ssl_engine_flush(&sc->eng, 0);
            continue;
        }
        if (st & BR_SSL_RECVREC) {
            size_t len = 0; unsigned char *buf = br_ssl_engine_recvrec_buf(&sc->eng, &len);
            int rd = sasy_tcp_recv(tcp, buf, len, 4000);
            if (rd < 0) { if (!closed_sent) { br_ssl_engine_close(&sc->eng); closed_sent = 1; } break; }
            if (rd > 0) br_ssl_engine_recvrec_ack(&sc->eng, (size_t)rd);
            continue;
        }
        break;
    }
    if (shown) { t_putc('\n', C_TEXT); char nb[16]; u64_str(total, nb); t_puts("[TLS] Received ", C_OK); t_puts(nb, C_TEXT); t_ln(" decrypted bytes.", C_DIM); }

done:
    if (tcp) { sasy_tcp_close(tcp); kfree(tcp); }
    if (sc) kfree(sc);
    if (xc) kfree(xc);
    if (iobuf) kfree(iobuf);
}

#endif
