#ifndef SASY_NET_H
#define SASY_NET_H

#include <stdint.h>
#include <stddef.h>
#include "ahci.h"
#include "hw.h"

static uint16_t net_csum(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data; uint32_t sum = 0;
    for (size_t i = 0; i + 1 < len; i += 2) sum += ((uint32_t)p[i] << 8) | p[i + 1];
    if (len & 1) sum += (uint32_t)p[len - 1] << 8;
    while (sum >> 16) sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)(~sum);
}

static uint16_t tcp_csum(uint32_t sip, uint32_t dip, const uint8_t *tcp, uint16_t len) {
    uint32_t sum = (sip >> 16) + (sip & 0xFFFFU) + (dip >> 16) + (dip & 0xFFFFU) + 6U + len;
    for (size_t i = 0; i + 1 < len; i += 2) sum += ((uint32_t)tcp[i] << 8) | tcp[i + 1];
    if (len & 1) sum += (uint32_t)tcp[len - 1] << 8;
    while (sum >> 16) sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)(~sum);
}

typedef struct __attribute__((packed)) { uint64_t addr; uint16_t len, csum; uint8_t status, err; uint16_t spec; } e1k_rxd_t;
typedef struct __attribute__((packed)) { uint64_t addr; uint16_t len; uint8_t cso, cmd, status, css; uint16_t spec; } e1k_txd_t;

static uint8_t *net_dma = NULL, *e1k_rxb = NULL, *e1k_txb = NULL;
static volatile uint32_t *e1k_mmio = NULL;
static e1k_rxd_t *e1k_rxd = NULL;
static e1k_txd_t *e1k_txd = NULL;
static uint32_t e1k_rxi = 0, e1k_txi = 0;

static int net_ready = 0, net_dhcp_ok = 0;
static uint8_t net_mac[6];
static uint32_t net_ip = 0x0A00020FU, net_mask = 0xFFFFFF00U, net_gw = 0x0A000202U, net_dns = 0x0A000203U;
typedef struct { uint8_t used; uint32_t ip; uint8_t mac[6]; } arp_ent_t;
static arp_ent_t arp_tab[16];

static inline uint32_t e1k_r(uint32_t reg) { return e1k_mmio[reg >> 2]; }
static inline void e1k_w(uint32_t reg, uint32_t v) { e1k_mmio[reg >> 2] = v; }
static int e1k_link_up(void) { return net_ready && ((e1k_r(0x0008) & 2U) != 0); }

static uint16_t e1k_eerd(uint8_t addr) {
    e1k_w(0x0014, ((uint32_t)addr << 8) | 1U);
    for (int i = 0; i < 100000; i++) { uint32_t v = e1k_r(0x0014); if (v & 0x10U) return (uint16_t)(v >> 16); }
    return 0;
}

static int e1k_send(const void *buf, uint16_t len) {
    if (!net_ready || len > 1520) return 0;
    for (int i = 0; i < 100000 && !(e1k_txd[e1k_txi].status & 1U); i++) {}
    if (!(e1k_txd[e1k_txi].status & 1U)) return 0;
    memcpy(e1k_txb + e1k_txi * 2048U, buf, len);
    e1k_txd[e1k_txi].len = len; e1k_txd[e1k_txi].cmd = 0x0B; e1k_txd[e1k_txi].status = 0;
    e1k_txi = (e1k_txi + 1) & 15U;
    __asm__ volatile("" ::: "memory");
    e1k_w(0x3818, e1k_txi);
    return 1;
}

static int e1k_recv(uint8_t *buf, uint16_t max_len) {
    if (!net_ready || !(e1k_rxd[e1k_rxi].status & 1U)) return 0;
    uint16_t len = e1k_rxd[e1k_rxi].len; if (len > max_len) len = max_len;
    memcpy(buf, e1k_rxb + e1k_rxi * 2048U, len);
    e1k_rxd[e1k_rxi].status = 0;
    uint32_t old = e1k_rxi; e1k_rxi = (e1k_rxi + 1) & 15U; e1k_w(0x2818, old);
    return (int)len;
}

