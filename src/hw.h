#ifndef SASY_HW_H
#define SASY_HW_H

#include <stdint.h>

static inline void outb(uint16_t p, uint8_t v)  { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p)); }
static inline uint8_t inb(uint16_t p)           { uint8_t r; __asm__ volatile("inb %1, %0" : "=a"(r) : "Nd"(p)); return r; }
static inline void outw(uint16_t p, uint16_t v) { __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(p)); }
static inline void outl(uint16_t p, uint32_t v) { __asm__ volatile("outl %0, %1" : : "a"(v), "Nd"(p)); }
static inline uint32_t inl(uint16_t p)          { uint32_t r; __asm__ volatile("inl %1, %0" : "=a"(r) : "Nd"(p)); return r; }
static inline void io_wait(void)                { outb(0x80, 0); }
static inline void cpu_cli(void)                { __asm__ volatile("cli" : : : "memory"); }
static inline void cpu_sti(void)                { __asm__ volatile("sti" : : : "memory"); }
static inline void cpu_hlt(void)                { __asm__ volatile("hlt"); }

static inline uint64_t rdtsc(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}
static inline uint64_t read_cr2(void) { uint64_t v; __asm__ volatile("movq %%cr2, %0" : "=r"(v)); return v; }
static inline void cpuid(uint32_t leaf, uint32_t sub, uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(sub));
}

/* ---- GDT ---- */
typedef struct __attribute__((packed)) { uint16_t limit; uint64_t base; } dt_ptr_t;
static uint64_t gdt_entries[3] = { 0ULL, 0x00AF9A000000FFFFULL, 0x00CF92000000FFFFULL };

static void gdt_init(void) {
    dt_ptr_t g = { (uint16_t)(sizeof(gdt_entries) - 1), (uint64_t)(uintptr_t)&gdt_entries[0] };
    __asm__ volatile(
        "lgdt %0\n pushq $0x08\n leaq 1f(%%rip), %%rax\n pushq %%rax\n lretq\n"
        "1:\n movw $0x10, %%ax\n movw %%ax, %%ds\n movw %%ax, %%es\n"
        "movw %%ax, %%fs\n movw %%ax, %%gs\n movw %%ax, %%ss\n"
        : : "m"(g) : "rax", "memory");
}

/* ---- IDT & CPU Exception Frame ---- */
typedef struct __attribute__((packed)) {
    uint16_t off_lo, sel; uint8_t ist, attr; uint16_t off_mid; uint32_t off_hi, zero;
} idt_entry_t;
static idt_entry_t idt_entries[256];

static void idt_set_gate(int vec, void (*h)(void)) {
    uint64_t a = (uint64_t)(uintptr_t)h;
    idt_entries[vec].off_lo = (uint16_t)a;
    idt_entries[vec].sel = 0x08; idt_entries[vec].ist = 0; idt_entries[vec].attr = 0x8E;
    idt_entries[vec].off_mid = (uint16_t)(a >> 16);
    idt_entries[vec].off_hi = (uint32_t)(a >> 32);
    idt_entries[vec].zero = 0;
}

typedef struct __attribute__((packed)) {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8, rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vec, err, rip, cs, rflags, rsp, ss;
} regs_frame_t;
typedef void (*panic_cb_t)(const regs_frame_t *f, uint64_t cr2);
static panic_cb_t hw_panic_cb = 0;

void sasy_exc_dispatch(const regs_frame_t *f) {
    cpu_cli();
    if (hw_panic_cb) hw_panic_cb(f, read_cr2());
    for (;;) cpu_hlt();
}

/* ---- PIT & TSC ---- */
#define PIT_BASE_HZ 1193182U
static uint32_t pit_divisor = 23864U;
volatile uint64_t sasy_ticks = 0;
static uint64_t tsc_per_ms = 0, tsc_boot = 0;

static void pit_init(uint32_t hz) {
    pit_divisor = PIT_BASE_HZ / hz; if (!pit_divisor) pit_divisor = 1;
    outb(0x43, 0x36); outb(0x40, (uint8_t)pit_divisor); outb(0x40, (uint8_t)(pit_divisor >> 8));
}
static uint64_t pit_uptime_seconds(void) { return (sasy_ticks * (uint64_t)pit_divisor) / PIT_BASE_HZ; }
static void timer_calibrate_tsc(void) {
    uint64_t s = sasy_ticks; while (sasy_ticks == s) cpu_hlt();
    uint64_t t0 = rdtsc(); tsc_boot = t0;
    uint64_t target = sasy_ticks + 5; while (sasy_ticks < target) cpu_hlt();
    uint64_t ms = (5ULL * pit_divisor * 1000ULL) / PIT_BASE_HZ;
    tsc_per_ms = (ms > 0) ? ((rdtsc() - t0) / ms) : 0;
}
static uint64_t timer_ms(void) {
    if (tsc_per_ms > 0) return (rdtsc() - tsc_boot) / tsc_per_ms;
    return (sasy_ticks * (uint64_t)pit_divisor * 1000ULL) / PIT_BASE_HZ;
}

