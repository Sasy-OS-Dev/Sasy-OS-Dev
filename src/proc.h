#ifndef SASY_PROC_H
#define SASY_PROC_H

#include <stdint.h>
#include <stddef.h>
#include "hw.h"
#include "ring3.h"

#define PROC_MAX 4
enum { P_FREE = 0, P_READY, P_BLOCKED, P_ZOMBIE };

typedef struct __attribute__((packed)) {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t rip, rflags, rsp;
} proc_ctx_t;

typedef struct {
    int used, pid, state, exit_code;
    char name[20];
    uint64_t cr3, *pml4, *pdpt, *pd, *pt;
    uint8_t *code_pg, *stack_pg, *data_pg;
    uint64_t syscalls, sleep_until;
    proc_ctx_t ctx;
} proc_t;

static uint8_t proc_pool[PROC_MAX * 7][4096] __attribute__((aligned(4096)));
static uint8_t proc_kstack[PROC_MAX][4096] __attribute__((aligned(16)));
static proc_t procs[PROC_MAX];

uint64_t kern_cr3 = 0; static uint64_t proc_user_base = 0x4000000000ULL;
static int proc_next_pid = 1, proc_cur_idx = -1, proc_rr = 0;
static int proc_fault_flag = 0;
static uint64_t proc_fault_vec = 0, proc_fault_cr2 = 0, proc_fault_rip = 0;
static int proc_fault_pid = 0;
uint64_t proc_saved_krsp = 0;
proc_ctx_t *proc_cur_ctx = NULL;
static int proc_ret_reason = 0; /* 0=yield 1=sleep 2=exit 3=fault */

extern void proc_enter_ctx(proc_ctx_t *ctx, uint64_t cr3);
extern void proc_syscall_stub(void);
extern void proc_abort_from_exc(void);
extern uint8_t proc_worker_start[], proc_worker_end[];
extern uint8_t proc_iso_start[], proc_iso_end[];
extern uint8_t proc_bad_start[], proc_bad_end[];

int64_t proc_sc_handler(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3) {
    if (proc_cur_idx < 0) return -1;
    proc_t *p = &procs[proc_cur_idx];
    p->syscalls++;
    if (num == 1) { /* SYS_WRITE with strict user-space pointer check */
        uint64_t len = a3 > 160 ? 160 : a3;
        if (a2 >= proc_user_base && a2 + len <= proc_user_base + 0x3000ULL) {
            char nb[12]; u64_str((uint64_t)p->pid, nb);
            t_puts("[PID ", C_ACCENT2); t_puts(nb, C_ACCENT); t_puts("] ", C_ACCENT2);
            const char *s = (const char *)(uintptr_t)a2;
            for (uint64_t i = 0; i < len; i++) t_putc(s[i], C_OK);
            return (int64_t)len;
        }
        return -1;
    }
    if (num == 39) return (int64_t)p->pid; /* SYS_GETPID */
    if (num == 24) { proc_ret_reason = 0; return -7777; } /* SYS_YIELD */
    if (num == 35) { p->sleep_until = timer_ms() + a1; proc_ret_reason = 1; return -7777; } /* SYS_SLEEP */
    if (num == 60) { p->exit_code = (int)a1; proc_ret_reason = 2; return -7777; } /* SYS_EXIT */
    return -1;
}

