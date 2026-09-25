#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>

#include "disasm.h"

static const char *cond_s[16] = {
    "eq", "ne", "cs", "cc", "mi", "pl", "vs", "vc",
    "hi", "ls", "ge", "lt", "gt", "le", "",   "nv"
};

static const char *reg_s[16] = {
    "r0", "r1", "r2",  "r3",  "r4",  "r5", "r6", "r7",
    "r8", "r9", "r10", "r11", "r12", "sp", "lr", "pc"
};

static const char *shift_s[4] = { "lsl", "lsr", "asr", "ror" };

static const char *dp_s[16] = {
    "and", "eor", "sub", "rsb", "add", "adc", "sbc", "rsc",
    "tst", "teq", "cmp", "cmn", "orr", "mov", "bic", "mvn"
};

static const char *t16_alu_s[16] = {
    "and", "eor", "lsl", "lsr", "asr", "adc", "sbc", "ror",
    "tst", "neg", "cmp", "cmn", "orr", "mul", "bic", "mvn"
};

static int emit(char *buf, size_t len, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, len, fmt, ap);
    va_end(ap);
    return 0;
}

static uint32_t ror32(uint32_t v, uint32_t s) {
    s &= 31;
    return s ? (v >> s) | (v << (32 - s)) : v;
}

static void fmt_imm(char *o, size_t n, uint32_t v) {
    if (v < 10)
        snprintf(o, n, "#%u", v);
    else
        snprintf(o, n, "#0x%x", v);
}

static void fmt_reglist(char *o, size_t n, uint16_t list) {
    size_t pos = 0;
    bool first = true;
    int i = 0;

    pos += snprintf(o + pos, n - pos, "{");

    while (i < 16 && pos < n) {
        if (!(list & (1 << i))) {
            i++;
            continue;
        }

        int j = i;
        while (j + 1 < 16 && (list & (1 << (j + 1)))) j++;

        const char *sep = first ? "" : ", ";

        if (j == i)
            pos += snprintf(o + pos, n - pos, "%s%s", sep, reg_s[i]);
        else if (j == i + 1)
            pos += snprintf(o + pos, n - pos, "%s%s, %s", sep, reg_s[i], reg_s[j]);
        else
            pos += snprintf(o + pos, n - pos, "%s%s-%s", sep, reg_s[i], reg_s[j]);

        first = false;
        i = j + 1;
    }

    if (pos < n) snprintf(o + pos, n - pos, "}");
}

// Register operand with an immediate or register-specified shift (bits 0-11).
static void fmt_shifted_reg(char *o, size_t n, uint32_t op) {
    uint8_t rm   = op & 0xf;
    uint8_t type = (op >> 5) & 3;

    if (op & 0x10) {
        snprintf(o, n, "%s, %s %s", reg_s[rm], shift_s[type], reg_s[(op >> 8) & 0xf]);
        return;
    }

    uint8_t amt = (op >> 7) & 0x1f;

    if (amt == 0) {
        switch (type) {
            case 0: snprintf(o, n, "%s", reg_s[rm]);                       return;
            case 3: snprintf(o, n, "%s, rrx", reg_s[rm]);                  return;
            default: snprintf(o, n, "%s, %s #32", reg_s[rm], shift_s[type]); return;
        }
    }

    snprintf(o, n, "%s, %s #%u", reg_s[rm], shift_s[type], amt);
}

//================ARM================

static int arm_data_proc(uint32_t addr, uint32_t op, const char *c, char *buf, size_t len) {
    uint8_t opc = (op >> 21) & 0xf;
    bool    s   = (op >> 20) & 1;
    uint8_t rn  = (op >> 16) & 0xf;
    uint8_t rd  = (op >> 12) & 0xf;

    if (opc >= 8 && opc <= 11 && !s)
        return emit(buf, len, "undef");

    char op2[40];
    uint32_t imm = 0;
    bool is_imm = (op >> 25) & 1;

    if (is_imm) {
        imm = ror32(op & 0xff, ((op >> 8) & 0xf) * 2);
        fmt_imm(op2, sizeof(op2), imm);
    } else {
        fmt_shifted_reg(op2, sizeof(op2), op);
    }

    if (opc >= 8 && opc <= 11)
        return emit(buf, len, "%s%s %s, %s", dp_s[opc], c, reg_s[rn], op2);

    if (opc == 13 || opc == 15)
        return emit(buf, len, "%s%s%s %s, %s", dp_s[opc], s ? "s" : "", c, reg_s[rd], op2);

    // PC-relative address computation (add/sub rd, pc, #imm): show the result.
    if (is_imm && rn == 15 && (opc == 4 || opc == 2)) {
        uint32_t target = opc == 4 ? addr + 8 + imm : addr + 8 - imm;
        return emit(buf, len, "%s%s%s %s, %s, %s ; =0x%08x",
            dp_s[opc], s ? "s" : "", c, reg_s[rd], reg_s[rn], op2, target);
    }

    return emit(buf, len, "%s%s%s %s, %s, %s", dp_s[opc], s ? "s" : "", c, reg_s[rd], reg_s[rn], op2);
}

