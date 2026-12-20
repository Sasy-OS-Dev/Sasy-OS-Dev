#ifndef SASY_FASM_H
#define SASY_FASM_H

#include <stdint.h>
#include <stddef.h>
#include "mem.h"
#include "fat32.h"

#define FASM_MAX_LABELS 128
#define FASM_MAX_OUT    65536

typedef struct {
    char name[32];
    uint64_t addr;
} fasm_lbl_t;

static fasm_lbl_t fasm_labels[FASM_MAX_LABELS];
static int fasm_nlbl = 0;
static uint64_t fasm_org = 0;

static const char *fasm_regs64[] = { "rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi","r8","r9","r10","r11","r12","r13","r14","r15" };
static const char *fasm_regs32[] = { "eax","ecx","edx","ebx","esp","ebp","esi","edi","r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d" };

static int fasm_get_reg(const char *s, int *is_64) {
    char r[8]; int i = 0;
    while (s[i] && s[i] != ',' && s[i] != ' ' && s[i] != ']' && s[i] != '+' && s[i] != '-' && i < 7) {
        char c = s[i]; if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        r[i++] = c;
    }
    r[i] = 0;
    for (int k = 0; k < 16; k++) {
        if (s_eq(r, fasm_regs64[k])) { *is_64 = 1; return k; }
        if (s_eq(r, fasm_regs32[k])) { *is_64 = 0; return k; }
    }
    return -1;
}

static uint64_t fasm_find_label(const char *name) {
    char clean[32]; int i = 0;
    while (name[i] && name[i] != ' ' && name[i] != '+' && name[i] != '-' && name[i] != ']' && i < 31) { clean[i] = name[i]; i++; }
    clean[i] = 0;
    for (int k = 0; k < fasm_nlbl; k++) if (s_eq(fasm_labels[k].name, clean)) return fasm_labels[k].addr;
    return 0xFFFFFFFFFFFFFFFFULL;
}

static void fasm_add_label(const char *name, uint64_t addr) {
    if (fasm_nlbl >= FASM_MAX_LABELS) return;
    char clean[32]; int i = 0;
    while (name[i] && name[i] != ':' && name[i] != ' ' && i < 31) { clean[i] = name[i]; i++; }
    clean[i] = 0;
    for (int k = 0; k < fasm_nlbl; k++) {
        if (s_eq(fasm_labels[k].name, clean)) { fasm_labels[k].addr = addr; return; }
    }
    s_copy(fasm_labels[fasm_nlbl].name, clean, 32);
    fasm_labels[fasm_nlbl++].addr = addr;
}

static uint64_t fasm_parse_val(const char *s) {
    while (*s == ' ' || *s == '[' || *s == '+') s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2; uint64_t v = 0;
        while (*s) {
            char c = *s++; uint64_t d;
            if (c >= '0' && c <= '9') d = (uint64_t)(c - '0');
            else if (c >= 'a' && c <= 'f') d = (uint64_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = (uint64_t)(c - 'A' + 10);
            else break;
            v = (v << 4) | d;
        }
        return v;
    }
    if (*s >= '0' && *s <= '9') {
        uint64_t v = 0; while (*s >= '0' && *s <= '9') v = v * 10ULL + (uint64_t)(*s++ - '0'); return v;
    }
    uint64_t laddr = fasm_find_label(s);
    if (laddr != 0xFFFFFFFFFFFFFFFFULL) return laddr;
    return 0;
}