__asm__(
    ".text\n"
    ".globl proc_enter_ctx\n"
    "proc_enter_ctx:\n" /* RCX = ctx*, RDX = cr3 */
    "  pushq %rbx\n pushq %rbp\n pushq %rdi\n pushq %rsi\n"
    "  pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n"
    "  movq %rsp, proc_saved_krsp(%rip)\n"
    "  movq %rcx, proc_cur_ctx(%rip)\n"
    "  movq %rdx, %cr3\n"
    "  movq %rcx, %rax\n"
    "  pushq $0x1B\n"
    "  pushq 136(%rax)\n"  /* rsp */
    "  pushq 128(%rax)\n"  /* rflags */
    "  pushq $0x23\n"
    "  pushq 120(%rax)\n"  /* rip */
    "  movq 0(%rax),   %r15\n movq 8(%rax),   %r14\n movq 16(%rax),  %r13\n movq 24(%rax),  %r12\n"
    "  movq 32(%rax),  %r11\n movq 40(%rax),  %r10\n movq 48(%rax),  %r9\n  movq 56(%rax),  %r8\n"
    "  movq 64(%rax),  %rbp\n movq 72(%rax),  %rdi\n movq 80(%rax),  %rsi\n movq 88(%rax),  %rdx\n"
    "  movq 96(%rax),  %rcx\n movq 104(%rax), %rbx\n movq 112(%rax), %rax\n"
    "  iretq\n"

    ".globl proc_syscall_stub\n"
    "proc_syscall_stub:\n"
    "  cmpq $0, proc_cur_ctx(%rip)\n"
    "  je syscall_entry_stub\n" /* legacy ring3 command fallback */
    "  movq %rsp, r3_user_rsp(%rip)\n"
    "  movq r3_kern_rsp(%rip), %rsp\n"
    "  pushq %r15\n pushq %r14\n pushq %r13\n pushq %r12\n"
    "  pushq %r11\n pushq %r10\n pushq %r9\n  pushq %r8\n"
    "  pushq %rbp\n pushq %rdi\n pushq %rsi\n pushq %rdx\n"
    "  pushq %rcx\n pushq %rbx\n pushq %rax\n"
    "  movq %rdx, %r9\n  movq %rsi, %r8\n  movq %rdi, %rdx\n  movq %rax, %rcx\n"
    "  movq %rsp, %rbx\n andq $-16, %rsp\n subq $32, %rsp\n"
    "  call proc_sc_handler\n"
    "  movq %rbx, %rsp\n"
    "  cmpq $-7777, %rax\n"
    "  je 1f\n"
    "  movq %rax, 0(%rsp)\n" /* return value into saved rax */
    "  popq %rax\n popq %rbx\n popq %rcx\n popq %rdx\n popq %rsi\n popq %rdi\n popq %rbp\n"
    "  popq %r8\n  popq %r9\n  popq %r10\n popq %r11\n popq %r12\n popq %r13\n popq %r14\n popq %r15\n"
    "  movq r3_user_rsp(%rip), %rsp\n"
    "  sysretq\n"
    "1:\n" /* Save full user context into proc_cur_ctx and return to kernel scheduler */
    "  movq proc_cur_ctx(%rip), %rax\n"
    "  popq 112(%rax)\n popq 104(%rax)\n popq %rcx\n movq %rcx, 96(%rax)\n movq %rcx, 120(%rax)\n"
    "  popq 88(%rax)\n  popq 80(%rax)\n  popq 72(%rax)\n  popq 64(%rax)\n"
    "  popq 56(%rax)\n  popq 48(%rax)\n  popq 40(%rax)\n  popq %r11\n movq %r11, 32(%rax)\n movq %r11, 128(%rax)\n"
    "  popq 24(%rax)\n  popq 16(%rax)\n  popq 8(%rax)\n   popq 0(%rax)\n"
    "  movq r3_user_rsp(%rip), %rcx\n movq %rcx, 136(%rax)\n"
    "  movq kern_cr3(%rip), %rcx\n movq %rcx, %cr3\n"
    "  movq proc_saved_krsp(%rip), %rsp\n"
    "  popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rsi\n popq %rdi\n popq %rbp\n popq %rbx\n"
    "  ret\n"

    ".globl proc_abort_from_exc\n"
    "proc_abort_from_exc:\n"
    "  movq kern_cr3(%rip), %rax\n movq %rax, %cr3\n"
    "  movq proc_saved_krsp(%rip), %rsp\n"
    "  popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rsi\n popq %rdi\n popq %rbp\n popq %rbx\n"
    "  ret\n"

    /* Isolated Ring 3 Worker Process (runs 5 heartbeats with sleep) */
    ".globl proc_worker_start\n.globl proc_worker_end\n"
    "proc_worker_start:\n"
    "  movq $39, %rax\n syscall\n movq %rax, %r13\n movq $5, %r12\n"
    "1:\n"
    "  movq $1, %rax\n movq $1, %rdi\n leaq 2f(%rip), %rsi\n movq $(3f - 2f), %rdx\n syscall\n"
    "  movq $35, %rax\n movq $1000, %rdi\n syscall\n"
    "  decq %r12\n jnz 1b\n"
    "  movq $0, %rdi\n movq $60, %rax\n syscall\n"
    "2: .ascii \"isolated Ring 3 heartbeat\\n\"\n3:\n"
    "proc_worker_end:\n"

    /* Memory Isolation Proof Process: writes PID to private page + yields + verifies */
    ".globl proc_iso_start\n.globl proc_iso_end\n"
    "proc_iso_start:\n"
    "  movq $39, %rax\n syscall\n movq %rax, %r13\n"
    "  leaq proc_iso_start(%rip), %r14\n andq $-4096, %r14\n addq $0x2000, %r14\n"
    "  movq %r13, (%r14)\n"
    "  movq $24, %rax\n syscall\n" /* yield to other processes */
    "  cmpq %r13, (%r14)\n jne 5f\n"
    "  movq $1, %rax\n movq $1, %rdi\n leaq 6f(%rip), %rsi\n movq $(7f - 6f), %rdx\n syscall\n"
    "  movq $0, %rdi\n movq $60, %rax\n syscall\n"
    "5:\n movq $1, %rdi\n movq $60, %rax\n syscall\n"
    "6: .ascii \"private CR3 memory intact!\\n\"\n7:\n"
    "proc_iso_end:\n"

    /* Rogue process: tries to read supervisor kernel memory -> caught by real #PF! */
    ".globl proc_bad_start\n.globl proc_bad_end\n"
    "proc_bad_start:\n"
    "  movq $0x100000, %rax\n"
    "  movq (%rax), %rax\n"
    "  movq $60, %rax\n syscall\n"
    "proc_bad_end:\n"
);

