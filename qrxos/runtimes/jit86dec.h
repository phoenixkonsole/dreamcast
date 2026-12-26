/* 80386 instructions for jit86.h: what they are, how long, which flags they read and write */
enum { J_BAD, J_NOP, J_BT, J_MOV, J_MOVX, J_ALU, J_TEST, J_LEA, J_INC, J_PUSH, J_POP, J_SH, J_IMUL, J_MUL, J_DIV, J_NOT, J_NEG, J_XCHG, J_CDQ, J_CWDE,
       J_BSWAP, J_SHD, J_SETCC, J_CMOV, J_EXEC, J_FPM, J_FPR, J_FSW, J_SAHF, J_FTOL, J_LEAVE, J_PUSHA, J_POPA,
       J_JCC, J_LOOP, J_JMP, J_CALL, J_RET, J_JMPR, J_CALLR };          /* from J_JCC on: the end of a block */
#define J_NONE 0xFF
#define JF_C 1u                         /* the carry; the other arithmetic flags */
#define JF_R 2u
#define JF_ALL 3u
#ifndef J86_ABI
#define J86_ABI 1
#endif
/* Only for the analysis: wanted by nobody but whoever a RET or an indirect jump leads to. Functions do hand
 * results back in the flags, but not those of ADD ESP, and not a carry from before an INC or DEC. */
