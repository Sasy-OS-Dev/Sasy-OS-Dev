#ifndef SASY_RING3_H
#define SASY_RING3_H

#include <stdint.h>
#include <stddef.h>
#include "hw.h"

static inline uint64_t rdmsr(uint32_t m) { uint32_t lo, hi; __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(m)); return ((uint64_t)hi << 32) | lo; }
static inline void wrmsr(uint32_t m, uint64_t v) { __asm__ volatile("wrmsr" : : "c"(m), "a"((uint32_t)v), "d"((uint32_t)(v >> 32))); }
static inline uint64_t read_cr3(void) { uint64_t v; __asm__ volatile("movq %%cr3, %0" : "=r"(v)); return v; }
static inline void flush_tlb(void) { uint64_t c = read_cr3(); __asm__ volatile("movq %0, %%cr3" : : "r"(c) : "memory"); }

typedef struct __attribute__((packed)) {
    uint32_t rsv0;
    uint64_t rsp0, rsp1, rsp2, rsv1, ist[7], rsv2;
    uint16_t rsv3, iomap_base;
} tss64_t;

static uint64_t r3_gdt[7];
static tss64_t sasy_tss;
static uint8_t r3_irq_stack[8192] __attribute__((aligned(16)));
static uint8_t r3_user_code[4096] __attribute__((aligned(4096)));
static uint8_t r3_user_stack[4096] __attribute__((aligned(4096)));
static uint64_t r3_pt_pool[4][512] __attribute__((aligned(4096)));
static int r3_pt_used = 0;

uint64_t r3_saved_krsp = 0;
uint64_t r3_kern_rsp = 0;
uint64_t r3_user_rsp = 0;
volatile int r3_exit_code = -1;
static volatile int r3_active = 0;
static int r3_ready = 0;

extern void syscall_entry_stub(void);
extern uint8_t r3_demo_start[], r3_demo_end[];
extern uint8_t r3_fault_start[], r3_fault_end[];
extern int r3_enter_user(uint64_t entry, uint64_t usp);

int64_t sasy_syscall_handler(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)a1;
    if (num == 1) { /* SYS_WRITE(fd=1, buf, len) */
        const char *s = (const char *)(uintptr_t)a2;
        uint64_t len = a3;
        if (len > 256) len = 256;
        for (uint64_t i = 0; i < len; i++) t_putc(s[i], C_OK);
        return (int64_t)len;
    }
    if (num == 60) { /* SYS_EXIT(code) */
        r3_exit_code = (int)a1;
        return -9999; /* sentinel tells stub to return to Ring 0 caller */
    }
    return -1;
}

__asm__(
    ".text\n"
    ".globl syscall_entry_stub\n"
    "syscall_entry_stub:\n"
    "  movq %rsp, r3_user_rsp(%rip)\n"
    "  movq r3_kern_rsp(%rip), %rsp\n"
    "  pushq %rcx\n" /* user RIP */
    "  pushq %r11\n" /* user RFLAGS */
    "  pushq %rbp\n pushq %rdi\n pushq %rsi\n pushq %rdx\n"
    "  pushq %r8\n  pushq %r9\n  pushq %r10\n"
    "  movq %rdx, %r9\n  movq %rsi, %r8\n  movq %rdi, %rdx\n  movq %rax, %rcx\n"
    "  movq %rsp, %rbp\n andq $-16, %rsp\n subq $32, %rsp\n"
    "  call sasy_syscall_handler\n"
    "  movq %rbp, %rsp\n"
    "  cmpq $-9999, %rax\n"
    "  je r3_return_kernel\n"
    "  popq %r10\n popq %r9\n popq %r8\n popq %rdx\n popq %rsi\n popq %rdi\n popq %rbp\n"
    "  popq %r11\n popq %rcx\n"
    "  movq r3_user_rsp(%rip), %rsp\n"
    "  sysretq\n"

    ".globl r3_enter_user\n"
    "r3_enter_user:\n" /* RCX=entry, RDX=user_rsp (MS x64 ABI) */
    "  pushq %rbx\n pushq %rbp\n pushq %rdi\n pushq %rsi\n"
    "  pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n"
    "  movq %rsp, r3_saved_krsp(%rip)\n"
    "  pushq $0x1B\n"     /* User SS (0x18 | 3) */
    "  pushq %rdx\n"      /* User RSP */
    "  pushq $0x202\n"    /* RFLAGS (IF=1) */
    "  pushq $0x23\n"     /* User CS (0x20 | 3) */
    "  pushq %rcx\n"      /* User RIP */
    "  iretq\n"

    "r3_return_kernel:\n"
    "  movq r3_saved_krsp(%rip), %rsp\n"
    "  popq %r15\n popq %r14\n popq %r13\n popq %r12\n"
    "  popq %rsi\n popq %rdi\n popq %rbp\n popq %rbx\n"
    "  movl r3_exit_code(%rip), %eax\n"
    "  ret\n"

    /* Genuine position-independent Ring 3 user program */
    ".globl r3_demo_start\n.globl r3_demo_end\n"
    "r3_demo_start:\n"
    "  movq $1, %rax\n"
    "  movq $1, %rdi\n"
    "  leaq 1f(%rip), %rsi\n"
    "  movq $(2f - 1f), %rdx\n"
    "  syscall\n"
    "  movw %cs, %ax\n"
    "  andq $3, %rax\n"
    "  movq %rax, %rdi\n"
    "  movq $60, %rax\n"
    "  syscall\n"
    "1: .ascii \" [Ring 3] Executing in user space (SYSCALL OK)!\\n\"\n"
    "2:\n"
    "r3_demo_end:\n"

    /* Privileged instruction test: must trigger real hardware #GP (vec 13) */
    ".globl r3_fault_start\n.globl r3_fault_end\n"
    "r3_fault_start:\n"
    "  cli\n"
    "  hlt\n"
    "r3_fault_end:\n"
);

