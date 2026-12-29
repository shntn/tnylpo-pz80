/* ref.c - redcode/Z80 を、回路の結果と比べる相手として動かす */
#include <string.h>
#include <Z80.h>
#include "ref.h"

static Z80 z;
static unsigned char ram[0x10000];
static struct ref_result *res;
static int only_prefix;        /* この命令で、まだ DD か FD しか読んでいない */

static void
event(int kind, unsigned addr, unsigned data) {
	struct bus *b;
	if (kind != BUS_MR || (data != 0xdd && data != 0xfd)) only_prefix = 0;
	if (res->nbus == MAXBUS) return;
	b = res->bus + res->nbus++;
	b->kind = kind; b->addr = addr; b->data = data;
}

static zuint8
mem_read(void *context, zuint16 addr) {
	(void) context;
	event(BUS_MR, addr, ram[addr]);
	return ram[addr];
}

static void
mem_write(void *context, zuint16 addr, zuint8 data) {
	(void) context;
	event(BUS_MW, addr, data);
	ram[addr] = data;
}

/* 装置はつながっていないので、入力はいつも FF */
static zuint8
io_in(void *context, zuint16 addr) {
	(void) context;
	event(BUS_IR, addr, 0xff);
	return 0xff;
}

static void
io_out(void *context, zuint16 addr, zuint8 data) {
	(void) context;
	event(BUS_IW, addr, data);
}

static void
get(struct ref_result *out) {
	struct regs *s = &out->s;
	s->af = Z80_AF(z); s->bc = Z80_BC(z); s->de = Z80_DE(z); s->hl = Z80_HL(z);
	s->af2 = Z80_AF_(z); s->bc2 = Z80_BC_(z);
	s->de2 = Z80_DE_(z); s->hl2 = Z80_HL_(z);
	s->ix = Z80_IX(z); s->iy = Z80_IY(z); s->sp = Z80_SP(z);
	s->wz = Z80_MEMPTR(z); s->i = z.i; s->r = z80_r(&z);
	out->pc = Z80_PC(z);
}

void
ref_init(const struct regs *s, unsigned pc, const unsigned char *mem) {
	memset(&z, 0, sizeof z);
	z.fetch_opcode = z.fetch = z.read = mem_read;
	z.write = mem_write;
	z.in = io_in; z.out = io_out;
	z.options = Z80_MODEL_ZILOG_NMOS;
	z80_power(&z, 1);
	Z80_AF(z) = s->af; Z80_BC(z) = s->bc; Z80_DE(z) = s->de; Z80_HL(z) = s->hl;
	Z80_AF_(z) = s->af2; Z80_BC_(z) = s->bc2;
	Z80_DE_(z) = s->de2; Z80_HL_(z) = s->hl2;
	Z80_IX(z) = s->ix; Z80_IY(z) = s->iy; Z80_SP(z) = s->sp;
	Z80_MEMPTR(z) = s->wz; Z80_PC(z) = pc;
	z.i = s->i; z.r = z.r7 = s->r;
	z.q = 0;
	memcpy(ram, mem, sizeof ram);
}

void
ref_step(unsigned clocks, struct ref_result *out) {
	res = out;
	out->nbus = 0;
	out->clocks = 0;
	only_prefix = 1;
	do out->clocks += z80_execute(&z, 1);
	while (out->clocks < clocks || only_prefix);
	get(out);
}

void
ref_service(unsigned a, unsigned bc, unsigned de, unsigned hl,
    const unsigned char *mem, struct ref_result *out) {
	unsigned sp = Z80_SP(z);
	res = out;
	out->nbus = 0;
	if (mem != ram) memcpy(ram, mem, sizeof ram);
	Z80_A(z) = a; Z80_BC(z) = bc; Z80_DE(z) = de; Z80_HL(z) = hl;
	/* 残りは RET 1個と同じ */
	Z80_PC(z) = ram[sp] | ram[(sp + 1) & 0xffff] << 8;
	event(BUS_MR, sp, ram[sp]);
	event(BUS_MR, (sp + 1) & 0xffff, ram[(sp + 1) & 0xffff]);
	Z80_MEMPTR(z) = Z80_PC(z);
	Z80_SP(z) = sp + 2;
	z.r++;
	z.q = 0;
	out->clocks = 10;
	get(out);
}

unsigned char *
ref_memory(void) {
	return ram;
}

void
ref_state(struct ref_result *out) {
	get(out);
}

long
ref_memory_diff(const unsigned char *mem) {
	long i;
	if (! memcmp(ram, mem, sizeof ram)) return -1;
	for (i = 0; ram[i] == mem[i]; i++) ;
	return i;
}

unsigned
ref_peek(unsigned addr) {
	return ram[addr & 0xffff];
}