static int fasm_assemble_str(const char *src, uint8_t *out, uint32_t *out_len, char *err, int emax) {
    fasm_nlbl = 0; fasm_org = 0;
    const char *p; uint32_t pc = 0;

    for (int pass = 0; pass < 2; pass++) {
        p = src; pc = 0; int line = 1;
        while (*p) {
            while (*p == ' ' || *p == '\t' || *p == '\r') p++;
            if (*p == '\n') { p++; line++; continue; }
            if (*p == ';') { while (*p && *p != '\n') p++; continue; }

            const char *tok = p;
            while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != ':') p++;
            if (*p == ':') {
                if (pass == 0) fasm_add_label(tok, fasm_org + pc);
                p++; continue;
            }
            int tlen = (int)(p - tok);
            char op[32]; if (tlen > 31) tlen = 31;
            for (int i = 0; i < tlen; i++) { char c = tok[i]; if (c >= 'A' && c <= 'Z') c = (char)(c + 32); op[i] = c; }
            op[tlen] = 0;
            while (*p == ' ' || *p == '\t') p++;

            const char *arg_str = p;
            while (*p && *p != '\n' && *p != ';') p++;

            if (s_eq(op, "format")) { continue; }
            if (s_eq(op, "org")) { fasm_org = fasm_parse_val(arg_str); continue; }

            if (s_eq(op, "db")) {
                const char *dp = arg_str;
                while (*dp && *dp != '\n' && *dp != ';') {
                    while (*dp == ' ' || *dp == '\t' || *dp == ',') dp++;
                    if (*dp == '"' || *dp == '\'') {
                        char q = *dp++;
                        while (*dp && *dp != q) { if (pass == 1 && pc < FASM_MAX_OUT) out[pc] = (uint8_t)*dp; pc++; dp++; }
                        if (*dp == q) dp++;
                    } else if ((*dp >= '0' && *dp <= '9') || *dp == '\'') {
                        uint8_t b = (uint8_t)fasm_parse_val(dp);
                        if (pass == 1 && pc < FASM_MAX_OUT) out[pc] = b;
                        pc++; while (*dp && *dp != ',' && *dp != '\n' && *dp != ';') dp++;
                    } else dp++;
                }
                continue;
            }
            if (s_eq(op, "dw")) {
                uint16_t v = (uint16_t)fasm_parse_val(arg_str);
                if (pass == 1 && pc + 1 < FASM_MAX_OUT) { out[pc] = (uint8_t)v; out[pc+1] = (uint8_t)(v>>8); }
                pc += 2; continue;
            }
            if (s_eq(op, "dd")) {
                uint32_t v = (uint32_t)fasm_parse_val(arg_str);
                if (pass == 1 && pc + 3 < FASM_MAX_OUT) {
                    out[pc] = (uint8_t)v; out[pc+1] = (uint8_t)(v>>8);
                    out[pc+2] = (uint8_t)(v>>16); out[pc+3] = (uint8_t)(v>>24);
                }
                pc += 4; continue;
            }
            if (s_eq(op, "dq")) {
                uint64_t v = fasm_parse_val(arg_str);
                if (pass == 1 && pc + 7 < FASM_MAX_OUT) {
                    for (int k = 0; k < 8; k++) out[pc + k] = (uint8_t)(v >> (k * 8));
                }
                pc += 8; continue;
            }

            if (s_eq(op, "nop"))     { if (pass == 1) out[pc] = 0x90; pc++; continue; }
            if (s_eq(op, "ret"))     { if (pass == 1) out[pc] = 0xC3; pc++; continue; }
            if (s_eq(op, "hlt"))     { if (pass == 1) out[pc] = 0xF4; pc++; continue; }
            if (s_eq(op, "cli"))     { if (pass == 1) out[pc] = 0xFA; pc++; continue; }
            if (s_eq(op, "sti"))     { if (pass == 1) out[pc] = 0xFB; pc++; continue; }
            if (s_eq(op, "syscall")) { if (pass == 1) { out[pc] = 0x0F; out[pc+1] = 0x05; } pc += 2; continue; }
            if (s_eq(op, "int3"))    { if (pass == 1) out[pc] = 0xCC; pc++; continue; }

            if (s_eq(op, "jmp") || s_eq(op, "call") || op[0] == 'j') {
                uint64_t tgt = fasm_parse_val(arg_str);
                uint64_t cur = fasm_org + pc;
                if (s_eq(op, "call")) {
                    int is_64 = 0, reg = fasm_get_reg(arg_str, &is_64);
                    if (reg >= 0) {
                        if (pass == 1) {
                            if (reg >= 8) out[pc++] = 0x41;
                            out[pc++] = 0xFF; out[pc++] = (uint8_t)(0xD0 | (reg & 7));
                        } else pc += (reg >= 8 ? 3 : 2);
                        continue;
                    }
                    int64_t disp = (int64_t)tgt - (int64_t)(cur + 5);
                    if (pass == 1) {
                        out[pc] = 0xE8;
                        out[pc+1] = (uint8_t)disp; out[pc+2] = (uint8_t)(disp>>8);
                        out[pc+3] = (uint8_t)(disp>>16); out[pc+4] = (uint8_t)(disp>>24);
                    }
                    pc += 5; continue;
                }
                if (s_eq(op, "jmp")) {
                    int64_t disp = (int64_t)tgt - (int64_t)(cur + 2);
                    if (disp >= -128 && disp <= 127 && pass == 1) {
                        out[pc] = 0xEB; out[pc+1] = (uint8_t)disp; pc += 2;
                    } else {
                        disp = (int64_t)tgt - (int64_t)(cur + 5);
                        if (pass == 1) {
                            out[pc] = 0xE9;
                            out[pc+1] = (uint8_t)disp; out[pc+2] = (uint8_t)(disp>>8);
                            out[pc+3] = (uint8_t)(disp>>16); out[pc+4] = (uint8_t)(disp>>24);
                        }
                        pc += 5;
                    }
                    continue;
                }

                uint8_t cc = 0x84;
                if (s_eq(op, "je") || s_eq(op, "jz")) cc = 0x84;
                else if (s_eq(op, "jne") || s_eq(op, "jnz")) cc = 0x85;
                else if (s_eq(op, "jl")  || s_eq(op, "jnge")) cc = 0x8C;
                else if (s_eq(op, "jle") || s_eq(op, "jng"))  cc = 0x8E;
                else if (s_eq(op, "jg")  || s_eq(op, "jnle")) cc = 0x8F;
                else if (s_eq(op, "jge") || s_eq(op, "jnl"))  cc = 0x8D;
                else if (s_eq(op, "jb")  || s_eq(op, "jc"))   cc = 0x82;
                else if (s_eq(op, "ja")) cc = 0x87;

                int64_t disp = (int64_t)tgt - (int64_t)(cur + 2);
                if (disp >= -128 && disp <= 127 && pass == 1) {
                    out[pc] = (uint8_t)(0x70 | (cc & 0x0F));
                    out[pc+1] = (uint8_t)disp; pc += 2;
                } else {
                    disp = (int64_t)tgt - (int64_t)(cur + 6);
                    if (pass == 1) {
                        out[pc] = 0x0F; out[pc+1] = cc;
                        out[pc+2] = (uint8_t)disp; out[pc+3] = (uint8_t)(disp>>8);
                        out[pc+4] = (uint8_t)(disp>>16); out[pc+5] = (uint8_t)(disp>>24);
                    }
                    pc += 6;
                }
                continue;
            }

            if (s_eq(op, "push") || s_eq(op, "pop")) {
                int is_64 = 0, reg = fasm_get_reg(arg_str, &is_64);
                if (reg >= 0) {
                    if (pass == 1) {
                        if (reg >= 8) out[pc++] = 0x41;
                        out[pc++] = (uint8_t)((s_eq(op, "push") ? 0x50 : 0x58) | (reg & 7));
                    } else pc += (reg >= 8 ? 2 : 1);
                    continue;
                }
            }

            if (s_eq(op, "lea")) {
                int is_64 = 1, reg = fasm_get_reg(arg_str, &is_64);
                const char *comma = arg_str; while (*comma && *comma != ',') comma++;
                if (reg >= 0 && *comma == ',') {
                    uint64_t tgt = fasm_parse_val(comma + 1);
                    int64_t disp = (int64_t)tgt - (int64_t)(fasm_org + pc + 7);
                    if (pass == 1) {
                        out[pc++] = (uint8_t)(0x48 | (reg >= 8 ? 4 : 0));
                        out[pc++] = 0x8D;
                        out[pc++] = (uint8_t)(0x05 | ((reg & 7) << 3));
                        out[pc++] = (uint8_t)disp; out[pc++] = (uint8_t)(disp>>8);
                        out[pc++] = (uint8_t)(disp>>16); out[pc++] = (uint8_t)(disp>>24);
                    } else pc += 7;
                    continue;
                }
            }

            const char *comma = arg_str; while (*comma && *comma != ',') comma++;
            if (*comma == ',') {
                int is_64_1 = 1, is_64_2 = 1;
                int r1 = fasm_get_reg(arg_str, &is_64_1);
                int r2 = fasm_get_reg(comma + 1, &is_64_2);

                if (r1 >= 0 && r2 >= 0) {
                    uint8_t base_op = 0x89;
                    if (s_eq(op, "add")) base_op = 0x01;
                    else if (s_eq(op, "sub")) base_op = 0x29;
                    else if (s_eq(op, "xor")) base_op = 0x31;
                    else if (s_eq(op, "and")) base_op = 0x21;
                    else if (s_eq(op, "or"))  base_op = 0x09;
                    else if (s_eq(op, "cmp")) base_op = 0x39;

                    if (pass == 1) {
                        uint8_t rex = (is_64_1 ? 0x48 : 0x40) | (r2 >= 8 ? 4 : 0) | (r1 >= 8 ? 1 : 0);
                        if (is_64_1 || (rex & 5)) out[pc++] = rex;
                        out[pc++] = base_op;
                        out[pc++] = (uint8_t)(0xC0 | ((r2 & 7) << 3) | (r1 & 7));
                    } else pc += (is_64_1 || (r1 >= 8 || r2 >= 8)) ? 3 : 2;
                    continue;
                }

                if (r1 >= 0 && r2 < 0) {
                    uint64_t imm = fasm_parse_val(comma + 1);
                    if (s_eq(op, "mov")) {
                        if (is_64_1) {
                            if (pass == 1) {
                                out[pc++] = (uint8_t)(0x48 | (r1 >= 8 ? 1 : 0));
                                out[pc++] = (uint8_t)(0xB8 | (r1 & 7));
                                for (int k = 0; k < 8; k++) out[pc++] = (uint8_t)(imm >> (k * 8));
                            } else pc += 10;
                        } else {
                            if (pass == 1) {
                                if (r1 >= 8) out[pc++] = 0x41;
                                out[pc++] = (uint8_t)(0xB8 | (r1 & 7));
                                out[pc++] = (uint8_t)imm; out[pc++] = (uint8_t)(imm>>8);
                                out[pc++] = (uint8_t)(imm>>16); out[pc++] = (uint8_t)(imm>>24);
                            } else pc += (r1 >= 8 ? 6 : 5);
                        }
                        continue;
                    }
                    uint8_t sub_op = 0;
                    if (s_eq(op, "add")) sub_op = 0;
                    else if (s_eq(op, "or"))  sub_op = 1;
                    else if (s_eq(op, "and")) sub_op = 4;
                    else if (s_eq(op, "sub")) sub_op = 5;
                    else if (s_eq(op, "xor")) sub_op = 6;
                    else if (s_eq(op, "cmp")) sub_op = 7;

                    if (pass == 1) {
                        uint8_t rex = (is_64_1 ? 0x48 : 0x40) | (r1 >= 8 ? 1 : 0);
                        if (is_64_1 || (r1 >= 8)) out[pc++] = rex;
                        out[pc++] = 0x81;
                        out[pc++] = (uint8_t)(0xC0 | (sub_op << 3) | (r1 & 7));
                        out[pc++] = (uint8_t)imm; out[pc++] = (uint8_t)(imm>>8);
                        out[pc++] = (uint8_t)(imm>>16); out[pc++] = (uint8_t)(imm>>24);
                    } else pc += (is_64_1 || r1 >= 8) ? 7 : 6;
                    continue;
                }
            }

            if (s_eq(op, "inc") || s_eq(op, "dec") || s_eq(op, "not") || s_eq(op, "neg")) {
                int is_64 = 1, reg = fasm_get_reg(arg_str, &is_64);
                if (reg >= 0) {
                    uint8_t sub_op = s_eq(op, "inc") ? 0 : s_eq(op, "dec") ? 1 : s_eq(op, "not") ? 2 : 3;
                    if (pass == 1) {
                        uint8_t rex = (is_64 ? 0x48 : 0x40) | (reg >= 8 ? 1 : 0);
                        if (is_64 || (reg >= 8)) out[pc++] = rex;
                        out[pc++] = 0xF7;
                        if (s_eq(op, "inc") || s_eq(op, "dec")) out[pc-1] = 0xFF;
                        out[pc++] = (uint8_t)(0xC0 | (sub_op << 3) | (reg & 7));
                    } else pc += (is_64 || reg >= 8) ? 3 : 2;
                    continue;
                }
            }

            char lbuf[12]; u64_str((uint64_t)line, lbuf);
            s_copy(err, "Line ", emax); s_cat(err, lbuf, emax);
            s_cat(err, ": unrecognized opcode '", emax); s_cat(err, op, emax); s_cat(err, "'", emax);
            return 0;
        }
    }
    *out_len = pc;
    return 1;
}