static inline int r3_map_user_page(uint64_t addr) {
    uint64_t *pml4 = (uint64_t *)(uintptr_t)(read_cr3() & 0x000FFFFFFFFFF000ULL);
    uint64_t i4 = (addr >> 39) & 0x1FF, i3 = (addr >> 30) & 0x1FF;
    uint64_t i2 = (addr >> 21) & 0x1FF, i1 = (addr >> 12) & 0x1FF;
    if (!(pml4[i4] & 1)) return 0;
    pml4[i4] |= 0x07ULL;
    uint64_t *pdpt = (uint64_t *)(uintptr_t)(pml4[i4] & 0x000FFFFFFFFFF000ULL);
    if (!(pdpt[i3] & 1) || (pdpt[i3] & (1ULL << 7))) return 0; /* 1GB page unsupported */
    pdpt[i3] |= 0x07ULL;
    uint64_t *pd = (uint64_t *)(uintptr_t)(pdpt[i3] & 0x000FFFFFFFFFF000ULL);
    if (!(pd[i2] & 1)) return 0;
    uint64_t *pt;
    if (pd[i2] & (1ULL << 7)) { /* Split 2MB huge page into 512 x 4KB pages */
        if (r3_pt_used >= 4) return 0;
        pt = r3_pt_pool[r3_pt_used++];
        uint64_t base = pd[i2] & 0x000FFFFFFFE00000ULL;
        uint64_t fl = (pd[i2] & 0x8000000000000FFFULL) & ~(1ULL << 7) & ~(1ULL << 2);
        for (uint64_t k = 0; k < 512; k++) pt[k] = (base + k * 4096ULL) | fl;
        pd[i2] = ((uint64_t)(uintptr_t)pt) | 0x07ULL;
    } else {
        pd[i2] |= 0x07ULL;
        pt = (uint64_t *)(uintptr_t)(pd[i2] & 0x000FFFFFFFFFF000ULL);
    }
    pt[i1] = (pt[i1] | 0x07ULL) & ~(1ULL << 63); /* Present | RW | User, NX=0 */
    flush_tlb();
    return 1;
}

static void r3_init(void) {
    memset(&sasy_tss, 0, sizeof(sasy_tss));
    sasy_tss.rsp0 = (uint64_t)(uintptr_t)(r3_irq_stack + sizeof(r3_irq_stack));
    sasy_tss.iomap_base = sizeof(sasy_tss);
    r3_kern_rsp = sasy_tss.rsp0;

    /* GDT ordered strictly for x86_64 SYSRET (User Data=0x18, User Code=0x20) */
    r3_gdt[0] = 0ULL;
    r3_gdt[1] = 0x00AF9A000000FFFFULL; /* 0x08 Kernel Code (DPL=0) */
    r3_gdt[2] = 0x00CF92000000FFFFULL; /* 0x10 Kernel Data (DPL=0) */
    r3_gdt[3] = 0x00CFF2000000FFFFULL; /* 0x18 User Data   (DPL=3 -> 0x1B) */
    r3_gdt[4] = 0x00AFFA000000FFFFULL; /* 0x20 User Code   (DPL=3 -> 0x23) */
    uint64_t base = (uint64_t)(uintptr_t)&sasy_tss, lim = sizeof(sasy_tss) - 1;
    r3_gdt[5] = (lim & 0xFFFFULL) | ((base & 0xFFFFFFULL) << 16) | (0x89ULL << 40) |
                (((lim >> 16) & 0xFULL) << 48) | (((base >> 24) & 0xFFULL) << 56);
    r3_gdt[6] = (base >> 32) & 0xFFFFFFFFULL;

    dt_ptr_t gdtr = { (uint16_t)(sizeof(r3_gdt) - 1), (uint64_t)(uintptr_t)r3_gdt };
    __asm__ volatile(
        "lgdt %0\n pushq $0x08\n leaq 1f(%%rip), %%rax\n pushq %%rax\n lretq\n"
        "1:\n movw $0x10, %%ax\n movw %%ax, %%ds\n movw %%ax, %%es\n"
        "movw %%ax, %%fs\n movw %%ax, %%gs\n movw %%ax, %%ss\n"
        "movw $0x28, %%ax\n ltr %%ax\n"
        : : "m"(gdtr) : "rax", "memory");

    /* Enable SYSCALL / SYSRET MSRs */
    wrmsr(0xC0000080U, rdmsr(0xC0000080U) | 1ULL); /* IA32_EFER.SCE */
    wrmsr(0xC0000081U, ((uint64_t)0x10 << 48) | ((uint64_t)0x08 << 32)); /* IA32_STAR */
    wrmsr(0xC0000082U, (uint64_t)(uintptr_t)syscall_entry_stub); /* IA32_LSTAR */
    wrmsr(0xC0000084U, 0x200ULL); /* IA32_FMASK: clear IF on syscall */

    r3_ready = 1;
    r3_ready = 1;
}