static void arp_put(uint32_t ip, const uint8_t mac[6]) {
    for (int i = 0; i < 16; i++) if (arp_tab[i].used && arp_tab[i].ip == ip) { memcpy(arp_tab[i].mac, mac, 6); return; }
    for (int i = 0; i < 16; i++) if (!arp_tab[i].used) { arp_tab[i].used = 1; arp_tab[i].ip = ip; memcpy(arp_tab[i].mac, mac, 6); return; }
}
static int arp_get(uint32_t ip, uint8_t mac[6]) {
    for (int i = 0; i < 16; i++) if (arp_tab[i].used && arp_tab[i].ip == ip) { memcpy(mac, arp_tab[i].mac, 6); return 1; }
    return 0;
}

static void net_send_arp(uint16_t op, uint32_t tip, const uint8_t tmac[6]) {
    uint8_t p[42]; memset(p, 0, 42);
    memcpy(p, tmac, 6); memcpy(p + 6, net_mac, 6);
    p[12] = 8; p[13] = 6; p[15] = 1; p[16] = 8; p[18] = 6; p[19] = 4; p[20] = (uint8_t)(op >> 8); p[21] = (uint8_t)op;
    memcpy(p + 22, net_mac, 6);
    p[28] = (uint8_t)(net_ip >> 24); p[29] = (uint8_t)(net_ip >> 16); p[30] = (uint8_t)(net_ip >> 8); p[31] = (uint8_t)net_ip;
    if (op == 2) memcpy(p + 32, tmac, 6);
    p[38] = (uint8_t)(tip >> 24); p[39] = (uint8_t)(tip >> 16); p[40] = (uint8_t)(tip >> 8); p[41] = (uint8_t)tip;
    e1k_send(p, 42);
}

static void net_build_ip(uint8_t *p, const uint8_t dm[6], uint8_t proto, uint32_t dip, uint16_t pl) {
    memcpy(p, dm, 6); memcpy(p + 6, net_mac, 6); p[12] = 8; p[13] = 0;
    uint8_t *ip = p + 14; memset(ip, 0, 20);
    ip[0] = 0x45; uint16_t t = (uint16_t)(20 + pl); ip[2] = (uint8_t)(t >> 8); ip[3] = (uint8_t)t;
    ip[8] = 64; ip[9] = proto;
    ip[12] = (uint8_t)(net_ip >> 24); ip[13] = (uint8_t)(net_ip >> 16); ip[14] = (uint8_t)(net_ip >> 8); ip[15] = (uint8_t)net_ip;
    ip[16] = (uint8_t)(dip >> 24);    ip[17] = (uint8_t)(dip >> 16);    ip[18] = (uint8_t)(dip >> 8);    ip[19] = (uint8_t)dip;
    uint16_t cs = net_csum(ip, 20); ip[10] = (uint8_t)(cs >> 8); ip[11] = (uint8_t)cs;
}

static void net_handle_arp(const uint8_t *p, int n) {
    if (n < 42) return;
    uint16_t op = ((uint16_t)p[20] << 8) | p[21];
    uint32_t sip = ((uint32_t)p[28] << 24) | ((uint32_t)p[29] << 16) | ((uint32_t)p[30] << 8) | p[31];
    uint32_t tip = ((uint32_t)p[38] << 24) | ((uint32_t)p[39] << 16) | ((uint32_t)p[40] << 8) | p[41];
    arp_put(sip, p + 22);
    if (op == 1 && tip == net_ip) net_send_arp(2, sip, p + 22);
}