static void cmd_fasm(const char *args) {
    char srcf[64], outf[64];
    const char *r = next_w(args, srcf, 64); next_w(r, outf, 64);
    if (!*srcf) { t_ln("Usage: fasm <source.asm> [output.bin]", C_ERR); return; }
    if (!*outf) {
        s_copy(outf, srcf, 60);
        char *dot = NULL; for (char *c = outf; *c; c++) if (*c == '.') dot = c;
        if (dot) s_copy(dot, ".bin", 5); else s_cat(outf, ".bin", 64);
    }
    if (!f32_mounted) { t_ln("No FAT32 disk.", C_ERR); return; }
    f32_meta_t m;
    if (!f32_find(f32_cwd, srcf, &m)) { t_ln("Source file not found.", C_ERR); return; }
    uint32_t got = 0;
    uint8_t *src_buf = f32_read_alloc(f32_entry_clus(m.raw), rd32(m.raw + 28), &got);
    if (!src_buf) { t_ln("Out of memory.", C_ERR); return; }

    uint8_t *bin_buf = (uint8_t *)kmalloc(FASM_MAX_OUT);
    if (!bin_buf) { kfree(src_buf); t_ln("Out of memory.", C_ERR); return; }

    uint32_t out_sz = 0; char err[96] = "";
    int ok = fasm_assemble_str((char *)src_buf, bin_buf, &out_sz, err, sizeof(err));
    kfree(src_buf);

    if (!ok) {
        t_puts("fasm error: ", C_ERR); t_ln(err, C_TEXT);
        kfree(bin_buf); return;
    }

    int saved = f32_write_stream(outf, bin_buf, out_sz, 0);
    kfree(bin_buf);
    if (saved) {
        ahci_flush(); smk_scan_apps(); draw_footer(1);
        char nb[16]; u64_str((uint64_t)out_sz, nb);
        t_puts("flat assembler 1.1: assembled ", C_OK); t_puts(outf, C_TEXT);
        t_puts(" (", C_DIM); t_puts(nb, C_ACCENT); t_ln(" bytes pure x86_64 machine code)", C_DIM);
    } else t_ln("Failed to write output binary.", C_ERR);
}

#endif