static inline void cmd_ring3(const char *args) {
    if (!r3_ready) { t_ln("Ring 3 paging setup unavailable on this firmware.", C_ERR); return; }
    int do_fault = s_eq(args, "fault");
    size_t sz = do_fault ? (size_t)(r3_fault_end - r3_fault_start) : (size_t)(r3_demo_end - r3_demo_start);
    memcpy(r3_user_code, do_fault ? r3_fault_start : r3_demo_start, sz);
    uint64_t usp = (uint64_t)(uintptr_t)(r3_user_stack + sizeof(r3_user_stack));
    t_ln(do_fault ? "Entering Ring 3 and running 'cli' (expect real #GP)..." : "Entering Ring 3 (CPL 0 -> CPL 3)...", C_ACCENT2);
    r3_active = 1;
    int cpl = r3_enter_user((uint64_t)(uintptr_t)r3_user_code, usp);
    r3_active = 0;
    char b[8]; u64_str((uint64_t)cpl, b);
    t_puts(" Returned to Ring 0! Hardware user CPL was: ", C_DIM);
    t_ln(b, C_OK);
}

static void cmd_usb_scan(void) {
    int found = 0; char b[16], hb[4];
    for (uint16_t bus = 0; bus < 256; bus++) {
        for (uint8_t dev = 0; dev < 32; dev++) {
            uint32_t id = pci_r32((uint8_t)bus, dev, 0, 0);
            if (id == 0xFFFFFFFFU) continue;
            uint8_t nfn = ((pci_r32((uint8_t)bus, dev, 0, 0x0C) >> 16) & 0x80) ? 8 : 1;
            for (uint8_t fn = 0; fn < nfn; fn++) {
                uint32_t fid = pci_r32((uint8_t)bus, dev, fn, 0);
                if (fid == 0xFFFFFFFFU) continue;
                uint32_t cls = pci_r32((uint8_t)bus, dev, fn, 0x08);
                if (((cls >> 24) & 0xFF) == 0x0C && ((cls >> 16) & 0xFF) == 0x03) {
                    uint8_t pi = (uint8_t)((cls >> 8) & 0xFF);
                    const char *t = pi == 0x30 ? "xHCI (USB 3.x)" : pi == 0x20 ? "EHCI (USB 2.0)" :
                                    pi == 0x10 ? "OHCI (USB 1.1)" : pi == 0x00 ? "UHCI (USB 1.1)" : "USB";
                    t_puts(" ", C_TEXT); u64_str(bus, b); t_puts(b, C_DIM); t_puts(":", C_DIM);
                    u64_str(dev, b); t_puts(b, C_DIM); t_puts(".", C_DIM); u64_str(fn, b); t_puts(b, C_DIM);
                    t_puts("  ", C_TEXT); t_puts(t, C_ACCENT); t_puts("  id=", C_DIM);
                    hex2((uint8_t)(fid >> 8), hb); t_puts(hb, C_TEXT); hex2((uint8_t)fid, hb); t_puts(hb, C_TEXT); t_puts(":", C_DIM);
                    hex2((uint8_t)(fid >> 24), hb); t_puts(hb, C_TEXT); hex2((uint8_t)(fid >> 16), hb); t_ln(hb, C_TEXT);
                    found++;
                }
            }
        }
    }
    if (xhci_hid_cnt > 0) {
        for (int i = 0; i < xhci_hid_cnt; i++) {
            xhci_hid_t *h = &xhci_hids[i];
            t_puts("   -> ", C_OK);
            t_puts(h->proto == 1 ? "USB HID Boot Keyboard" : "USB HID Boot Mouse", C_OK);
            t_puts(" (port ", C_DIM); u64_str(h->port, b); t_puts(b, C_TEXT);
            t_puts(", slot ", C_DIM); u64_str(h->slot, b); t_puts(b, C_TEXT); t_ln(")", C_DIM);
        }
    }
    if (!found) t_ln("No PCI USB controllers found (add -device qemu-xhci in run.sh).", C_WARN);
}

#endif