static int arm_halfword_xfer(uint32_t addr, uint32_t op, const char *c, char *buf, size_t len) {
    bool p = (op >> 24) & 1;
    bool u = (op >> 23) & 1;
    bool i = (op >> 22) & 1;
    bool w = (op >> 21) & 1;
    bool l = (op >> 20) & 1;
    uint8_t rn = (op >> 16) & 0xf;
    uint8_t rd = (op >> 12) & 0xf;
    uint8_t sh = (op >> 5) & 3;

    static const char *ld_s[4] = { "", "ldrh", "ldrsb", "ldrsh" };
    static const char *st_s[4] = { "", "strh", "ldrd",  "strd"  };
    const char *name = l ? ld_s[sh] : st_s[sh];

    if (sh == 0) return emit(buf, len, "undef");

    char off[24];
    uint32_t imm = ((op >> 4) & 0xf0) | (op & 0xf);

    if (i) {
        if (imm < 10)
            snprintf(off, sizeof(off), "#%s%u", u ? "" : "-", imm);
        else
            snprintf(off, sizeof(off), "#%s0x%x", u ? "" : "-", imm);
    } else {
        snprintf(off, sizeof(off), "%s%s", u ? "" : "-", reg_s[op & 0xf]);
    }

    if (!p)
        return emit(buf, len, "%s%s %s, [%s], %s", name, c, reg_s[rd], reg_s[rn], off);

    if (i && rn == 15) {
        uint32_t target = u ? addr + 8 + imm : addr + 8 - imm;
        return emit(buf, len, "%s%s %s, [pc, %s] ; =0x%08x", name, c, reg_s[rd], off, target);
    }

    if (i && imm == 0)
        return emit(buf, len, "%s%s %s, [%s]%s", name, c, reg_s[rd], reg_s[rn], w ? "!" : "");

    return emit(buf, len, "%s%s %s, [%s, %s]%s", name, c, reg_s[rd], reg_s[rn], off, w ? "!" : "");
}

static int arm_single_xfer(uint32_t addr, uint32_t op, const char *c, char *buf, size_t len) {
    bool reg = (op >> 25) & 1;
    bool p   = (op >> 24) & 1;
    bool u   = (op >> 23) & 1;
    bool b   = (op >> 22) & 1;
    bool w   = (op >> 21) & 1;
    bool l   = (op >> 20) & 1;
    uint8_t rn = (op >> 16) & 0xf;
    uint8_t rd = (op >> 12) & 0xf;

    if (reg && (op & 0x10))
        return emit(buf, len, "undef");

    char name[8];
    snprintf(name, sizeof(name), "%s%s%s", l ? "ldr" : "str", b ? "b" : "", (!p && w) ? "t" : "");

    char off[40];
    uint32_t imm = op & 0xfff;

    if (reg) {
        char sr[32];
        fmt_shifted_reg(sr, sizeof(sr), op);
        snprintf(off, sizeof(off), "%s%s", u ? "" : "-", sr);
    } else if (imm < 10) {
        snprintf(off, sizeof(off), "#%s%u", u ? "" : "-", imm);
    } else {
        snprintf(off, sizeof(off), "#%s0x%x", u ? "" : "-", imm);
    }

    if (!p)
        return emit(buf, len, "%s%s %s, [%s], %s", name, c, reg_s[rd], reg_s[rn], off);

    if (!reg && rn == 15) {
        uint32_t target = u ? addr + 8 + imm : addr + 8 - imm;
        return emit(buf, len, "%s%s %s, [pc, %s] ; =0x%08x", name, c, reg_s[rd], off, target);
    }

    if (!reg && imm == 0)
        return emit(buf, len, "%s%s %s, [%s]%s", name, c, reg_s[rd], reg_s[rn], w ? "!" : "");

    return emit(buf, len, "%s%s %s, [%s, %s]%s", name, c, reg_s[rd], reg_s[rn], off, w ? "!" : "");
}