/* ---- Keyboard & Mouse ---- */
#define KEY_UP 0x101
#define KEY_DOWN 0x102
#define KEY_LEFT 0x103
#define KEY_RIGHT 0x104
#define KEY_HOME 0x105
#define KEY_END 0x106
#define KEY_DEL 0x107
#define KEY_CTRL_L 0x108
#define KEY_CTRL_C 0x109
#define KEY_CTRL_V 0x10A
#define KEY_PGUP 0x10B
#define KEY_PGDN 0x10C
#define KEY_ALT_TAB 0x10D

#define KBD_QSIZE 128
static volatile uint16_t kbd_q[KBD_QSIZE];
static volatile uint32_t kbd_head = 0, kbd_tail = 0;
static uint8_t kbd_lshift = 0, kbd_rshift = 0, kbd_lctrl = 0, kbd_rctrl = 0, kbd_alt = 0, kbd_caps = 0, kbd_e0 = 0;
static volatile uint8_t kbd_last_sc = 0, kbd_last_mod = 0;
static int ps2_ctrl_present = 0, ps2_kbd_present = 0;

static const char sc_n[128] = {
    0,27,'1','2','3','4','5','6','7','8','9','0','-','=','\b','\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',0,
    'a','s','d','f','g','h','j','k','l',';','\'','`',0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' ',0
};
static const char sc_s[128] = {
    0,27,'!','@','#','$','%','^','&','*','(',')','_','+','\b','\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',0,
    'A','S','D','F','G','H','J','K','L',':','"','~',0,'|','Z','X','C','V','B','N','M','<','>','?',0,'*',0,' ',0
};

static void kbd_push(uint16_t c) { uint32_t nx = (kbd_head + 1) % KBD_QSIZE; if (nx != kbd_tail) { kbd_q[kbd_head] = c; kbd_head = nx; } }
static int kbd_pop(uint16_t *o) { if (kbd_head == kbd_tail) return 0; *o = kbd_q[kbd_tail]; kbd_tail = (kbd_tail + 1) % KBD_QSIZE; return 1; }

static volatile int mouse_present = 0, mouse_x = 640, mouse_y = 360, mouse_max_x = 1279, mouse_max_y = 719, mouse_wheel = 0;
static volatile uint8_t mouse_id = 0, mouse_btns = 0, mouse_dirty = 0;
static uint8_t mouse_cyc = 0, mouse_pkt[4];

void sasy_timer_handler(void) { sasy_ticks++; outb(0x20, 0x20); }

