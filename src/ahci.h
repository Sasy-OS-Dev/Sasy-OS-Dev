#ifndef SASY_AHCI_H
#define SASY_AHCI_H

#include <stdint.h>
#include <stddef.h>
#include "hw.h"

extern void *memset(void *d, int c, size_t n);
extern void *memcpy(void *d, const void *s, size_t n);

static uint32_t pci_r32(uint8_t b, uint8_t d, uint8_t f, uint8_t off) {
    outl(0xCF8, 0x80000000U | ((uint32_t)b << 16) | ((uint32_t)d << 11) | ((uint32_t)f << 8) | (off & 0xFCU));
    return inl(0xCFC);
}
static void pci_w32(uint8_t b, uint8_t d, uint8_t f, uint8_t off, uint32_t v) {
    outl(0xCF8, 0x80000000U | ((uint32_t)b << 16) | ((uint32_t)d << 11) | ((uint32_t)f << 8) | (off & 0xFCU));
    outl(0xCFC, v);
}

typedef struct {
    volatile uint32_t clb, clbu, fb, fbu, is, ie, cmd, rsv0, tfd, sig, ssts, sctl, serr, sact, ci, sntf, fbs;
    uint32_t rsv1[11], vendor[4];
} ahci_port_t;

typedef struct {
    volatile uint32_t cap, ghc, is, pi, vs, ccc_ctl, ccc_pts, em_loc, em_ctl, cap2, bohc;
    uint8_t rsv[0x100 - 0x2C];
    ahci_port_t ports[32];
} ahci_hba_t;

typedef struct __attribute__((packed)) {
    uint8_t flags, pmp; uint16_t prdtl; volatile uint32_t prdbc; uint32_t ctba, ctbau, rsv[4];
} ahci_ch_t;
typedef struct __attribute__((packed)) { uint32_t dba, dbau, rsv, dbc; } ahci_prdt_t;
typedef struct __attribute__((packed)) { uint8_t cfis[64], acmd[16], rsv[48]; ahci_prdt_t prdt[1]; } ahci_ct_t;

static uint8_t *ahci_dma = NULL;
static ahci_hba_t *ahci_hba = NULL;
static int ahci_ports[8], ahci_port_count = 0, ahci_active_port = -1;

static int ahci_cmd(int pi, uint64_t lba, uint8_t *buf, uint8_t ata_cmd, int is_write, int has_data) {
    if (!ahci_hba || !ahci_dma || pi < 0 || pi >= 32) return 0;
    ahci_port_t *p = &ahci_hba->ports[pi];
    for (int i = 0; i < 1000000 && (p->tfd & 0x88U); i++) {}
    if (p->tfd & 0x88U) return 0;
    p->cmd &= ~0x11U;
    for (int i = 0; i < 500000 && (p->cmd & 0xC000U); i++) {}

    uint64_t clb = (uint64_t)(uintptr_t)ahci_dma, fb = clb + 4096, ctba = clb + 8192;
    uint8_t *db = ahci_dma + 12288;
    memset((void *)(uintptr_t)clb, 0, 32);
    memset((void *)(uintptr_t)ctba, 0, sizeof(ahci_ct_t));
    if (has_data && is_write) memcpy(db, buf, 512);

    p->clb = (uint32_t)clb; p->clbu = (uint32_t)(clb >> 32);
    p->fb = (uint32_t)fb;   p->fbu = (uint32_t)(fb >> 32);
    p->is = 0xFFFFFFFFU;    p->serr = 0xFFFFFFFFU;
    p->cmd |= 0x11U;

    ahci_ch_t *ch = (ahci_ch_t *)(uintptr_t)clb;
    ch->flags = (uint8_t)(5U | ((has_data && is_write) ? 0x40U : 0U));
    ch->prdtl = has_data ? 1 : 0;
    ch->ctba = (uint32_t)ctba; ch->ctbau = (uint32_t)(ctba >> 32);

    ahci_ct_t *ct = (ahci_ct_t *)(uintptr_t)ctba;
    if (has_data) {
        ct->prdt[0].dba = (uint32_t)(uintptr_t)db;
        ct->prdt[0].dbau = (uint32_t)((uint64_t)(uintptr_t)db >> 32);
        ct->prdt[0].dbc = 511U;
    }
    uint8_t *f = ct->cfis;
    f[0] = 0x27; f[1] = 0x80; f[2] = ata_cmd;
    f[4] = (uint8_t)lba; f[5] = (uint8_t)(lba >> 8); f[6] = (uint8_t)(lba >> 16);
    f[7] = 0x40;
    f[8] = (uint8_t)(lba >> 24); f[9] = (uint8_t)(lba >> 32); f[10] = (uint8_t)(lba >> 40);
    f[12] = has_data ? 1 : 0;

    __asm__ volatile("" ::: "memory");
    p->ci = 1U;
    for (int i = 0; i < 4000000; i++) {
        if (!(p->ci & 1U)) break;
        if (p->is & (1U << 30)) return 0;
    }
    if ((p->ci & 1U) || (p->is & (1U << 30)) || (p->tfd & 1U)) return 0;
    if (has_data && !is_write) memcpy(buf, db, 512);
    return 1;
}

