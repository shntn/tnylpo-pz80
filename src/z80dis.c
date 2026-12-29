#include <stdio.h>
#include <string.h>
#include "z80dis.h"

static const char *const R8[8] = { "B", "C", "D", "E", "H", "L", "(HL)", "A" };
static const char *const CC[8] = { "NZ", "Z", "NC", "C", "PO", "PE", "P", "M" };
static const char *const ALU[8] = { "ADD A,", "ADC A,", "SUB ", "SBC A,",
    "AND ", "XOR ", "OR ", "CP " };
static const char *const ROT[8] = { "RLC", "RRC", "RL", "RR", "SLA", "SRA",
    "SLL", "SRL" };

struct ctx {
	const unsigned char *b;
	int n;               /* 読んだバイト数 */
	const char *xy;      /* "IX" / "IY" / NULL */
	int d, have_d;       /* 変位 */
	char tmp[2][16];
	int t;
};

static int nn(struct ctx *c) {
	int v = c->b[c->n] | (c->b[c->n + 1] << 8);
	c->n += 2;
	return v;
}

static const char *mem(struct ctx *c) {
	char *s = c->tmp[c->t++ & 1];
	if (! c->xy) return "(HL)";
	if (! c->have_d) { c->d = (signed char) c->b[c->n++]; c->have_d = 1; }
	sprintf(s, "(%s%c%02X)", c->xy, c->d < 0 ? '-' : '+',
	    c->d < 0 ? -c->d : c->d);
	return s;
}

/* 8ビットのオペランド。withmem は同じ命令に (IX+d) があるか（その場合 H/L はそのまま） */
static const char *r8(struct ctx *c, int r, int withmem) {
	char *s;
	if (r == 6) return mem(c);
	if (c->xy && ! withmem && (r == 4 || r == 5)) {
		s = c->tmp[c->t++ & 1];
		sprintf(s, "%s%c", c->xy, r == 4 ? 'H' : 'L');
		return s;
	}
	return R8[r];
}

static const char *rp(struct ctx *c, int p, int af) {
	static const char *const t[4] = { "BC", "DE", "HL", "SP" };
	if (p == 3 && af) return "AF";
	if (p == 2 && c->xy) return c->xy;
	return t[p];
}