void sasy_kbd_handler(void) {
    for (int lim = 0; lim < 16; lim++) {
        uint8_t st = inb(0x64);
        if (!(st & 1) || (st & 0x20)) break;
        uint8_t sc = inb(0x60);
        if (sc == 0xE0) { kbd_e0 = 1; continue; }
        if (kbd_e0) {
            kbd_e0 = 0;
            if (!(sc & 0x80)) {
                if (sc == 0x48) kbd_push(KEY_UP); else if (sc == 0x50) kbd_push(KEY_DOWN);
                else if (sc == 0x4B) kbd_push(KEY_LEFT); else if (sc == 0x4D) kbd_push(KEY_RIGHT);
                else if (sc == 0x47) kbd_push(KEY_HOME); else if (sc == 0x4F) kbd_push(KEY_END);
                else if (sc == 0x53) kbd_push(KEY_DEL);
                else if (sc == 0x49) kbd_push(KEY_PGUP); else if (sc == 0x51) kbd_push(KEY_PGDN);
                else if (sc == 0x1D) kbd_rctrl = 1;
            } else if ((sc & 0x7F) == 0x1D) kbd_rctrl = 0;
            continue;
        }
        if (sc & 0x80) {
            uint8_t r = sc & 0x7F;
            if (r == 0x2A) kbd_lshift = 0;
            else if (r == 0x36) kbd_rshift = 0;
            else if (r == 0x1D) kbd_lctrl = 0;
            else if (r == 0x38) kbd_alt = 0;
            continue;
        }
        if (sc == 0x2A) { kbd_lshift = 1; continue; }
        if (sc == 0x36) { kbd_rshift = 1; continue; }
        if (sc == 0x1D) { kbd_lctrl = 1; continue; }
        if (sc == 0x38) { kbd_alt = 1; continue; }
        if (kbd_alt && sc == 0x0F) { kbd_push(KEY_ALT_TAB); continue; }
        if (sc == 0x3A) { kbd_caps ^= 1; continue; }

        int shift = (kbd_lshift || kbd_rshift);
        int ctrl  = (kbd_lctrl  || kbd_rctrl);
        if (sc != 0x1C) {
            kbd_last_sc = sc;
            kbd_last_mod = (uint8_t)((shift ? 1 : 0) | (ctrl ? 2 : 0) | (kbd_caps ? 4 : 0));
        }

        if (ctrl) {
            if (sc == 0x26) { kbd_push(KEY_CTRL_L); continue; }
            if (sc == 0x2E) { kbd_push(KEY_CTRL_C); continue; }
            if (sc == 0x2F) { kbd_push(KEY_CTRL_V); continue; }
            if (sc == 0x1F) { kbd_push(19); continue; }
            if (sc == 0x10) { kbd_push(17); continue; }
        }
        if (sc < 128) {
            char c = shift ? sc_s[sc] : sc_n[sc];
            if (kbd_caps) {
                if (c >= 'a' && c <= 'z') c = (char)(c - 32);
                else if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
            }
            if (c) kbd_push((uint16_t)(uint8_t)c);
        }
    }
    outb(0x20, 0x20);
}

void sasy_mouse_handler(void) {
    uint8_t st = inb(0x64);
    if ((st & 1) && (st & 0x20)) {
        uint8_t b = inb(0x60); int pl = (mouse_id == 3 || mouse_id == 4) ? 4 : 3;
        if (mouse_cyc == 0 && !(b & 0x08)) { outb(0xA0, 0x20); outb(0x20, 0x20); return; }
        mouse_pkt[mouse_cyc++] = b;
        if (mouse_cyc >= pl) {
            mouse_cyc = 0; uint8_t fl = mouse_pkt[0];
            if (!(fl & 0xC0)) {
                int dx = (int)mouse_pkt[1] - ((fl & 0x10) ? 256 : 0);
                int dy = (int)mouse_pkt[2] - ((fl & 0x20) ? 256 : 0);
                int nx = mouse_x + dx, ny = mouse_y - dy;
                if (nx < 0) nx = 0; if (ny < 0) ny = 0;
                if (nx > mouse_max_x) nx = mouse_max_x; if (ny > mouse_max_y) ny = mouse_max_y;
                mouse_x = nx; mouse_y = ny; mouse_btns = fl & 7;
                if (pl == 4) mouse_wheel += (mouse_id == 4) ? ((int)((int8_t)(mouse_pkt[3] << 4)) >> 4) : (int)(int8_t)mouse_pkt[3];
                mouse_dirty = 1;
            }
        }
    }
    outb(0xA0, 0x20); outb(0x20, 0x20);
}

void sasy_pic1(void) { outb(0x20, 0x20); }
void sasy_pic2(void) { outb(0xA0, 0x20); outb(0x20, 0x20); }

extern void isr_timer_stub(void), isr_kbd_stub(void), isr_mouse_stub(void);
extern void isr_pic1_stub(void), isr_pic2_stub(void), isr_ignore_stub(void);
extern void (*isr_exc_table[32])(void);