static int ahci_read(uint64_t lba, uint8_t *buf)        { return ahci_cmd(ahci_active_port, lba, buf, 0x25, 0, 1); }
static int ahci_write(uint64_t lba, const uint8_t *buf) { return ahci_cmd(ahci_active_port, lba, (uint8_t *)buf, 0x35, 1, 1); }
static int ahci_flush(void)                             { return ahci_cmd(ahci_active_port, 0, NULL, 0xEA, 0, 0); }

static void ahci_init(void) {
    ahci_hba = NULL; ahci_port_count = 0; ahci_active_port = -1;
    for (uint16_t b = 0; b < 256 && !ahci_hba; b++) {
        for (uint8_t d = 0; d < 32 && !ahci_hba; d++) {
            if (pci_r32((uint8_t)b, d, 0, 0) == 0xFFFFFFFFU) continue;
            uint8_t nfn = ((pci_r32((uint8_t)b, d, 0, 0x0C) >> 16) & 0x80) ? 8 : 1;
            for (uint8_t f = 0; f < nfn; f++) {
                uint32_t cls = pci_r32((uint8_t)b, d, f, 0x08);
                if (((cls >> 24) & 0xFF) == 1 && ((cls >> 16) & 0xFF) == 6 && ((cls >> 8) & 0xFF) == 1) {
                    pci_w32((uint8_t)b, d, f, 0x04, pci_r32((uint8_t)b, d, f, 0x04) | 0x06U);
                    uint32_t bar5 = pci_r32((uint8_t)b, d, f, 0x24) & ~0xFU;
                    if (bar5) { ahci_hba = (ahci_hba_t *)(uintptr_t)bar5; break; }
                }
            }
        }
    }
    if (!ahci_hba) return;
    /* Real PC BIOS/OS Handoff (BOHC) when supported by motherboard */
    if (ahci_hba->cap2 & 1U) {
        ahci_hba->bohc |= 2U; /* OOS: OS Owned Semaphore */
        for (int i = 0; i < 1000000 && (ahci_hba->bohc & 1U); i++) {}
        for (int i = 0; i < 500000  && (ahci_hba->bohc & 8U); i++) {}
    }
    ahci_hba->ghc |= (1U << 31);
    uint32_t pi = ahci_hba->pi;
    for (int i = 0; i < 32 && ahci_port_count < 8; i++) {
        if (!(pi & (1U << i))) continue;
        ahci_port_t *p = &ahci_hba->ports[i];
        if ((p->ssts & 0x0FU) == 3U && ((p->ssts >> 8) & 0x0FU) == 1U && p->sig == 0x00000101U) {
            ahci_ports[ahci_port_count++] = i;
        }
    }
}

#endif