int
z80dis(const unsigned char *b, unsigned pc, char *out, unsigned long size) {
	struct ctx c;
	int op, x, y, z, p, q;
	const char *s, *hl;
	memset(&c, 0, sizeof c);
	c.b = b;
	op = b[c.n++];
	while ((op == 0xdd || op == 0xfd) && c.n < 8) {
		c.xy = op == 0xdd ? "IX" : "IY";
		op = b[c.n++];
	}
	x = op >> 6; y = (op >> 3) & 7; z = op & 7; p = y >> 1; q = y & 1;
	hl = c.xy ? c.xy : "HL";

	if (op == 0xcb) {
		if (c.xy) s = mem(&c); else s = NULL;
		op = b[c.n++];
		x = op >> 6; y = (op >> 3) & 7; z = op & 7;
		if (! s) s = R8[z];
		if (x == 0) snprintf(out, size, "%s %s", ROT[y], s);
		else snprintf(out, size, "%s %d,%s",
		    x == 1 ? "BIT" : x == 2 ? "RES" : "SET", y, s);
		/* 非公開: DDCB系は結果をレジスタにも書く */
		if (c.xy && x != 1 && z != 6)
			snprintf(out + strlen(out), size - strlen(out), ",%s", R8[z]);
		return c.n;
	}
	if (op == 0xed) {
		static const char *const blk[4][4] = {
			{ "LDI", "CPI", "INI", "OUTI" },
			{ "LDD", "CPD", "IND", "OUTD" },
			{ "LDIR", "CPIR", "INIR", "OTIR" },
			{ "LDDR", "CPDR", "INDR", "OTDR" } };
		static const char *const z7[8] = { "LD I,A", "LD R,A", "LD A,I",
		    "LD A,R", "RRD", "RLD", "NOP*", "NOP*" };
		static const int im[8] = { 0, 0, 1, 2, 0, 0, 1, 2 };
		c.xy = NULL;
		op = b[c.n++];
		x = op >> 6; y = (op >> 3) & 7; z = op & 7; p = y >> 1; q = y & 1;
		if (x == 2 && z <= 3 && y >= 4) {
			snprintf(out, size, "%s", blk[y - 4][z]);
		} else if (x != 1) {
			snprintf(out, size, "NOP*");
		} else switch (z) {
		case 0:
			if (y == 6) snprintf(out, size, "IN F,(C)");
			else snprintf(out, size, "IN %s,(C)", R8[y]);
			break;
		case 1:
			snprintf(out, size, "OUT (C),%s", y == 6 ? "0" : R8[y]);
			break;
		case 2:
			snprintf(out, size, "%s HL,%s", q ? "ADC" : "SBC", rp(&c, p, 0));
			break;
		case 3:
			if (q) snprintf(out, size, "LD %s,(%04X)", rp(&c, p, 0), nn(&c));
			else snprintf(out, size, "LD (%04X),%s", nn(&c), rp(&c, p, 0));
			break;
		case 4: snprintf(out, size, "NEG"); break;
		case 5: snprintf(out, size, y == 1 ? "RETI" : "RETN"); break;
		case 6: snprintf(out, size, "IM %d", im[y]); break;
		default: snprintf(out, size, "%s", z7[y]); break;
		}
		return c.n;
	}
	if (x == 1) {
		if (op == 0x76) snprintf(out, size, "HALT");
		else {
			int m = (y == 6 || z == 6);
			const char *dst = r8(&c, y, m), *src = r8(&c, z, m);
			snprintf(out, size, "LD %s,%s", dst, src);
		}
		return c.n;
	}
	if (x == 2) {
		snprintf(out, size, "%s%s", ALU[y], r8(&c, z, 0));
		return c.n;
	}
	if (x == 0) switch (z) {
	case 0:
		if (y == 0) snprintf(out, size, "NOP");
		else if (y == 1) snprintf(out, size, "EX AF,AF'");
		else {
			unsigned t = (pc + c.n + 1 + (signed char) b[c.n]) & 0xffff;
			c.n++;
			if (y == 2) snprintf(out, size, "DJNZ %04X", t);
			else if (y == 3) snprintf(out, size, "JR %04X", t);
			else snprintf(out, size, "JR %s,%04X", CC[y - 4], t);
		}
		break;
	case 1:
		if (q) snprintf(out, size, "ADD %s,%s", hl, rp(&c, p, 0));
		else snprintf(out, size, "LD %s,%04X", rp(&c, p, 0), nn(&c));
		break;
	case 2:
		switch (y) {
		case 0: snprintf(out, size, "LD (BC),A"); break;
		case 1: snprintf(out, size, "LD A,(BC)"); break;
		case 2: snprintf(out, size, "LD (DE),A"); break;
		case 3: snprintf(out, size, "LD A,(DE)"); break;
		case 4: snprintf(out, size, "LD (%04X),%s", nn(&c), hl); break;
		case 5: snprintf(out, size, "LD %s,(%04X)", hl, nn(&c)); break;
		case 6: snprintf(out, size, "LD (%04X),A", nn(&c)); break;
		default: snprintf(out, size, "LD A,(%04X)", nn(&c)); break;
		}
		break;
	case 3: snprintf(out, size, "%s %s", q ? "DEC" : "INC", rp(&c, p, 0)); break;
	case 4: snprintf(out, size, "INC %s", r8(&c, y, 0)); break;
	case 5: snprintf(out, size, "DEC %s", r8(&c, y, 0)); break;
	case 6:
		s = r8(&c, y, 0);    /* 変位は即値より先に読む */
		snprintf(out, size, "LD %s,%02X", s, b[c.n]);
		c.n++;
		break;
	default: {
		static const char *const t[8] = { "RLCA", "RRCA", "RLA", "RRA",
		    "DAA", "CPL", "SCF", "CCF" };
		snprintf(out, size, "%s", t[y]);
		break; }
	}
	else switch (z) {
	case 0: snprintf(out, size, "RET %s", CC[y]); break;
	case 1:
		if (! q) snprintf(out, size, "POP %s", rp(&c, p, 1));
		else if (p == 0) snprintf(out, size, "RET");
		else if (p == 1) snprintf(out, size, "EXX");
		else if (p == 2) snprintf(out, size, "JP (%s)", hl);
		else snprintf(out, size, "LD SP,%s", hl);
		break;
	case 2: snprintf(out, size, "JP %s,%04X", CC[y], nn(&c)); break;
	case 3:
		switch (y) {
		case 0: snprintf(out, size, "JP %04X", nn(&c)); break;
		case 2: snprintf(out, size, "OUT (%02X),A", b[c.n]); c.n++; break;
		case 3: snprintf(out, size, "IN A,(%02X)", b[c.n]); c.n++; break;
		case 4: snprintf(out, size, "EX (SP),%s", hl); break;
		case 5: snprintf(out, size, "EX DE,HL"); break;
		case 6: snprintf(out, size, "DI"); break;
		default: snprintf(out, size, "EI"); break;
		}
		break;
	case 4: snprintf(out, size, "CALL %s,%04X", CC[y], nn(&c)); break;
	case 5:
		if (q) snprintf(out, size, "CALL %04X", nn(&c));
		else snprintf(out, size, "PUSH %s", rp(&c, p, 1));
		break;
	case 6: snprintf(out, size, "%s%02X", ALU[y], b[c.n]); c.n++; break;
	default: snprintf(out, size, "RST %02X", y * 8); break;
	}
	return c.n;
}