__asm__(
    ".text\n"
    ".macro IRQ_STUB name, fn\n"
    ".globl \\name\n\\name:\n"
    " pushq %rax\n pushq %rcx\n pushq %rdx\n pushq %r8\n pushq %r9\n pushq %r10\n pushq %r11\n pushq %rbp\n"
    " movq %rsp, %rbp\n andq $-16, %rsp\n subq $32, %rsp\n call \\fn\n movq %rbp, %rsp\n"
    " popq %rbp\n popq %r11\n popq %r10\n popq %r9\n popq %r8\n popq %rdx\n popq %rcx\n popq %rax\n iretq\n"
    ".endm\n"
    "IRQ_STUB isr_timer_stub, sasy_timer_handler\n"
    "IRQ_STUB isr_kbd_stub,   sasy_kbd_handler\n"
    "IRQ_STUB isr_mouse_stub, sasy_mouse_handler\n"
    "IRQ_STUB isr_pic1_stub,  sasy_pic1\n"
    "IRQ_STUB isr_pic2_stub,  sasy_pic2\n"
    ".globl isr_ignore_stub\nisr_ignore_stub:\n iretq\n"
    ".macro EXC_NOERR n\n isr_exc_\\n:\n pushq $0\n pushq $\\n\n jmp isr_exc_common\n .endm\n"
    ".macro EXC_ERR n\n   isr_exc_\\n:\n pushq $\\n\n jmp isr_exc_common\n .endm\n"
    "isr_exc_common:\n"
    " pushq %rax\n pushq %rbx\n pushq %rcx\n pushq %rdx\n pushq %rsi\n pushq %rdi\n pushq %rbp\n"
    " pushq %r8\n  pushq %r9\n  pushq %r10\n pushq %r11\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n"
    " movq %rsp, %rcx\n andq $-16, %rsp\n subq $32, %rsp\n call sasy_exc_dispatch\n"
    "1:\n cli\n hlt\n jmp 1b\n"
    "EXC_NOERR 0\n EXC_NOERR 1\n EXC_NOERR 2\n EXC_NOERR 3\n EXC_NOERR 4\n EXC_NOERR 5\n EXC_NOERR 6\n EXC_NOERR 7\n"
    "EXC_ERR 8\n   EXC_NOERR 9\n EXC_ERR 10\n  EXC_ERR 11\n  EXC_ERR 12\n  EXC_ERR 13\n  EXC_ERR 14\n  EXC_NOERR 15\n"
    "EXC_NOERR 16\n EXC_ERR 17\n EXC_NOERR 18\n EXC_NOERR 19\n EXC_NOERR 20\n EXC_ERR 21\n EXC_NOERR 22\n EXC_NOERR 23\n"
    "EXC_NOERR 24\n EXC_NOERR 25\n EXC_NOERR 26\n EXC_NOERR 27\n EXC_NOERR 28\n EXC_ERR 29\n EXC_ERR 30\n EXC_NOERR 31\n"
    ".data\n.globl isr_exc_table\nisr_exc_table:\n"
    ".quad isr_exc_0,isr_exc_1,isr_exc_2,isr_exc_3,isr_exc_4,isr_exc_5,isr_exc_6,isr_exc_7\n"
    ".quad isr_exc_8,isr_exc_9,isr_exc_10,isr_exc_11,isr_exc_12,isr_exc_13,isr_exc_14,isr_exc_15\n"
    ".quad isr_exc_16,isr_exc_17,isr_exc_18,isr_exc_19,isr_exc_20,isr_exc_21,isr_exc_22,isr_exc_23\n"
    ".quad isr_exc_24,isr_exc_25,isr_exc_26,isr_exc_27,isr_exc_28,isr_exc_29,isr_exc_30,isr_exc_31\n"
    ".text\n"
);

static void pic_remap(void) {
    outb(0x20, 0x11); io_wait(); outb(0xA0, 0x11); io_wait();
    outb(0x21, 0x20); io_wait(); outb(0xA1, 0x28); io_wait();
    outb(0x21, 0x04); io_wait(); outb(0xA1, 0x02); io_wait();
    outb(0x21, 0x01); io_wait(); outb(0xA1, 0x01); io_wait();
    outb(0x21, 0xF8); outb(0xA1, 0xEF);
}
static void idt_init(void) {
    for (int i = 0; i < 32; i++) idt_set_gate(i, isr_exc_table[i]);
    for (int i = 32; i < 40; i++) idt_set_gate(i, isr_pic1_stub);
    for (int i = 40; i < 48; i++) idt_set_gate(i, isr_pic2_stub);
    for (int i = 48; i < 256; i++) idt_set_gate(i, isr_ignore_stub);
    idt_set_gate(32, isr_timer_stub); idt_set_gate(33, isr_kbd_stub); idt_set_gate(44, isr_mouse_stub);
    dt_ptr_t idtr = { (uint16_t)(sizeof(idt_entries) - 1), (uint64_t)(uintptr_t)&idt_entries[0] };
    __asm__ volatile("lidt %0" : : "m"(idtr));
}

static int ps2_ww(void) { for (int i = 0; i < 50000; i++) if (!(inb(0x64) & 2)) return 1; return 0; }
static int ps2_wr(void) { for (int i = 0; i < 50000; i++) if (inb(0x64) & 1) return 1; return 0; }
static void ps2_flush(void) { for (int i = 0; i < 64 && (inb(0x64) & 1); i++) (void)inb(0x60); }
static int ps2_mw(uint8_t c) { if (!ps2_ww()) return 0; outb(0x64, 0xD4); if (!ps2_ww()) return 0; outb(0x60, c); return 1; }
static int ps2_mack(void) { uint8_t b = 0; for (int i = 0; i < 8; i++) { if (!ps2_wr()) return 0; b = inb(0x60); if (b == 0xFA) return 1; } return 0; }