static int arm_block_xfer(uint32_t op, const char *c, char *buf, size_t len) {
    bool p = (op >> 24) & 1;
    bool u = (op >> 23) & 1;
    bool s = (op >> 22) & 1;
    bool w = (op >> 21) & 1;
    bool l = (op >> 20) & 1;
    uint8_t rn = (op >> 16) & 0xf;

    char list[80];
    fmt_reglist(list, sizeof(list), op & 0xffff);

    if (rn == 13 && w && !s) {
        if (!l && p && !u) return emit(buf, len, "push%s %s", c, list);
        if (l && !p && u)  return emit(buf, len, "pop%s %s", c, list);
    }

    const char *mode = p ? (u ? "ib" : "db") : (u ? "ia" : "da");

    return emit(buf, len, "%s%s%s %s%s, %s%s",
        l ? "ldm" : "stm", mode, c, reg_s[rn], w ? "!" : "", list, s ? "^" : "");
}

static void fmt_psr_fields(char *o, size_t n, uint32_t op) {
    uint8_t mask = (op >> 16) & 0xf;
    size_t pos = snprintf(o, n, "%s_", (op & (1 << 22)) ? "spsr" : "cpsr");

    if (mask & 8) pos += snprintf(o + pos, n - pos, "f");
    if (mask & 4) pos += snprintf(o + pos, n - pos, "s");
    if (mask & 2) pos += snprintf(o + pos, n - pos, "x");
    if (mask & 1) pos += snprintf(o + pos, n - pos, "c");
}

int disasm_arm(uint32_t addr, uint32_t op, char *buf, size_t len) {
    uint8_t cond = op >> 28;

    if (cond == 0xf) {
        if ((op & 0x0e000000) == 0x0a000000) {
            int32_t off = ((int32_t)(op << 8)) >> 6;
            uint32_t target = addr + 8 + off + ((op >> 23) & 2);
            emit(buf, len, "blx 0x%08x", target);
        } else if ((op & 0x0d70f000) == 0x0550f000) {
            emit(buf, len, "pld [%s]", reg_s[(op >> 16) & 0xf]);
        } else {
            emit(buf, len, "undef");
        }
        return 4;
    }

    const char *c = cond_s[cond];
    uint8_t rn = (op >> 16) & 0xf;
    uint8_t rd = (op >> 12) & 0xf;
    uint8_t rs = (op >>  8) & 0xf;
    uint8_t rm = op & 0xf;

    if ((op & 0x0ffffff0) == 0x012fff10) {
        emit(buf, len, "bx%s %s", c, reg_s[rm]);
    } else if ((op & 0x0ffffff0) == 0x012fff30) {
        emit(buf, len, "blx%s %s", c, reg_s[rm]);
    } else if ((op & 0x0fff0ff0) == 0x016f0f10) {
        emit(buf, len, "clz%s %s, %s", c, reg_s[rd], reg_s[rm]);
    } else if ((op & 0xfff000f0) == 0xe1200070) {
        emit(buf, len, "bkpt #0x%x", ((op >> 4) & 0xfff0) | (op & 0xf));
    } else if ((op & 0x0fc000f0) == 0x00000090) {
        bool a = (op >> 21) & 1;
        const char *s = ((op >> 20) & 1) ? "s" : "";

        // MUL/MLA put the destination in bits 16-19 and the accumulator in 12-15.
        if (a)
            emit(buf, len, "mla%s%s %s, %s, %s, %s", s, c, reg_s[rn], reg_s[rm], reg_s[rs], reg_s[rd]);
        else
            emit(buf, len, "mul%s%s %s, %s, %s", s, c, reg_s[rn], reg_s[rm], reg_s[rs]);
    } else if ((op & 0x0f8000f0) == 0x00800090) {
        emit(buf, len, "%s%s%s%s %s, %s, %s, %s",
            ((op >> 22) & 1) ? "s" : "u",
            ((op >> 21) & 1) ? "mlal" : "mull",
            ((op >> 20) & 1) ? "s" : "", c,
            reg_s[rd], reg_s[rn], reg_s[rm], reg_s[rs]);
    } else if ((op & 0x0fb00ff0) == 0x01000090) {
        emit(buf, len, "swp%s%s %s, %s, [%s]", ((op >> 22) & 1) ? "b" : "", c, reg_s[rd], reg_s[rm], reg_s[rn]);
    } else if ((op & 0x0e000090) == 0x00000090) {
        arm_halfword_xfer(addr, op, c, buf, len);
    } else if ((op & 0x0fbf0fff) == 0x010f0000) {
        emit(buf, len, "mrs%s %s, %s", c, reg_s[rd], (op & (1 << 22)) ? "spsr" : "cpsr");
    } else if ((op & 0x0fb0fff0) == 0x0120f000) {
        char psr[12];
        fmt_psr_fields(psr, sizeof(psr), op);
        emit(buf, len, "msr%s %s, %s", c, psr, reg_s[rm]);
    } else if ((op & 0x0fb0f000) == 0x0320f000) {
        char psr[12], imm[16];
        fmt_psr_fields(psr, sizeof(psr), op);
        fmt_imm(imm, sizeof(imm), ror32(op & 0xff, ((op >> 8) & 0xf) * 2));
        emit(buf, len, "msr%s %s, %s", c, psr, imm);
    } else if ((op & 0x0c000000) == 0x00000000) {
        arm_data_proc(addr, op, c, buf, len);
    } else if ((op & 0x0c000000) == 0x04000000) {
        arm_single_xfer(addr, op, c, buf, len);
    } else if ((op & 0x0e000000) == 0x08000000) {
        arm_block_xfer(op, c, buf, len);
    } else if ((op & 0x0e000000) == 0x0a000000) {
        int32_t off = ((int32_t)(op << 8)) >> 6;
        emit(buf, len, "%s%s 0x%08x", ((op >> 24) & 1) ? "bl" : "b", c, addr + 8 + off);
    } else if ((op & 0x0f000000) == 0x0f000000) {
        emit(buf, len, "swi%s #0x%x", c, op & 0xffffff);
    } else {
        emit(buf, len, "undef");
    }

    return 4;
}