static int net_resolve_arp(uint32_t ip, uint8_t out_mac[6]) {
    uint32_t nh = ((ip & net_mask) == (net_ip & net_mask)) ? ip : net_gw;
    if (arp_get(nh, out_mac)) return 1;
    static const uint8_t bc[6] = {255,255,255,255,255,255}; uint8_t rx[1600];
    for (int t = 0; t < 2; t++) {
        net_send_arp(1, nh, bc);
        uint64_t end = timer_ms() + 900;
        while (timer_ms() < end) {
            int n = e1k_recv(rx, sizeof(rx));
            if (n >= 42 && rx[12] == 8 && rx[13] == 6) { net_handle_arp(rx, n); if (arp_get(nh, out_mac)) return 1; }
            cpu_hlt();
        }
    }
    return 0;
}

static int net_dns_query(const char *host, uint32_t *out_ip) {
    uint8_t dm[6]; if (!net_resolve_arp(net_dns, dm)) return 0;
    uint8_t p[300]; memset(p, 0, sizeof(p));
    uint8_t *udp = p + 34, *dns = udp + 8;
    dns[0] = 0x5A; dns[1] = 0x59; dns[2] = 1; dns[5] = 1;
    int q = 12; const char *s = host;
    while (*s && q < 200) {
        int l = 0; while (s[l] && s[l] != '.') l++;
        dns[q++] = (uint8_t)l;
        for (int i = 0; i < l && q < 200; i++) dns[q++] = (uint8_t)s[i];
        s += l; if (*s == '.') s++;
    }
    dns[q++] = 0; dns[q++] = 0; dns[q++] = 1; dns[q++] = 0; dns[q++] = 1;
    uint16_t ul = (uint16_t)(8 + q);
    udp[0] = 0xC0; udp[1] = 0x53; udp[3] = 53; udp[4] = (uint8_t)(ul >> 8); udp[5] = (uint8_t)ul;
    net_build_ip(p, dm, 17, net_dns, ul); e1k_send(p, (uint16_t)(34 + ul));

    uint8_t rx[1600]; uint64_t end = timer_ms() + 2500;
    while (timer_ms() < end) {
        int n = e1k_recv(rx, sizeof(rx));
        if (n >= 42 && rx[12] == 8 && rx[13] == 6) { net_handle_arp(rx, n); continue; }
        if (n >= 54 && rx[12] == 8 && rx[13] == 0 && rx[23] == 17) {
            uint8_t *ru = rx + 34, *rd = ru + 8;
            if (ru[2] == 0xC0 && ru[3] == 0x53 && rd[0] == 0x5A && rd[1] == 0x59) {
                int an = ((int)rd[6] << 8) | rd[7], o = 12;
                while (o < n - 42 && rd[o]) o += rd[o] + 1;
                o += 5;
                for (int a = 0; a < an && o + 12 <= n - 42; a++) {
                    if ((rd[o] & 0xC0) == 0xC0) o += 2; else { while (o < n - 42 && rd[o]) o += rd[o] + 1; o++; }
                    uint16_t tp = ((uint16_t)rd[o] << 8) | rd[o + 1], dl = ((uint16_t)rd[o + 8] << 8) | rd[o + 9];
                    o += 10;
                    if (tp == 1 && dl == 4 && o + 4 <= n - 42) {
                        *out_ip = ((uint32_t)rd[o]<<24)|((uint32_t)rd[o+1]<<16)|((uint32_t)rd[o+2]<<8)|rd[o+3];
                        return 1;
                    }
                    o += dl;
                }
                return 0;
            }
        }
        cpu_hlt();
    }
    return 0;
}