static void ps2_init(int sw, int sh) {
    mouse_max_x = sw > 1 ? sw - 1 : 0; mouse_max_y = sh > 1 ? sh - 1 : 0;
    mouse_x = sw / 2; mouse_y = sh / 2; mouse_present = 0; ps2_ctrl_present = 0; ps2_kbd_present = 0;
    if (inb(0x64) == 0xFF) return;
    ps2_ctrl_present = 1; ps2_kbd_present = 1;
    ps2_flush();
    ps2_ww(); outb(0x64, 0xAD); ps2_ww(); outb(0x64, 0xA7); ps2_flush();
    ps2_ww(); outb(0x64, 0x20); uint8_t cfg = ps2_wr() ? inb(0x60) : 0x43;
    cfg |= 0x43; cfg &= (uint8_t)(~0x30);
    ps2_ww(); outb(0x64, 0x60); ps2_ww(); outb(0x60, cfg);
    ps2_ww(); outb(0x64, 0xAE); ps2_ww(); outb(0x64, 0xA8); ps2_flush();
    if (ps2_mw(0xF6) && ps2_mack()) {
        if (ps2_mw(0xF3) && ps2_mack() && ps2_mw(200) && ps2_mack() &&
            ps2_mw(0xF3) && ps2_mack() && ps2_mw(100) && ps2_mack() &&
            ps2_mw(0xF3) && ps2_mack() && ps2_mw(80)  && ps2_mack() &&
            ps2_mw(0xF2) && ps2_mack() && ps2_wr()) mouse_id = inb(0x60);
        ps2_mw(0xF3); ps2_mack(); ps2_mw(100); ps2_mack();
        if (ps2_mw(0xF4) && ps2_mack()) mouse_present = 1;
    }
    ps2_flush();
}

/* ---- CMOS RTC + UTC Offset ---- */
typedef struct { uint8_t sec, min, hour, day, month; uint16_t year; } rtc_time_t;
static uint8_t cmos_r(uint8_t r) { outb(0x70, r); return inb(0x71); }
static uint8_t bcd(uint8_t v) { return (uint8_t)((v & 15) + (v >> 4) * 10); }
static int mdays(int y, int m) {
    static const uint8_t d[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return (m >= 1 && m <= 12) ? d[m - 1] : 30;
}
static void rtc_raw(rtc_time_t *t) {
    for (int i = 0; i < 10000 && (cmos_r(0x0A) & 0x80); i++) {}
    uint8_t s = cmos_r(0), m = cmos_r(2), h = cmos_r(4), d = cmos_r(7), mo = cmos_r(8), y = cmos_r(9), rb = cmos_r(0x0B);
    if (!(rb & 4)) { s = bcd(s); m = bcd(m); h = (uint8_t)(bcd(h & 0x7F) | (h & 0x80)); d = bcd(d); mo = bcd(mo); y = bcd(y); }
    if (!(rb & 2) && (h & 0x80)) h = (uint8_t)(((h & 0x7F) + 12) % 24);
    t->sec = s; t->min = m; t->hour = (uint8_t)(h & 0x7F); t->day = d; t->month = mo; t->year = (uint16_t)(2000 + y);
}
static void rtc_read_offset(rtc_time_t *out, int off_min) {
    rtc_time_t a, b;
    for (int i = 0; i < 5; i++) { rtc_raw(&a); rtc_raw(&b); if (a.sec == b.sec && a.min == b.min && a.hour == b.hour && a.day == b.day) break; }
    int y = a.year, mo = a.month, d = a.day, tm = a.hour * 60 + a.min + off_min;
    while (tm >= 1440) { tm -= 1440; if (++d > mdays(y, mo)) { d = 1; if (++mo > 12) { mo = 1; y++; } } }
    while (tm < 0)     { tm += 1440; if (--d < 1) { if (--mo < 1) { mo = 12; y--; } d = mdays(y, mo); } }
    out->year = (uint16_t)y; out->month = (uint8_t)mo; out->day = (uint8_t)d;
    out->hour = (uint8_t)(tm / 60); out->min = (uint8_t)(tm % 60); out->sec = a.sec;
}

#endif