//================Thumb================

int disasm_thumb(uint32_t addr, uint16_t op, uint16_t next, char *buf, size_t len) {
    uint8_t rd = op & 7;
    uint8_t rs = (op >> 3) & 7;

    if ((op & 0xf800) < 0x1800) {
        uint8_t type = (op >> 11) & 3;
        uint8_t off  = (op >> 6) & 0x1f;

        if (type != 0 && off == 0) off = 32;

        emit(buf, len, "%s %s, %s, #%u", shift_s[type], reg_s[rd], reg_s[rs], off);
    } else if ((op & 0xf800) == 0x1800) {
        const char *name = (op & 0x200) ? "sub" : "add";
        uint8_t n = (op >> 6) & 7;

        if (op & 0x400)
            emit(buf, len, "%s %s, %s, #%u", name, reg_s[rd], reg_s[rs], n);
        else
            emit(buf, len, "%s %s, %s, %s", name, reg_s[rd], reg_s[rs], reg_s[n]);
    } else if ((op & 0xe000) == 0x2000) {
        static const char *names[4] = { "mov", "cmp", "add", "sub" };
        char imm[16];

        fmt_imm(imm, sizeof(imm), op & 0xff);
        emit(buf, len, "%s %s, %s", names[(op >> 11) & 3], reg_s[(op >> 8) & 7], imm);
    } else if ((op & 0xfc00) == 0x4000) {
        emit(buf, len, "%s %s, %s", t16_alu_s[(op >> 6) & 0xf], reg_s[rd], reg_s[rs]);
    } else if ((op & 0xfc00) == 0x4400) {
        static const char *names[3] = { "add", "cmp", "mov" };
        uint8_t o  = (op >> 8) & 3;
        uint8_t hd = (op & 7) | ((op >> 4) & 8);
        uint8_t hs = (op >> 3) & 0xf;

        if (o == 3)
            emit(buf, len, "%s %s", (op & 0x80) ? "blx" : "bx", reg_s[hs]);
        else
            emit(buf, len, "%s %s, %s", names[o], reg_s[hd], reg_s[hs]);
    } else if ((op & 0xf800) == 0x4800) {
        uint32_t imm = (op & 0xff) << 2;
        uint32_t target = ((addr + 4) & ~3) + imm;

        emit(buf, len, "ldr %s, [pc, #0x%x] ; =0x%08x", reg_s[(op >> 8) & 7], imm, target);
    } else if ((op & 0xf000) == 0x5000) {
        static const char *word_s[4] = { "str",  "strb", "ldr",  "ldrb"  };
        static const char *half_s[4] = { "strh", "ldsb", "ldrh", "ldsh"  };
        const char *name = (op & 0x200) ? half_s[(op >> 10) & 3] : word_s[(op >> 10) & 3];

        emit(buf, len, "%s %s, [%s, %s]", name, reg_s[rd], reg_s[rs], reg_s[(op >> 6) & 7]);
    } else if ((op & 0xe000) == 0x6000) {
        bool b = (op >> 12) & 1;
        bool l = (op >> 11) & 1;
        uint32_t off = ((op >> 6) & 0x1f) << (b ? 0 : 2);
        const char *name = l ? (b ? "ldrb" : "ldr") : (b ? "strb" : "str");

        if (off)
            emit(buf, len, "%s %s, [%s, #0x%x]", name, reg_s[rd], reg_s[rs], off);
        else
            emit(buf, len, "%s %s, [%s]", name, reg_s[rd], reg_s[rs]);
    } else if ((op & 0xf000) == 0x8000) {
        uint32_t off = ((op >> 6) & 0x1f) << 1;
        const char *name = (op & 0x800) ? "ldrh" : "strh";

        if (off)
            emit(buf, len, "%s %s, [%s, #0x%x]", name, reg_s[rd], reg_s[rs], off);
        else
            emit(buf, len, "%s %s, [%s]", name, reg_s[rd], reg_s[rs]);
    } else if ((op & 0xf000) == 0x9000) {
        emit(buf, len, "%s %s, [sp, #0x%x]", (op & 0x800) ? "ldr" : "str", reg_s[(op >> 8) & 7], (op & 0xff) << 2);
    } else if ((op & 0xf000) == 0xa000) {
        uint32_t imm = (op & 0xff) << 2;

        if (op & 0x800)
            emit(buf, len, "add %s, sp, #0x%x", reg_s[(op >> 8) & 7], imm);
        else
            emit(buf, len, "add %s, pc, #0x%x ; =0x%08x", reg_s[(op >> 8) & 7], imm, ((addr + 4) & ~3) + imm);
    } else if ((op & 0xff00) == 0xb000) {
        emit(buf, len, "%s sp, #0x%x", (op & 0x80) ? "sub" : "add", (op & 0x7f) << 2);
    } else if ((op & 0xf600) == 0xb400) {
        bool l = (op >> 11) & 1;
        uint16_t list = op & 0xff;
        char rl[80];

        if (op & 0x100) list |= l ? (1 << 15) : (1 << 14);

        fmt_reglist(rl, sizeof(rl), list);
        emit(buf, len, "%s %s", l ? "pop" : "push", rl);
    } else if ((op & 0xff00) == 0xbe00) {
        emit(buf, len, "bkpt #0x%x", op & 0xff);
    } else if ((op & 0xf000) == 0xc000) {
        bool l = (op >> 11) & 1;
        uint8_t rb = (op >> 8) & 7;
        bool wb = !(l && (op & (1 << rb)));
        char rl[80];

        fmt_reglist(rl, sizeof(rl), op & 0xff);
        emit(buf, len, "%s %s%s, %s", l ? "ldmia" : "stmia", reg_s[rb], wb ? "!" : "", rl);
    } else if ((op & 0xf000) == 0xd000) {
        uint8_t cond = (op >> 8) & 0xf;

        if (cond == 0xf)
            emit(buf, len, "swi #0x%x", op & 0xff);
        else if (cond == 0xe)
            emit(buf, len, "undef");
        else
            emit(buf, len, "b%s 0x%08x", cond_s[cond], addr + 4 + ((int32_t)(int8_t)(op & 0xff) << 1));
    } else if ((op & 0xf800) == 0xe000) {
        emit(buf, len, "b 0x%08x", addr + 4 + (((int32_t)((uint32_t)op << 21)) >> 20));
    } else if ((op & 0xf800) == 0xf000) {
        int32_t hi = ((int32_t)((uint32_t)op << 21)) >> 9;
        uint32_t lr = addr + 4 + hi;

        if ((next & 0xf800) == 0xf800) {
            emit(buf, len, "bl 0x%08x", lr + ((next & 0x7ff) << 1));
            return 4;
        }

        if ((next & 0xf800) == 0xe800) {
            emit(buf, len, "blx 0x%08x", (lr + ((next & 0x7ff) << 1)) & ~3);
            return 4;
        }

        emit(buf, len, "bl.prefix lr=0x%08x", lr);
    } else if ((op & 0xf800) == 0xf800) {
        emit(buf, len, "bl.suffix lr+0x%x", (op & 0x7ff) << 1);
    } else if ((op & 0xf800) == 0xe800) {
        emit(buf, len, "blx.suffix lr+0x%x", (op & 0x7ff) << 1);
    } else {
        emit(buf, len, "undef");
    }

    return 2;
}