static void proc_exc_hook(const regs_frame_t *f, uint64_t cr2) {
    if (proc_cur_idx >= 0) {
        proc_fault_flag = 1;
        proc_fault_vec = f->vec;
        proc_fault_cr2 = cr2;
        proc_fault_rip = f->rip;
        proc_fault_pid = procs[proc_cur_idx].pid;
        proc_ret_reason = 3;
        proc_abort_from_exc();
    }
    sasy_panic_screen(f, cr2);
}

static void proc_init(void) {
    memset(procs, 0, sizeof(procs));
    kern_cr3 = read_cr3();
    uint64_t *kpml4 = (uint64_t *)(uintptr_t)(kern_cr3 & 0x000FFFFFFFFFF000ULL);
    for (uint64_t s = 1; s < 256; s++) {
        if (!(kpml4[s] & 1ULL)) { proc_user_base = s << 39; break; }
    }
    wrmsr(0xC0000082U, (uint64_t)(uintptr_t)proc_syscall_stub);
    hw_panic_cb = proc_exc_hook;
}

static int proc_spawn(const char *kind) {
    int slot = -1;
    for (int i = 0; i < PROC_MAX; i++) if (!procs[i].used) { slot = i; break; }
    if (slot < 0) { t_ln("Process table full (max 4).", C_WARN); return -1; }

    uint8_t *src = proc_worker_start, *end = proc_worker_end;
    const char *nm = "worker";
    if (s_eq(kind, "iso")) { src = proc_iso_start; end = proc_iso_end; nm = "iso_test"; }
    else if (s_eq(kind, "bad")) { src = proc_bad_start; end = proc_bad_end; nm = "rogue"; }
    else if (s_eq(kind, "r3demo")) { src = r3_demo_start; end = r3_demo_end; nm = "ring3"; }
    else if (s_eq(kind, "r3fault")) { src = r3_fault_start; end = r3_fault_end; nm = "r3fault"; }
    else if (!s_eq(kind, "worker") && *kind) { t_ln("Usage: spawn <worker|iso|bad>", C_ERR); return -1; }

    proc_t *p = &procs[slot];
    memset(p, 0, sizeof(*p));
    p->used = 1; p->pid = proc_next_pid++; p->state = P_READY;
    s_copy(p->name, nm, 20);

    int base = slot * 7;
    p->pml4     = (uint64_t *)proc_pool[base + 0];
    p->pdpt     = (uint64_t *)proc_pool[base + 1];
    p->pd       = (uint64_t *)proc_pool[base + 2];
    p->pt       = (uint64_t *)proc_pool[base + 3];
    p->code_pg  = proc_pool[base + 4];
    p->stack_pg = proc_pool[base + 5];
    p->data_pg  = proc_pool[base + 6];
    for (int k = 0; k < 7; k++) memset(proc_pool[base + k], 0, 4096);

    uint64_t *kpml4 = (uint64_t *)(uintptr_t)(kern_cr3 & 0x000FFFFFFFFFF000ULL);
    memcpy(p->pml4, kpml4, 4096);
    uint64_t pml4_i = (proc_user_base >> 39) & 0x1FF;
    p->pml4[pml4_i] = ((uint64_t)(uintptr_t)p->pdpt) | 0x07ULL;
    p->pdpt[0]      = ((uint64_t)(uintptr_t)p->pd)   | 0x07ULL;
    p->pd[0]        = ((uint64_t)(uintptr_t)p->pt)   | 0x07ULL;
    p->pt[0]        = (((uint64_t)(uintptr_t)p->code_pg)  | 0x07ULL) & ~(1ULL << 63);
    p->pt[1]        = ((uint64_t)(uintptr_t)p->stack_pg)  | 0x07ULL;
    p->pt[2]        = ((uint64_t)(uintptr_t)p->data_pg)   | 0x07ULL;
    p->cr3          = (uint64_t)(uintptr_t)p->pml4;

    memcpy(p->code_pg, src, (size_t)(end - src));
    p->ctx.rip    = proc_user_base;
    p->ctx.rsp    = proc_user_base + 0x2000ULL; /* top of stack page */
    p->ctx.rflags = 0x202ULL;

    char b[16]; u64_str((uint64_t)p->pid, b);
    t_puts("Spawned PID ", C_OK); t_puts(b, C_TEXT); t_puts(" (", C_DIM); t_puts(nm, C_ACCENT);
    t_puts(") isolated CR3=", C_DIM); hex64(p->cr3, b); t_ln(b, C_ACCENT2);
    return p->pid;
}