static void dhcp_parse_opts(const uint8_t *rd, int maxo, uint32_t *srv, uint8_t *mtype) {
    int o = 240;
    while (o < maxo && rd[o] != 255) {
        uint8_t opt = rd[o++]; if (!opt) continue; if (o >= maxo) break;
        uint8_t ol = rd[o++]; if (o + ol > maxo) break;
        if (opt == 53 && ol == 1 && mtype) *mtype = rd[o];
        if (opt == 54 && ol == 4 && srv) *srv = ((uint32_t)rd[o]<<24)|((uint32_t)rd[o+1]<<16)|((uint32_t)rd[o+2]<<8)|rd[o+3];
        if (opt == 1 && ol == 4) net_mask = ((uint32_t)rd[o]<<24)|((uint32_t)rd[o+1]<<16)|((uint32_t)rd[o+2]<<8)|rd[o+3];
        if (opt == 3 && ol >= 4) net_gw = ((uint32_t)rd[o]<<24)|((uint32_t)rd[o+1]<<16)|((uint32_t)rd[o+2]<<8)|rd[o+3];
        if (opt == 6 && ol >= 4) net_dns = ((uint32_t)rd[o]<<24)|((uint32_t)rd[o+1]<<16)|((uint32_t)rd[o+2]<<8)|rd[o+3];
        o += ol;
    }
}

/* Full RFC 2131 DHCP DORA (Discover -> Offer -> Request -> Ack) */
static void net_dhcp_dora(void) {
    static const uint8_t bc[6] = {255,255,255,255,255,255};
    uint8_t pkt[360], rx[1600]; uint32_t offer_ip = 0, srv_ip = 0;
    memset(pkt, 0, sizeof(pkt));
    uint8_t *u = pkt + 34, *d = u + 8;
    d[0] = 1; d[1] = 1; d[2] = 6; d[4] = 0x5A; d[5] = 0x59; d[6] = 0x10; d[7] = 0x02;
    memcpy(d + 28, net_mac, 6);
    d[236] = 99; d[237] = 130; d[238] = 83; d[239] = 99;
    d[240] = 53; d[241] = 1; d[242] = 1; d[243] = 255;
    uint16_t ul = 8 + 244; u[1] = 68; u[3] = 67; u[4] = (uint8_t)(ul >> 8); u[5] = (uint8_t)ul;
    net_ip = 0; net_build_ip(pkt, bc, 17, 0xFFFFFFFFU, ul); e1k_send(pkt, (uint16_t)(34 + ul));

    uint64_t end = timer_ms() + 1200;
    while (timer_ms() < end) {
        int n = e1k_recv(rx, sizeof(rx));
        if (n >= 282 && rx[12] == 8 && rx[13] == 0 && rx[23] == 17) {
            uint8_t *rd = rx + 42, mt = 0;
            if (rd[0] == 2 && rd[4] == 0x5A && rd[5] == 0x59 && rd[6] == 0x10 && rd[7] == 0x02) {
                offer_ip = ((uint32_t)rd[16]<<24)|((uint32_t)rd[17]<<16)|((uint32_t)rd[18]<<8)|rd[19];
                dhcp_parse_opts(rd, n - 42, &srv_ip, &mt);
                if (offer_ip && (mt == 2 || mt == 0)) break;
            }
        }
        cpu_hlt();
    }
    if (!offer_ip) { net_ip = 0x0A00020FU; return; }

    /* Send DHCPREQUEST */
    memset(pkt, 0, sizeof(pkt));
    d[0] = 1; d[1] = 1; d[2] = 6; d[4] = 0x5A; d[5] = 0x59; d[6] = 0x10; d[7] = 0x02;
    memcpy(d + 28, net_mac, 6);
    d[236] = 99; d[237] = 130; d[238] = 83; d[239] = 99;
    d[240] = 53; d[241] = 1; d[242] = 3;
    d[243] = 50; d[244] = 4; d[245] = (uint8_t)(offer_ip>>24); d[246] = (uint8_t)(offer_ip>>16); d[247] = (uint8_t)(offer_ip>>8); d[248] = (uint8_t)offer_ip;
    d[249] = 54; d[250] = 4; d[251] = (uint8_t)(srv_ip>>24); d[252] = (uint8_t)(srv_ip>>16); d[253] = (uint8_t)(srv_ip>>8); d[254] = (uint8_t)srv_ip;
    d[255] = 255;
    ul = 8 + 256; u[1] = 68; u[3] = 67; u[4] = (uint8_t)(ul >> 8); u[5] = (uint8_t)ul;
    net_build_ip(pkt, bc, 17, 0xFFFFFFFFU, ul); e1k_send(pkt, (uint16_t)(34 + ul));

    end = timer_ms() + 1200;
    while (timer_ms() < end) {
        int n = e1k_recv(rx, sizeof(rx));
        if (n >= 282 && rx[12] == 8 && rx[13] == 0 && rx[23] == 17) {
            uint8_t *rd = rx + 42, mt = 0;
            if (rd[0] == 2 && rd[4] == 0x5A && rd[5] == 0x59 && rd[6] == 0x10 && rd[7] == 0x02) {
                dhcp_parse_opts(rd, n - 42, NULL, &mt);
                if (mt == 5) { net_ip = offer_ip; net_dhcp_ok = 1; return; }
            }
        }
        cpu_hlt();
    }
    net_ip = offer_ip; net_dhcp_ok = 1;
}