#if J86_ABI
#define JF_FAR 12u
#else
#define JF_FAR 3u
#endif
#define JF_NEAR(l) (uint8_t)(((l) & 3) | (l) >> 2)
typedef struct {
    uint8_t k, alu, z, cc;              /* z: 0 byte, 1 word, 2 long */
    uint8_t rm, reg, base, idx, sh, seg;/* rm J_NONE: memory */
    uint8_t dir, imm, sx, len, fr, fw;  /* dir: reg is the destination; imm: the source is `val` */
    uint32_t disp, val, eip;
    const uint8_t *dp, *ip;             /* where `disp` and `val` were read from, if they have 4 bytes; then their places in the instruction */
    uint8_t xop;                        /* the first byte of a floating point instruction */
    uint8_t dpos, ipos, soft;           /* soft: 1 val, 2 disp are words the program changes, see jit86.h */
    uint8_t pass;                       /* it leaves the flags or some of them: reads them only when somebody wants them later */
    uint8_t ib;                         /* ipos is the place of a single byte, the last one */
    j86_fn fn;
} j86_op;
static const uint8_t *j86_modrm(const uint8_t *p, j86_op *o)
{
    unsigned b = *p++, mod = b >> 6, rm = b & 7;
    o->reg = b >> 3 & 7; o->base = o->idx = J_NONE; o->sh = 0; o->disp = 0;
    if (mod == 3) { o->rm = (uint8_t)rm; return p; }
    o->rm = J_NONE;
    if (rm == 4) {
        unsigned s = *p++;
        if ((s >> 3 & 7) != 4) { o->idx = s >> 3 & 7; o->sh = s >> 6; }
        if ((s & 7) == 5 && !mod) { o->dp = p; o->disp = ld32(p); return p + 4; }
        o->base = s & 7;
    } else if (rm == 5 && !mod) { o->dp = p; o->disp = ld32(p); return p + 4; }
    else o->base = (uint8_t)rm;
    if (mod == 1) o->disp = (uint32_t)(int32_t)(int8_t)*p++;
    else if (mod == 2) { o->dp = p; o->disp = ld32(p); p += 4; }
    return p;
}
static void j86_flagsof(j86_op *o)
{
    static const uint8_t ccf[8] = { JF_R, JF_C, JF_R, JF_ALL, JF_R, JF_R, JF_R, JF_R };
    o->fr = o->fw = 0;
    switch (o->k) {
    case J_ALU: o->fw = JF_ALL; if (o->alu == 2 || o->alu == 3) o->fr = JF_C; break;
    case J_TEST: case J_NEG: case J_IMUL: case J_MUL: o->fw = JF_ALL; break;
    case J_INC: o->fw = JF_R; break;
    case J_SH: if (o->alu < 4 || !o->imm) o->pass = 1; if (o->alu == 2 || o->alu == 3) o->fr = JF_C; o->fw = o->alu >= 4 && o->imm ? JF_ALL : 0; break;
    case J_BT: o->fw = JF_C; o->pass = 1; break;
    case J_SHD: if (o->imm) o->fw = JF_ALL; else o->pass = 1; break;
    case J_SETCC: case J_CMOV: case J_JCC: o->fr = ccf[o->cc >> 1]; break;
    case J_SAHF: o->fr = JF_R; o->fw = JF_C; break;
    case J_BAD: o->fr = JF_ALL; break;
    case J_RET: case J_JMPR: case J_CALLR: o->fr = JF_FAR; break;
    }
}
/* the instruction at p (at least 16 bytes are there), whose guest address is eip */
static void j86_decode(const uint8_t *p, uint32_t eip, j86_op *o)
{
    const uint8_t *start = p;
    unsigned op, rep = 0, z = 2, n;
    int exec_fr = JF_ALL;
    memset(o, 0, sizeof *o);
    o->rm = o->base = o->idx = o->seg = J_NONE; o->eip = eip;
    for (;;) {
        op = *p++;
        if (op == 0x66) z = 1;
        else if (op == 0xF2 || op == 0xF3) rep = op;
        else if (op == 0x64) o->seg = X86_FS;
        else if (op == 0x65) o->seg = X86_GS;
        else if (op != 0x2E && op != 0x3E && op != 0x26 && op != 0x36 && op != 0xF0) break;
        if (p - start > 4) goto bad;
    }
    o->z = (uint8_t)z;
    if (rep && !((op >= 0xA4 && op <= 0xA7) || (op >= 0xAA && op <= 0xAF) || op == 0x0F || op == 0x90 || op == 0xC3)) goto bad;
    switch (op) {
    case 0x00 ... 0x03: case 0x08 ... 0x0B: case 0x10 ... 0x13: case 0x18 ... 0x1B: case 0x20 ... 0x23: case 0x28 ... 0x2B: case 0x30 ... 0x33: case 0x38 ... 0x3B:
        p = j86_modrm(p, o); o->k = J_ALU; o->alu = op >> 3; o->dir = op >> 1 & 1; if (!(op & 1)) o->z = 0;
        if ((o->alu == 2 || o->alu == 3) && o->rm == J_NONE && !o->dir) goto exec;
        break;
    case 0x04: case 0x05: case 0x0C: case 0x0D: case 0x14: case 0x15: case 0x1C: case 0x1D: case 0x24: case 0x25: case 0x2C: case 0x2D: case 0x34: case 0x35: case 0x3C: case 0x3D:
        o->k = J_ALU; o->alu = op >> 3; o->rm = 0; o->imm = 1;
        if (!(op & 1)) { o->z = 0; o->val = *p++; } else if (z == 1) { o->val = ld16(p); p += 2; } else { o->ip = p; o->val = ld32(p); p += 4; }
        break;
    case 0x40 ... 0x4F: o->k = J_INC; o->alu = op >= 0x48; o->rm = op & 7; break;
    case 0x50 ... 0x57: if (z != 2) goto exec; o->k = J_PUSH; o->rm = op & 7; break;
    case 0x58 ... 0x5F: if (z != 2 || op == 0x5C) goto exec; o->k = J_POP; o->rm = op & 7; break;
    case 0x60: case 0x61: if (z != 2) { exec_fr = 0; goto exec; } o->k = op == 0x60 ? J_PUSHA : J_POPA; break;
    case 0x68: if (z != 2) { p += 2; exec_fr = 0; goto exec; } o->k = J_PUSH; o->imm = 1; o->ip = p; o->val = ld32(p); p += 4; break;
    case 0x6A: o->val = (uint32_t)(int32_t)(int8_t)*p++; if (z != 2) { exec_fr = 0; goto exec; } o->k = J_PUSH; o->imm = 1; break;
    case 0x69: case 0x6B:
        p = j86_modrm(p, o); o->k = J_IMUL; o->imm = 1;
        if (op == 0x6B) o->val = (uint32_t)(int32_t)(int8_t)*p++; else if (z == 1) p += 2; else { o->ip = p; o->val = ld32(p); p += 4; }
        if (z == 1) goto exec;
        break;
    case 0x70 ... 0x7F: if (z != 2) goto bad; o->k = J_JCC; o->cc = op & 15; o->val = (uint32_t)(int32_t)(int8_t)*p++; o->val += eip + (uint32_t)(p - start); break;
    case 0x80: case 0x81: case 0x83:
        p = j86_modrm(p, o); o->k = J_ALU; o->alu = o->reg; o->imm = 1;
        if (op == 0x80) { o->z = 0; o->val = *p++; } else if (op == 0x83) o->val = (uint32_t)(int32_t)(int8_t)*p++;
        else if (z == 1) { o->val = ld16(p); p += 2; } else { o->ip = p; o->val = ld32(p); p += 4; }
        if ((o->alu == 2 || o->alu == 3) && o->rm == J_NONE) goto exec;
        break;
    case 0x84: case 0x85: p = j86_modrm(p, o); o->k = J_TEST; if (op == 0x84) o->z = 0; break;
    case 0x86: case 0x87: p = j86_modrm(p, o); if (op == 0x86 || z != 2 || o->rm == J_NONE) { exec_fr = 0; goto exec; } o->k = J_XCHG; break;
    case 0x88 ... 0x8B: p = j86_modrm(p, o); o->k = J_MOV; o->dir = op >> 1 & 1; if (!(op & 1)) o->z = 0; break;
    case 0x8D: p = j86_modrm(p, o); if (o->rm != J_NONE) goto bad; o->seg = J_NONE; if (z != 2) { exec_fr = 0; goto exec; } o->k = J_LEA; break;
    case 0x8F: p = j86_modrm(p, o); exec_fr = 0; goto exec;
    case 0x90: o->k = J_NOP; break;
    case 0x91 ... 0x97: if (z != 2) { exec_fr = 0; goto exec; } o->k = J_XCHG; o->rm = op & 7; o->reg = 0; break;
    case 0x98: if (z != 2) { exec_fr = 0; goto exec; } o->k = J_CWDE; break;
    case 0x99: if (z != 2) { exec_fr = 0; goto exec; } o->k = J_CDQ; break;
    case 0x9B: o->k = J_NOP; break;
    case 0x9E: o->k = J_SAHF; break;
    case 0x9C: case 0x9D: case 0x9F: case 0xF5: case 0xF8: case 0xF9: case 0xD6: goto exec;
    case 0xFC: case 0xFD: case 0xD7: exec_fr = 0; goto exec;
    case 0xA0 ... 0xA3: o->k = J_MOV; o->dir = op < 0xA2; if (!(op & 1)) o->z = 0; o->reg = 0; o->dp = p; o->disp = ld32(p); p += 4; break;
    case 0xA4: case 0xA5: case 0xAA ... 0xAD: exec_fr = 0; goto exec;
    case 0xA6: case 0xA7: case 0xAE: case 0xAF: goto exec;
    case 0xA8: case 0xA9: o->k = J_TEST; o->rm = 0; o->imm = 1;
        if (op == 0xA8) { o->z = 0; o->val = *p++; } else if (z == 1) { o->val = ld16(p); p += 2; } else { o->ip = p; o->val = ld32(p); p += 4; }
        break;
    case 0xB0 ... 0xB7: o->k = J_MOV; o->z = 0; o->rm = op & 7; o->imm = 1; o->val = *p++; break;
    case 0xB8 ... 0xBF: o->k = J_MOV; o->rm = op & 7; o->imm = 1; if (z == 1) { o->val = ld16(p); p += 2; } else { o->ip = p; o->val = ld32(p); p += 4; } break;
    case 0xC0: case 0xC1: case 0xD0 ... 0xD3:
        p = j86_modrm(p, o); o->k = J_SH; o->alu = o->reg; if (!(op & 1)) o->z = 0;
        if (op < 0xD0) { o->imm = 1; o->val = *p++ & 31; } else if (op < 0xD2) { o->imm = 1; o->val = 1; }
        if (o->rm == J_NONE && (o->alu < 4 || (o->imm && !o->val))) goto exec;
        if (o->imm && !o->val) o->k = J_NOP;
        break;
    case 0xC2: case 0xC3: if (z != 2) goto bad; o->k = J_RET; if (op == 0xC2) { o->val = ld16(p); p += 2; } break;
    case 0xC6: case 0xC7: p = j86_modrm(p, o); if (o->reg) goto bad; o->k = J_MOV; o->imm = 1;
        if (op == 0xC6) { o->z = 0; o->val = *p++; } else if (z == 1) { o->val = ld16(p); p += 2; } else { o->ip = p; o->val = ld32(p); p += 4; }
        break;
    case 0xC8: p += 3; exec_fr = 0; goto exec;
    case 0xC9: if (z != 2) { exec_fr = 0; goto exec; } o->k = J_LEAVE; break;
    case 0xD8 ... 0xDF: {
        int f = 1;
        p = j86_modrm(p, o);
        n = o->reg; o->alu = (uint8_t)n; o->xop = op;
        if (o->rm == J_NONE) {
            switch (op) {
            case 0xD8: o->fn = j86f_d8; break;
            case 0xDC: o->fn = j86f_dc; break;
            case 0xDA: o->fn = j86f_da; break;
            case 0xD9: o->fn = n == 0 ? j86f_fld4 : n == 2 || n == 3 ? j86f_fst4 : NULL; break;
            case 0xDD: o->fn = n == 0 ? j86f_fld8 : n == 2 || n == 3 ? j86f_fst8 : NULL; break;
            case 0xDB: o->fn = n == 0 ? j86f_fild4 : NULL; break;
            }
            if (o->fn) { o->k = J_FPM; break; }
        } else {
            static const uint8_t map[8] = { 0, 1, 2, 3, 5, 4, 7, 6 };
            switch (op) {
            case 0xD8: o->fn = j86f_r_d8; break;
            case 0xDC: case 0xDE: if (n == 2 || n == 3) break; o->fn = j86f_r_dc; o->alu = map[n] | (op == 0xDE ? 8 : 0); break;
            case 0xD9: if (n == 0) o->fn = j86f_r_fld; break;
            case 0xDD: if (n == 2 || n == 3) o->fn = j86f_r_fst; break;
            case 0xDF: if (n == 4 && !o->rm) { o->k = J_FSW; f = 0; } break;
            }
            if (!f) break;
            if (o->fn) { o->k = J_FPR; break; }
            if (((op == 0xDA || op == 0xDB) && n < 4) || ((op == 0xDB || op == 0xDF) && (n == 5 || n == 6))) goto exec;
        }
        exec_fr = 0; goto exec; }
    case 0xE2: if (z != 2) goto bad; o->k = J_LOOP; o->val = (uint32_t)(int32_t)(int8_t)*p++; o->val += eip + (uint32_t)(p - start); break;
    case 0xE8: case 0xE9: if (z != 2) goto bad; o->k = op == 0xE8 ? J_CALL : J_JMP; o->ip = p; o->val = ld32(p); p += 4; o->val += eip + (uint32_t)(p - start); break;
    case 0xEB: if (z != 2) goto bad; o->k = J_JMP; o->val = (uint32_t)(int32_t)(int8_t)*p++; o->val += eip + (uint32_t)(p - start); break;
    case 0xF6: case 0xF7:
        p = j86_modrm(p, o); if (op == 0xF6) o->z = 0;
        switch (o->reg) {
        case 0: case 1: o->k = J_TEST; o->imm = 1; if (!o->z) o->val = *p++; else if (z == 1) { o->val = ld16(p); p += 2; } else { o->ip = p; o->val = ld32(p); p += 4; } break;
        case 2: if (o->z != 2 || o->rm == J_NONE) { exec_fr = 0; goto exec; } o->k = J_NOT; break;
        case 3: if (o->z != 2 || o->rm == J_NONE) goto exec; o->k = J_NEG; break;
        case 4: case 5: if (o->z != 2) goto exec; o->k = J_MUL; o->alu = o->reg & 1; break;
        default: if (o->z != 2) { exec_fr = 0; goto exec; } o->k = J_DIV; o->alu = o->reg & 1;
        }
        break;
    case 0xFE: case 0xFF:
        p = j86_modrm(p, o); if (op == 0xFE) o->z = 0;
        if (o->reg < 2) { o->k = J_INC; o->alu = o->reg; break; }
        if (op == 0xFE || z != 2) goto bad;
        if (o->reg == 2) o->k = J_CALLR; else if (o->reg == 4) o->k = J_JMPR; else if (o->reg == 6) o->k = J_PUSH; else goto bad;
        break;
    case 0x0F:
        op = *p++;
        switch (op) {
        case 0x80 ... 0x8F: if (z != 2) goto bad; o->k = J_JCC; o->cc = op & 15; o->ip = p; o->val = ld32(p); p += 4; o->val += eip + (uint32_t)(p - start); break;
        case 0x90 ... 0x9F: p = j86_modrm(p, o); o->k = J_SETCC; o->z = 0; o->cc = op & 15; break;
        case 0x40 ... 0x4F: p = j86_modrm(p, o); if (z != 2) goto exec; o->k = J_CMOV; o->cc = op & 15; break;
        case 0xAF: p = j86_modrm(p, o); if (z != 2) goto exec; o->k = J_IMUL; break;
        case 0xB6: case 0xB7: case 0xBE: case 0xBF: p = j86_modrm(p, o); if (z != 2) { exec_fr = 0; goto exec; } o->k = J_MOVX; o->z = op & 1; o->sx = op >= 0xBE; break;
        case 0xC8 ... 0xCF: if (z != 2) goto bad; o->k = J_BSWAP; o->rm = op & 7; break;
        case 0x31: exec_fr = 0; goto exec;
        case 0x77: exec_fr = 0; goto exec;
        case 0xA4: case 0xA5: case 0xAC: case 0xAD:             /* alu: to the right; by imm or CL */
            p = j86_modrm(p, o); o->alu = op >> 3 & 1; if (!(op & 1)) { o->imm = 1; o->val = *p++ & 31; }
            if (z != 2 || o->rm == J_NONE) goto exec;
            o->k = o->imm && !o->val ? J_NOP : J_SHD;
            break;
        case 0xA3: case 0xAB: case 0xB3: case 0xBB: case 0xB0: case 0xB1: case 0xC0: case 0xC1: case 0xBC: case 0xBD: p = j86_modrm(p, o); goto exec;
        case 0xBA: p = j86_modrm(p, o) + 1; if (z != 2 || o->reg != 4) goto exec; o->k = J_BT; o->imm = 1; o->val = p[-1]; break;
        case 0x10 ... 0x17: case 0x28 ... 0x2D: case 0x50 ... 0x6F: case 0x74 ... 0x76: case 0x7E: case 0x7F: case 0xD1 ... 0xEF: case 0xF1 ... 0xFE:
            p = j86_modrm(p, o); exec_fr = 0; goto exec;
        case 0x2E: case 0x2F: p = j86_modrm(p, o); goto exec;
        case 0x70 ... 0x73: case 0xC2: case 0xC4: case 0xC5: case 0xC6: p = j86_modrm(p, o) + 1; exec_fr = 0; goto exec;
        default: goto bad;
        }
        break;
    default: goto bad;
    }
    o->len = (uint8_t)(p - start);
    if (o->len > 15) goto bad;
    if (o->dp) o->dpos = (uint8_t)(o->dp - start);
    if (o->ip && o->imm) o->ipos = (uint8_t)(o->ip - start);
    else if (o->imm && ((!o->z && (o->k == J_ALU || o->k == J_MOV || o->k == J_TEST)) || (o->z == 2 && o->k == J_ALU && !o->ip))) { o->ib = 1; o->ipos = (uint8_t)(o->len - 1); }
    j86_flagsof(o);
    return;
exec:
    o->k = J_EXEC; o->len = (uint8_t)(p - start); o->fr = (uint8_t)exec_fr; o->fw = 0;
    if (o->len > 15) goto bad;
    return;
bad:
    o->k = J_BAD; o->len = 0; o->fr = JF_ALL; o->fw = 0;
}