static void proc_tick(void) {
    uint64_t now = timer_ms();
    for (int i = 0; i < PROC_MAX; i++) {
        if (procs[i].used && procs[i].state == P_BLOCKED && now >= procs[i].sleep_until)
            procs[i].state = P_READY;
    }
    for (int n = 0; n < PROC_MAX; n++) {
        int id = (proc_rr + n) % PROC_MAX;
        proc_t *p = &procs[id];
        if (!p->used || p->state != P_READY) continue;
        proc_rr = (id + 1) % PROC_MAX;
        proc_cur_idx = id; proc_fault_flag = 0; proc_ret_reason = 0;
        sasy_tss.rsp0 = (uint64_t)(uintptr_t)(proc_kstack[id] + 4096);
        r3_kern_rsp = sasy_tss.rsp0;
        proc_enter_ctx(&p->ctx, p->cr3);
        proc_cur_ctx = NULL; proc_cur_idx = -1;

        if (proc_ret_reason == 3 || proc_fault_flag) {
            char b[24];
            t_puts("[ISOLATION] Killed PID ", C_ERR); u64_str((uint64_t)proc_fault_pid, b); t_puts(b, C_TEXT);
            t_puts(" vec=", C_DIM); u64_str(proc_fault_vec, b); t_puts(b, C_WARN);
            t_puts(" CR2=", C_DIM); hex64(proc_fault_cr2, b); t_puts(b, C_TEXT);
            t_ln(" (OS survived!)", C_OK);
            p->used = 0;
        } else if (proc_ret_reason == 1) {
            p->state = P_BLOCKED;
        } else if (proc_ret_reason == 2) {
            char b[16]; t_puts("[PID ", C_DIM); u64_str((uint64_t)p->pid, b); t_puts(b, C_ACCENT);
            t_puts("] exited code ", C_DIM); u64_str((uint64_t)p->exit_code, b); t_ln(b, C_OK);
            p->state = P_ZOMBIE; p->used = 0;
        }
        return; /* run 1 quantum per loop tick to keep GUI/shell ultra-responsive */
    }
}

static void cmd_ps(void) {
    int any = 0; char b[24];
    for (int i = 0; i < PROC_MAX; i++) {
        if (!procs[i].used) continue; any = 1;
        const char *st = procs[i].state == P_READY ? "READY" : procs[i].state == P_BLOCKED ? "SLEEP" : "ZOMBIE";
        t_puts(" PID ", C_DIM); u64_str((uint64_t)procs[i].pid, b); t_puts(b, C_ACCENT);
        t_puts("  ", C_DIM); t_puts(st, procs[i].state == P_READY ? C_OK : C_WARN);
        t_puts("  ", C_DIM); t_puts(procs[i].name, C_TEXT);
        t_puts("  sc=", C_DIM); u64_str(procs[i].syscalls, b); t_puts(b, C_TEXT);
        t_puts("  CR3=", C_DIM); hex64(procs[i].cr3, b); t_ln(b, C_ACCENT2);
    }
    if (!any) t_ln("No active Ring 3 processes. Try: spawn worker | spawn iso | spawn bad", C_DIM);
}

static void cmd_kill(const char *arg) {
    if (!*arg) { t_ln("Usage: kill <pid>", C_ERR); return; }
    int pid = 0; while (*arg >= '0' && *arg <= '9') pid = pid * 10 + (*arg++ - '0');
    for (int i = 0; i < PROC_MAX; i++) {
        if (procs[i].used && procs[i].pid == pid) { procs[i].used = 0; t_ln("Killed.", C_OK); return; }
    }
    t_ln("PID not found.", C_ERR);
}

#endif