static void net_tcp_send(const uint8_t dmac[6], uint32_t dip, uint16_t sp, uint16_t dp,
                         uint32_t seq, uint32_t ack, uint8_t flags, const void *pay, uint16_t pl) {
    uint8_t p[1520]; memset(p, 0, 54);
    uint8_t *t = p + 34;
    t[0] = (uint8_t)(sp >> 8); t[1] = (uint8_t)sp; t[2] = (uint8_t)(dp >> 8); t[3] = (uint8_t)dp;
    t[4] = (uint8_t)(seq >> 24); t[5] = (uint8_t)(seq >> 16); t[6] = (uint8_t)(seq >> 8); t[7] = (uint8_t)seq;
    t[8] = (uint8_t)(ack >> 24); t[9] = (uint8_t)(ack >> 16); t[10] = (uint8_t)(ack >> 8); t[11] = (uint8_t)ack;
    t[12] = 0x50; t[13] = flags; t[14] = 0x40; t[15] = 0x00; /* 16KB window */
    if (pl > 0 && pay) memcpy(t + 20, pay, pl);
    uint16_t tl = (uint16_t)(20 + pl);
    uint16_t cs = tcp_csum(net_ip, dip, t, tl);
    t[16] = (uint8_t)(cs >> 8); t[17] = (uint8_t)cs;
    net_build_ip(p, dmac, 6, dip, tl);
    e1k_send(p, (uint16_t)(34 + tl));
}

/* Real TCP + HTTP/1.0 GET client */
static int net_http_get(const char *host, uint32_t dip, const char *path,
                        uint8_t *out, uint32_t max_out, uint32_t *out_len) {
    uint8_t dmac[6]; if (!net_resolve_arp(dip, dmac)) return -1;
    uint16_t sp = (uint16_t)(49152U + (sasy_ticks & 0x0FFFU));
    uint32_t seq = (uint32_t)(rdtsc() ^ 0x5A591234U), ack = 0;

    net_tcp_send(dmac, dip, sp, 80, seq, 0, 0x02, NULL, 0); /* SYN */
    uint8_t rx[1600]; uint64_t end = timer_ms() + 3000; int conn = 0;
    while (timer_ms() < end) {
        int n = e1k_recv(rx, sizeof(rx));
        if (n >= 42 && rx[12] == 8 && rx[13] == 6) { net_handle_arp(rx, n); continue; }
        if (n >= 54 && rx[12] == 8 && rx[13] == 0 && rx[23] == 6) {
            uint8_t *rt = rx + 34;
            uint16_t rp = ((uint16_t)rt[2] << 8) | rt[3];
            if (rp == sp && (rt[13] & 0x12) == 0x12) {
                uint32_t sseq = ((uint32_t)rt[4]<<24)|((uint32_t)rt[5]<<16)|((uint32_t)rt[6]<<8)|rt[7];
                seq++; ack = sseq + 1; conn = 1; break;
            }
            if (rp == sp && (rt[13] & 0x04)) return -2;
        }
        cpu_hlt();
    }
    if (!conn) return -2;
    net_tcp_send(dmac, dip, sp, 80, seq, ack, 0x10, NULL, 0); /* ACK */

    char req[256]; uint16_t rl = 0;
    const char *p1 = "GET ", *p2 = " HTTP/1.0\r\nHost: ", *p3 = "\r\nUser-Agent: SASY\r\nConnection: close\r\n\r\n";
    while (*p1 && rl < 240) req[rl++] = *p1++;
    for (int i = 0; path[i] && rl < 200; i++) req[rl++] = path[i];
    while (*p2 && rl < 240) req[rl++] = *p2++;
    for (int i = 0; host[i] && rl < 220; i++) req[rl++] = host[i];
    while (*p3 && rl < 255) req[rl++] = *p3++;
    net_tcp_send(dmac, dip, sp, 80, seq, ack, 0x18, req, rl); /* PSH+ACK */
    seq += rl;

    uint32_t got = 0; end = timer_ms() + 6000;
    uint16_t k;
    while (timer_ms() < end) {
        if (kbd_pop(&k) && k == KEY_CTRL_C) break;
        int n = e1k_recv(rx, sizeof(rx));
        if (n >= 42 && rx[12] == 8 && rx[13] == 6) { net_handle_arp(rx, n); continue; }
        if (n >= 54 && rx[12] == 8 && rx[13] == 0 && rx[23] == 6) {
            uint16_t iplen = ((uint16_t)rx[16] << 8) | rx[17];
            uint8_t ihl = (uint8_t)((rx[14] & 0x0F) * 4);
            uint8_t *rt = rx + 14 + ihl;
            uint16_t rp = ((uint16_t)rt[2] << 8) | rt[3];
            if (rp != sp) continue;
            uint8_t thl = (uint8_t)((rt[12] >> 4) * 4);
            uint32_t sseq = ((uint32_t)rt[4]<<24)|((uint32_t)rt[5]<<16)|((uint32_t)rt[6]<<8)|rt[7];
            int plen = (int)iplen - ihl - thl;
            if (plen > 0 && sseq == ack) {
                uint32_t cp = (uint32_t)plen;
                if (got + cp > max_out) cp = max_out - got;
                if (cp > 0) { memcpy(out + got, rt + thl, cp); got += cp; }
                ack += (uint32_t)plen;
                net_tcp_send(dmac, dip, sp, 80, seq, ack, 0x10, NULL, 0);
                end = timer_ms() + 4000;
            }
            if (rt[13] & 0x01) { /* FIN */
                ack++; net_tcp_send(dmac, dip, sp, 80, seq, ack, 0x11, NULL, 0); break;
            }
            if (rt[13] & 0x04) break; /* RST */
        }
        cpu_hlt();
    }
    if (out_len) *out_len = got;
    return 0;
}

static void net_init(void) {
    static const uint16_t intel_ids[] = {
        0x100E,0x100F,0x1004,0x1008,0x10D3,0x10EA,0x10EB,0x10EF,0x10F0,
        0x1502,0x1503,0x153A,0x153B,0x155A,0x15B7,0x15B8,0x15D7,0x15D8
    };
    net_ready = 0; net_dhcp_ok = 0; e1k_mmio = NULL; memset(arp_tab, 0, sizeof(arp_tab));
    for (uint16_t b = 0; b < 256 && !e1k_mmio; b++) {
        for (uint8_t d = 0; d < 32 && !e1k_mmio; d++) {
            uint32_t id = pci_r32((uint8_t)b, d, 0, 0);
            if (id == 0xFFFFFFFFU || (id & 0xFFFFU) != 0x8086U) continue;
            uint16_t dev = (uint16_t)(id >> 16);
            for (size_t i = 0; i < sizeof(intel_ids) / sizeof(intel_ids[0]); i++) {
                if (dev == intel_ids[i]) {
                    pci_w32((uint8_t)b, d, 0, 0x04, pci_r32((uint8_t)b, d, 0, 0x04) | 0x06U);
                    uint32_t bar0 = pci_r32((uint8_t)b, d, 0, 0x10) & ~0xFU;
                    if (bar0) e1k_mmio = (volatile uint32_t *)(uintptr_t)bar0;
                    break;
                }
            }
        }
    }
    if (!e1k_mmio || !net_dma) return;
    e1k_w(0x00D8, 0xFFFFFFFFU);
    e1k_w(0x0000, e1k_r(0x0000) | (1U << 26));
    for (volatile int i = 0; i < 100000; i++) {}
    e1k_w(0x00D8, 0xFFFFFFFFU);
    e1k_w(0x0000, e1k_r(0x0000) | (1U << 6));

    uint32_t ral = e1k_r(0x5400), rah = e1k_r(0x5404);
    if (ral || (rah & 0xFFFFU)) {
        net_mac[0] = (uint8_t)ral; net_mac[1] = (uint8_t)(ral >> 8);
        net_mac[2] = (uint8_t)(ral >> 16); net_mac[3] = (uint8_t)(ral >> 24);
        net_mac[4] = (uint8_t)rah; net_mac[5] = (uint8_t)(rah >> 8);
    } else {
        uint16_t w0 = e1k_eerd(0), w1 = e1k_eerd(1), w2 = e1k_eerd(2);
        net_mac[0] = (uint8_t)w0; net_mac[1] = (uint8_t)(w0 >> 8);
        net_mac[2] = (uint8_t)w1; net_mac[3] = (uint8_t)(w1 >> 8);
        net_mac[4] = (uint8_t)w2; net_mac[5] = (uint8_t)(w2 >> 8);
    }
    for (uint32_t i = 0; i < 128; i++) e1k_w(0x5200 + i * 4, 0);

    e1k_rxd = (e1k_rxd_t *)net_dma; e1k_txd = (e1k_txd_t *)(net_dma + 4096);
    e1k_rxb = net_dma + 8192; e1k_txb = net_dma + 8192 + 32768;
    memset(e1k_rxd, 0, 256); memset(e1k_txd, 0, 256);
    for (int i = 0; i < 16; i++) {
        e1k_rxd[i].addr = (uint64_t)(uintptr_t)(e1k_rxb + i * 2048U);
        e1k_txd[i].addr = (uint64_t)(uintptr_t)(e1k_txb + i * 2048U);
        e1k_txd[i].status = 1;
    }
    e1k_rxi = 0; e1k_txi = 0;
    uint64_t ra = (uint64_t)(uintptr_t)e1k_rxd, ta = (uint64_t)(uintptr_t)e1k_txd;
    e1k_w(0x2800, (uint32_t)ra); e1k_w(0x2804, (uint32_t)(ra >> 32));
    e1k_w(0x2808, 256); e1k_w(0x2810, 0); e1k_w(0x2818, 15);
    e1k_w(0x0100, (1U << 1) | (1U << 4) | (1U << 15) | (1U << 26));
    e1k_w(0x3800, (uint32_t)ta); e1k_w(0x3804, (uint32_t)(ta >> 32));
    e1k_w(0x3808, 256); e1k_w(0x3810, 0); e1k_w(0x3818, 0);
    e1k_w(0x0400, (1U << 1) | (1U << 3) | (0x0FU << 4) | (0x40U << 12));
    e1k_w(0x0410, 0x0060200AU);

    net_ready = 1;
    net_dhcp_dora();
}

#endif
