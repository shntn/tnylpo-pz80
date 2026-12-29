/* cpu_pz80.c - tnylpo の CPU 部分を redcode/Z80 か perfectz80 に差し替える
 *
 * tnylpo の cpu.c をそのまま取り込み、実行ループ cpu_run() だけを置き換える。
 * tnylpo、redcode/Z80、perfectz80 の元のソースは変更しない。
 *
 * 普段は redcode/Z80（ref.c）が速く実行する。--cpu perfectz80 を付けると、
 * 次のように perfectz80 が実行する。
 *
 *   - プログラムの命令は、すべて perfectz80（トランジスタの回路データ）が実行する。
 *   - CP/M の入口の番地（tnylpo の MAGIC_ADDRESS 以降）に来たら、tnylpo の
 *     os_call() が処理する。結果は、レジスタに値を入れる短い命令列を Z80 に
 *     読ませて戻す。トランジスタの状態を外から書き換えることはしない。
 *   - 1命令ごとの状態は、次の命令の M1 サイクルの T4 で読む。Z80 は次の命令を
 *     読みながら前の結果を書き込むので、それより早いと古い値が見える。
 *
 *   - --check を付けると、redcode/Z80（ref.c）でも同じプログラムを並べて動かし、
 *     1命令ごとに比べて、最初に食い違った所で止まる。
 *
 * 記録などのオプション（--trace など）は、このファイルの main() が受け取り、
 * 残りの引数を tnylpo の main() に渡す。
 */
#define cpu_run tnylpo_cpu_run      /* 元の実行ループ。ここでは使わない */
#include "cpu.c"
#undef cpu_run

#include <ctype.h>
#include <stdint.h>
#include "perfectz80.h"
#include "ref.h"
#include "z80dis.h"

/* ---- 記録の単位 ------------------------------------------------------ */

struct insn {
	unsigned pc;                /* 命令の番地 */
	unsigned next;              /* 実行後の PC（次の命令の番地） */
	uint64_t start;             /* 始まりのクロック（半クロック単位） */
	struct bus bus[MAXBUS];
	int nbus;
	enum { P_FIRST, P_INDEX, P_LAST, P_DONE } prefix;   /* 接頭辞の読み取り状況 */
	char service[48];           /* CP/M の呼び出しなら、その名前 */
};

static void *die;               /* perfectz80 の状態 */
static uint64_t half;           /* 半クロックの数（差し込んだ命令の分は除く） */
static uint64_t insns;          /* 終わった命令の数 */
static int use_die;             /* perfectz80 で動かす */
static struct insn slot[2], *cur, *prev;

/* ---- Z80 に読ませる差し込みの命令列 ---------------------------------- */

static struct {
	int active;
	unsigned base;
	int len;
	unsigned char b[64];
} inj;

static void inj_put(int v) { inj.b[inj.len++] = (unsigned char) v; }
static void inj_word(unsigned v) { inj_put(v & 0xff); inj_put((v >> 8) & 0xff); }

/* ---- 半クロック進める ------------------------------------------------- */

static int was_mr, was_mw, was_ir, was_iw;

static void
bus_event(int kind, unsigned addr, unsigned data) {
	struct bus *b;
	if (inj.active || ! cur || cur->nbus == MAXBUS) return;
	b = cur->bus + cur->nbus++;
	b->kind = kind; b->addr = addr; b->data = data;
	/* M1 で読んだバイトなら、接頭辞が続くかを調べる */
	if (kind == BUS_MR && ! cpu_readM1(die)) {
		if (cur->prefix == P_LAST) cur->prefix = P_DONE;
		else if (data == 0xdd || data == 0xfd) cur->prefix = P_INDEX;
		else if (data == 0xed) cur->prefix = P_LAST;
		else if (data == 0xcb)
			cur->prefix = cur->prefix == P_INDEX ? P_DONE : P_LAST;
		else cur->prefix = P_DONE;
	}
}

static void
tick(void) {
	unsigned addr = 0, off;
	unsigned char saved = 0;
	int over = 0, mr, mw, ir, iw, mreq, iorq, rd, wr;
	/*
	 * perfectz80 は半クロックの中で cpu_memory[] を読む。差し込み中は、
	 * その間だけ該当する1バイトを入れ替える。
	 */
	if (inj.active && ! cpu_readMREQ(die) && ! cpu_readRD(die)) {
		addr = cpu_readAddressBus(die);
		off = (addr - inj.base) & 0xffff;
		if (off < (unsigned) inj.len) {
			over = 1;
			saved = cpu_memory[addr];
			cpu_memory[addr] = inj.b[off];
		}
	}
	cpu_step(die);
	if (over) cpu_memory[addr] = saved;
	half++;
	if (inj.active) return;

	mreq = ! cpu_readMREQ(die); iorq = ! cpu_readIORQ(die);
	rd = ! cpu_readRD(die); wr = ! cpu_readWR(die);
	mr = mreq && rd; mw = mreq && wr; ir = iorq && rd; iw = iorq && wr;
	if ((mr && ! was_mr) || (mw && ! was_mw) || (ir && ! was_ir) ||
	    (iw && ! was_iw)) {
		addr = cpu_readAddressBus(die);
		if (mr && ! was_mr) bus_event(BUS_MR, addr, cpu_memory[addr]);
		if (mw && ! was_mw) bus_event(BUS_MW, addr, cpu_readDataBus(die));
		if (ir && ! was_ir) bus_event(BUS_IR, addr, cpu_io[addr]);
		if (iw && ! was_iw) bus_event(BUS_IW, addr, cpu_readDataBus(die));
	}
	/* 装置はつながっていない: 書いた値が後で読めてしまわないようにする */
	if (was_iw && ! iw) memset(cpu_io, 0xff, sizeof cpu_io);
	was_mr = mr; was_mw = mw; was_ir = ir; was_iw = iw;
}

/* 次の M1 の始まりまで進める。戻り値は M1 の番地 */
static unsigned
to_next_m1(void) {
	while (! cpu_readM1(die)) tick();
	while (cpu_readM1(die)) tick();
	return cpu_readAddressBus(die);
}

/* ---- レジスタを読む --------------------------------------------------- */

static void
read_regs(struct regs *s) {
	s->af = cpu_readA(die) << 8 | cpu_readF(die);
	s->bc = cpu_readB(die) << 8 | cpu_readC(die);
	s->de = cpu_readD(die) << 8 | cpu_readE(die);
	s->hl = cpu_readH(die) << 8 | cpu_readL(die);
	s->af2 = cpu_readA2(die) << 8 | cpu_readF2(die);
	s->bc2 = cpu_readB2(die) << 8 | cpu_readC2(die);
	s->de2 = cpu_readD2(die) << 8 | cpu_readE2(die);
	s->hl2 = cpu_readH2(die) << 8 | cpu_readL2(die);
	s->ix = cpu_readIX(die); s->iy = cpu_readIY(die);
	s->sp = cpu_readSP(die);
	s->wz = cpu_readW(die) << 8 | cpu_readZ(die);
	s->i = cpu_readI(die);
	/* s->r は、M1 の後半に番地の端子に出る値から取る */
}

/* tnylpo の変数に写す（CP/M の処理と、tnylpo のダンプ機能が使う） */
static void
to_tnylpo(const struct regs *s, unsigned pc) {
	reg_a = s->af >> 8;
	flag_s = ! ! (s->af & 0x80); flag_z = ! ! (s->af & 0x40);
	flag_y = ! ! (s->af & 0x20); flag_h = ! ! (s->af & 0x10);
	flag_x = ! ! (s->af & 0x08); flag_p = ! ! (s->af & 0x04);
	flag_n = ! ! (s->af & 0x02); flag_c = s->af & 0x01;
	set_bc(s->bc); set_de(s->de); set_hl(s->hl);
	alt_reg_a = s->af2 >> 8;
	alt_flag_s = ! ! (s->af2 & 0x80); alt_flag_z = ! ! (s->af2 & 0x40);
	alt_flag_y = ! ! (s->af2 & 0x20); alt_flag_h = ! ! (s->af2 & 0x10);
	alt_flag_x = ! ! (s->af2 & 0x08); alt_flag_p = ! ! (s->af2 & 0x04);
	alt_flag_n = ! ! (s->af2 & 0x02); alt_flag_c = s->af2 & 0x01;
	alt_reg_b = s->bc2 >> 8; alt_reg_c = s->bc2 & 0xff;
	alt_reg_d = s->de2 >> 8; alt_reg_e = s->de2 & 0xff;
	alt_reg_h = s->hl2 >> 8; alt_reg_l = s->hl2 & 0xff;
	set_ix(s->ix); set_iy(s->iy);
	reg_sp = s->sp; reg_pc = pc; reg_i = s->i; reg_r = s->r;
}

/* ---- 記録 ------------------------------------------------------------- */

static FILE *trace;
static uint64_t skip_insns, max_insns, traced;
static long start_pc = -1;

static void
row_header(FILE *f) {
	fprintf(f, "#%9s %11s %3s %-4s %-12s %-20s %-2s %-8s %-4s %-4s %-4s %-4s %-4s %-4s "
	    "%-4s %-4s %-4s %-4s %-4s %-2s %-2s %-4s %s\n",
	    "number", "clock", "T", "addr", "bytes", "instruction", "A", "SZ5H3PNC",
	    "BC", "DE", "HL", "IX", "IY", "SP", "PC", "AF'", "BC'", "DE'", "HL'",
	    "I", "R", "WZ", "memory / io");
}

/* 命令 p（number 番目）を、実行後の状態 s とともに1行で書く */
static void
write_row(FILE *f, uint64_t number, const struct insn *p, const struct regs *s,
    unsigned clocks) {
	static const char *const kind[4] = { "r", "w", "in", "out" };
	unsigned char code[16];
	char text[64], bytes[40], flags[9];
	int i, len = 0;
	bytes[0] = '\0';
	if (p->service[0]) {
		snprintf(text, sizeof text, "%s", p->service);
	} else {
		memset(code, 0, sizeof code);
		for (i = 0; i < p->nbus && i < 8 && p->bus[i].kind == BUS_MR; i++)
			code[i] = p->bus[i].data;
		len = z80dis(code, p->pc, text, sizeof text);
		for (i = 0; i < len && i < 8; i++)
			sprintf(bytes + 2 * i, "%02X", code[i]);
	}
	for (i = 0; i < 8; i++)
		flags[i] = (s->af & (0x80 >> i)) ? "SZ5H3PNC"[i] : '-';
	flags[8] = '\0';
	fprintf(f, "%10llu %11llu %3u %04X %-12s %-20s %02X %s %04X %04X %04X "
	    "%04X %04X %04X %04X %04X %04X %04X %04X %02X %02X %04X",
	    (unsigned long long) number, (unsigned long long) (p->start / 2),
	    clocks, p->pc, bytes, text,
	    s->af >> 8, flags, s->bc, s->de, s->hl, s->ix, s->iy, s->sp,
	    p->next, s->af2, s->bc2, s->de2, s->hl2, s->i, s->r, s->wz);
	/* 命令そのものの読み込みは除き、データの読み書きだけを出す */
	for (i = len; i < p->nbus; i++)
		fprintf(f, " %s[%04X]=%02X", kind[p->bus[i].kind],
		    p->bus[i].addr, p->bus[i].data);
	putc('\n', f);
}

/* 終わった命令 p を記録する */
static void
trace_insn(const struct insn *p, const struct regs *s, uint64_t end) {
	insns++;
	if (! trace || insns <= skip_insns) return;
	if (start_pc >= 0) {
		if (p->pc != (unsigned) start_pc) return;
		start_pc = -1;
	}
	write_row(trace, insns, p, s, (unsigned) ((end - p->start) / 2));
	traced++;
	if (max_insns && traced >= max_insns) {
		terminate = 1;
		term_reason = OK_TERM;
	}
}

/* ---- redcode/Z80 と比べる ---------------------------------------------- */

#define HISTORY 8               /* 食い違ったときに見せる、直前の命令の数 */

static int check, mismatch;
static uint64_t checked;
static struct ref_result ref;   /* 相手の、いちばん新しい結果 */
static long memory_diff = -1;
static unsigned memory_die, memory_ref;
static struct {
	struct insn p;
	struct regs s;
	unsigned clocks;
} history[HISTORY];

static int
same_bus(const struct insn *p) {
	int i;
	if (p->nbus != ref.nbus) return 0;
	for (i = 0; i < p->nbus; i++)
		if (p->bus[i].kind != ref.bus[i].kind ||
		    p->bus[i].addr != ref.bus[i].addr ||
		    p->bus[i].data != ref.bus[i].data) return 0;
	return 1;
}

/* trace_insn() の後に呼ぶ */
static void
check_insn(const struct insn *p, const struct regs *s, uint64_t end) {
	unsigned clocks = (unsigned) ((end - p->start) / 2);
	int h = checked % HISTORY;
	/* CP/M の呼び出しなら、相手の分は service() で済んでいる */
	if (! p->service[0]) ref_step(clocks, &ref);
	history[h].p = *p; history[h].s = *s; history[h].clocks = clocks;
	checked++;
	/* struct regs は unsigned だけなので、すき間はない */
	if (memcmp(s, &ref.s, sizeof *s) || clocks != ref.clocks || p->next != ref.pc ||
	    ! same_bus(p)) {
		mismatch = 1;
		terminate = 1;
		term_reason = OK_TERM;
	}
}

/* CP/M の処理の前に、両方のメモリ全体を比べる */
static void
check_memory(void) {
	memory_diff = ref_memory_diff(cpu_memory);
	if (memory_diff < 0) return;
	memory_die = cpu_memory[memory_diff];
	memory_ref = ref_peek(memory_diff);
	mismatch = 1;
	terminate = 1;
	term_reason = OK_TERM;
}

static void
print_bus(const char *who, const struct bus *b, int n) {
	static const char *const kind[4] = { "r", "w", "in", "out" };
	fprintf(stderr, "  %s:", who);
	for (; n > 0; n--, b++)
		fprintf(stderr, " %s[%04X]=%02X", kind[b->kind], b->addr, b->data);
	putc('\n', stderr);
}

static void
differ(const char *name, unsigned die_value, unsigned ref_value, int width) {
	if (die_value == ref_value) return;
	fprintf(stderr, "  %-6s perfectz80=%0*X  redcode/Z80=%0*X\n", name,
	    width, die_value, width, ref_value);
}

/* 最初に食い違った命令と、違った所を表示する */
static void
report_mismatch(void) {
	uint64_t first = checked > HISTORY ? checked - HISTORY : 0, n;
	int h = (checked - 1) % HISTORY, i;
	const struct regs *a = &history[h].s, *b = &ref.s;
	char fa[9], fb[9];
	fprintf(stderr, "\n");
	if (memory_diff >= 0) {
		fprintf(stderr, "tnylpo-pz80: %llu 命令目の後、CP/M の呼び出しの前に"
		    "メモリが食い違っていました\n  [%04lX] perfectz80=%02X  redcode/Z80=%02X\n",
		    (unsigned long long) checked, (unsigned long) memory_diff,
		    memory_die, memory_ref);
	} else {
		fprintf(stderr, "tnylpo-pz80: %llu 命令目で食い違いました\n",
		    (unsigned long long) checked);
		if (a->af != b->af) {
			for (i = 0; i < 8; i++) {
				fa[i] = (a->af & (0x80 >> i)) ? "SZ5H3PNC"[i] : '-';
				fb[i] = (b->af & (0x80 >> i)) ? "SZ5H3PNC"[i] : '-';
			}
			fa[8] = fb[8] = '\0';
			differ("A", a->af >> 8, b->af >> 8, 2);
			if ((a->af ^ b->af) & 0xff)
				fprintf(stderr, "  %-6s perfectz80=%s  redcode/Z80=%s\n",
				    "flags", fa, fb);
		}
		differ("BC", a->bc, b->bc, 4); differ("DE", a->de, b->de, 4);
		differ("HL", a->hl, b->hl, 4); differ("IX", a->ix, b->ix, 4);
		differ("IY", a->iy, b->iy, 4); differ("SP", a->sp, b->sp, 4);
		differ("AF'", a->af2, b->af2, 4); differ("BC'", a->bc2, b->bc2, 4);
		differ("DE'", a->de2, b->de2, 4); differ("HL'", a->hl2, b->hl2, 4);
		differ("I", a->i, b->i, 2); differ("R", a->r, b->r, 2);
		differ("WZ", a->wz, b->wz, 4);
		differ("PC", history[h].p.next, ref.pc, 4);
		if (history[h].clocks != ref.clocks)
			fprintf(stderr, "  %-6s perfectz80=%u  redcode/Z80=%u\n", "T",
			    history[h].clocks, ref.clocks);
		if (! same_bus(&history[h].p)) {
			fprintf(stderr, "  読み書き（命令の読み込みを含む）\n");
			print_bus("perfectz80 ", history[h].p.bus, history[h].p.nbus);
			print_bus("redcode/Z80", ref.bus, ref.nbus);
		}
	}
	fprintf(stderr, "\n直前の命令（perfectz80 の状態。最後の行が %llu 命令目）\n",
	    (unsigned long long) checked);
	row_header(stderr);
	for (n = first; n < checked; n++) {
		i = n % HISTORY;
		write_row(stderr, n + 1, &history[i].p, &history[i].s, history[i].clocks);
	}
}

/* 画面を元に戻した後に見せたいので、プログラムの最後に呼ばれるようにする */
static void
report_check(void) {
	if (mismatch) {
		report_mismatch();
		fflush(NULL);
		_exit(3);               /* 食い違いを、ほかのエラーと区別する */
	}
	if (checked)
		fprintf(stderr, "\ntnylpo-pz80: %llu 命令を redcode/Z80 と比べ、"
		    "食い違いはありませんでした\n", (unsigned long long) checked);
}

/* ---- 起動: リセット後、レジスタを tnylpo の初期値にする --------------- */

static void
boot(void) {
	unsigned target = reg_pc, data;
	int fix;
	memset(&inj, 0, sizeof inj);
	inj.active = 1;                     /* 0番地から差し込む */
	inj_put(0x31); fix = inj.len; inj_word(0);   /* LD SP,data */
	inj_put(0xf1); inj_put(0x08); inj_put(0xf1); /* POP AF; EX AF,AF'; POP AF */
	inj_put(0xed); inj_put(0x47);                /* LD I,A */
	inj_put(0x01); inj_word(0);                  /* LD BC,0 ... */
	inj_put(0x11); inj_word(0);
	inj_put(0x21); inj_word(0);
	inj_put(0xd9);                               /* EXX */
	inj_put(0x01); inj_word(get_bc());
	inj_put(0x11); inj_word(get_de());
	inj_put(0x21); inj_word(get_hl());
	inj_put(0xdd); inj_put(0x21); inj_word(0);   /* LD IX,0; LD IY,0 */
	inj_put(0xfd); inj_put(0x21); inj_word(0);
	inj_put(0x3e); inj_put(0x7d);                /* R: 最初の命令で 0 になる値 */
	inj_put(0xed); inj_put(0x4f);                /* LD R,A */
	inj_put(0x3e); inj_put(reg_a);
	inj_put(0x31); inj_word(reg_sp);
	inj_put(0xc3); inj_word(target);             /* JP target */
	data = inj.len;
	inj_word(0); inj_word(0);
	inj.b[fix] = data & 0xff; inj.b[fix + 1] = data >> 8;
	while (to_next_m1() != target) ;
	inj.active = 0;
	half = 0;
}

/* ---- CP/M の呼び出し --------------------------------------------------- */

static void
service_name(char *s, size_t size, int magic) {
	static const char *const bios[] = { "BOOT", "WBOOT", "CONST", "CONIN",
	    "CONOUT", "LIST", "PUNCH", "READER", "HOME", "SELDSK", "SETTRK",
	    "SETSEC", "SETDMA", "READ", "WRITE", "LISTST", "SECTRAN", "DELAY" };
	if (magic == 0) snprintf(s, size, "<BDOS %d>", reg_c);
	else snprintf(s, size, "<BIOS %s>", bios[magic - 1]);
}

/* M1 の T4 で呼ぶ。1バイト目 (LD A,n) はもう Z80 に渡してある */
static void
service(unsigned pc, unsigned r) {
	int magic = pc - MAGIC_ADDRESS;
	service_name(cur->service, sizeof cur->service, magic);
	if (trace) fflush(trace);
	if (check) {
		check_memory();
		if (terminate) return;
	}
	os_call(magic);
	if (terminate) return;
	if (check)
		ref_service(reg_a, get_bc(), get_de(), get_hl(), cpu_memory, &ref);
	/* この後の M1 は LD R,A(2)、LD A、LD BC、LD DE、LD HL、RET。
	   元の RET 1個と同じだけ R が進んで見えるように引いておく */
	inj_put((r & 0x80) | ((r + 1 - 5) & 0x7f));
	inj_put(0xed); inj_put(0x4f);                /* LD R,A */
	inj_put(0x3e); inj_put(reg_a);
	inj_put(0x01); inj_word(get_bc());
	inj_put(0x11); inj_word(get_de());
	inj_put(0x21); inj_word(get_hl());
	inj_put(0xc9);                               /* RET: 戻り先は本物のスタック */
}

/* ---- 実行ループ（redcode/Z80 だけで動かすとき） ------------------------- */

#define REF_POLL_EVERY 50000    /* 速いので、端末の入力を見る間隔も広げる */

static void
run_ref(void) {
	static struct insn p;
	struct regs s, first;
	unsigned pc = reg_pc;
	int magic, poll = 0;
	memset(&first, 0, sizeof first);        /* perfectz80 の boot() と同じ始まり */
	first.af = reg_a << 8;
	first.bc = get_bc(); first.de = get_de(); first.hl = get_hl();
	first.sp = reg_sp; first.wz = pc;
	ref_init(&first, pc, memory);
	memory = ref_memory();
	s = first;
	while (! terminate) {
		if (dump) { dump = 0; to_tnylpo(&s, pc); dump_machine("signal"); }
		p.pc = current_instruction = pc;
		p.start = half;
		p.nbus = 0;
		p.service[0] = '\0';
		if (pc >= MAGIC_ADDRESS) {
			magic = pc - MAGIC_ADDRESS;
			to_tnylpo(&s, pc);
			service_name(p.service, sizeof p.service, magic);
			if (trace) fflush(trace);
			os_call(magic);
			if (terminate) {
				p.next = pc;
				trace_insn(&p, &s, half);
				break;
			}
			ref_service(reg_a, get_bc(), get_de(), get_hl(), memory, &ref);
		} else if (memory[pc] == 0x76) {
			p.bus[0].kind = BUS_MR; p.bus[0].addr = pc; p.bus[0].data = 0x76;
			p.nbus = 1;
			half += 8;
			p.next = (pc + 1) & 0xffff;
			trace_insn(&p, &s, half);
			to_tnylpo(&s, pc);
			inst_halt();
			break;
		} else {
			ref_step(0, &ref);
		}
		s = ref.s;
		pc = p.next = ref.pc;
		half += ref.clocks * 2;
		if (trace) {
			memcpy(p.bus, ref.bus, ref.nbus * sizeof ref.bus[0]);
			p.nbus = ref.nbus;
			trace_insn(&p, &s, half);
		} else {
			insns++;
		}
		if (++poll >= REF_POLL_EVERY) { poll = 0; console_poll(); }
	}
}

/* ---- 実行ループ（perfectz80） ------------------------------------------- */

#define POLL_EVERY 500          /* 端末の入力を見る間隔（命令数） */

static void
run(void) {
	unsigned pc = reg_pc, r;
	int i, magic, poll = 0;
	uint64_t begin;
	struct regs s;
	struct insn *t;
	memset(slot, 0, sizeof slot);
	prev = NULL; cur = NULL;
	was_mr = was_mw = was_ir = was_iw = 0;
	boot();
	while (! terminate) {
		if (dump) { dump = 0; dump_machine("signal"); }
		/* ここは命令の先頭の M1 が始まった瞬間 */
		begin = half;
		t = cur ? cur : slot;
		prev = cur ? t : NULL;
		cur = t == slot ? slot + 1 : slot;
		memset(cur, 0, sizeof *cur);
		cur->pc = current_instruction = pc;
		cur->start = begin;
		magic = pc >= MAGIC_ADDRESS;
		if (magic) {
			memset(&inj, 0, sizeof inj);
			inj.active = 1; inj.base = pc;
			inj_put(0x3e);
		}
		/* T4 まで進めると、前の命令の結果がそろう */
		for (i = 0; i < 4; i++) tick();
		r = cpu_readAddressBus(die) & 0xff;     /* リフレッシュ番地の下位 */
		for (; i < 7; i++) tick();
		read_regs(&s);
		s.r = r;
		to_tnylpo(&s, pc);
		if (prev) {
			prev->next = pc;
			trace_insn(prev, &s, begin);
			if (check) check_insn(prev, &s, begin);
			if (terminate) break;
		} else if (check) {
			ref_init(&s, pc, cpu_memory);
		}
		if (magic) {
			service(pc, r);
			if (mismatch) break;
			if (terminate) {
				/* プログラムの終わり。最後の1行を書く */
				half = begin;
				cur->next = pc;
				trace_insn(cur, &s, begin);
				break;
			}
			for (i = 0; i < 7; i++) to_next_m1();   /* 差し込みの RET まで */
			while (! cpu_readM1(die)) tick();        /* RET の命令を読み終える */
			inj.active = 0;
			while (cpu_readM1(die)) tick();
			pc = cpu_readAddressBus(die);
			half = begin + 20;                       /* RET 1個分の 10 クロック */
		} else {
			pc = to_next_m1();
			while (cur->prefix != P_DONE) pc = to_next_m1();
			if (cur->nbus && cur->bus[0].data == 0x76) {
				cur->next = pc;
				trace_insn(cur, &s, half);
				inst_halt();
				break;
			}
		}
		if (++poll >= POLL_EVERY) { poll = 0; console_poll(); }
	}
}

void
cpu_run(void) {
	unsigned char *original = memory;
	struct sigaction sa;
	if (trace) {
		fprintf(trace, "# addr はその命令の番地、A から WZ は実行した後の値\n");
		row_header(trace);
	}
	if (use_die) {
		/* tnylpo のメモリを perfectz80 に移し、以後は両方が同じものを見る */
		memcpy(cpu_memory, original, MEMORY_SIZE);
		memory = cpu_memory;
		die = cpu_initAndResetChip();
	}
	/* 終了の合図の扱いは、tnylpo の cpu_run() から写した（LICENSES/tnylpo.txt） */
	if (setjmp(signal_jmp)) {
		if (! terminate) {
			terminate = 1;
			term_reason = ERR_SIGNAL;
		}
	} else {
		sa.sa_handler = handler;
		sigemptyset(&sa.sa_mask);
		sigaddset(&sa.sa_mask, SIGTERM);
		sigaddset(&sa.sa_mask, SIGQUIT);
		sigaddset(&sa.sa_mask, SIGINT);
		sa.sa_flags = 0;
		sigaction(SIGTERM, &sa, NULL);
		sigaction(SIGQUIT, &sa, NULL);
		sigaction(SIGINT, &sa, NULL);
		if (conf_dump & DUMP_SIGNAL) {
			sigemptyset(&sa.sa_mask);
			sigaction(SIGUSR1, &sa, NULL);
		}
		if (use_die) run(); else run_ref();
	}
	if (use_die) {
		cpu_destroyChip(die);
	} else {
		/* 途中で止められても、tnylpo のダンプ機能が今の状態を見られるように */
		ref_state(&ref);
		if (term_reason == ERR_SIGNAL) to_tnylpo(&ref.s, ref.pc);
	}
	memcpy(original, memory, MEMORY_SIZE);
	memory = original;
	if (trace) {
		if (fclose(trace)) perr("cannot close trace file: %s", strerror(errno));
		trace = NULL;
	}
	if (log_level > LL_ERRORS)
		plog("%s: %llu instructions, %llu clocks",
		    use_die ? "perfectz80" : "redcode/Z80",
		    (unsigned long long) insns, (unsigned long long) (half / 2));
}

/* ---- コマンドライン ------------------------------------------------------ */

int tnylpo_main(int argc, char **argv);     /* tnylpo の main()。Makefile で改名 */

static const char trace_help[] =
"tnylpo-pz80: 追加のオプション（コマンドの前に書く）\n"
"  --cpu <name>     動かす CPU。redcode（既定、速い）か perfectz80（回路データ）\n"
"  --trace <file>   1命令ごとの状態をファイルに記録する\n"
"  --skip <n>       最初の n 命令は記録しない\n"
"  --from <addr>    この番地（16進）に初めて来たときから記録する\n"
"  --count <n>      n 命令を記録したら実行を終える\n"
"  --check          両方を並べて動かし、最初の食い違いで止まる\n"
"例: tnylpo-pz80 --check -b hello\n"
"    tnylpo-pz80 --trace hello.log --from 010A --count 20 -b hello\n";

static int
number(const char *name, const char *s, int base, uint64_t max, uint64_t *out) {
	char *end;
	unsigned long long v;
	int ok = base == 16 ? isxdigit((unsigned char) *s) : isdigit((unsigned char) *s);
	errno = 0;
	v = strtoull(s, &end, base);
	if (! ok || *end || errno || v > max) {
		fprintf(stderr, "tnylpo-pz80: --%s の値が正しくありません: %s\n", name, s);
		return -1;
	}
	*out = v;
	return 0;
}

static void
warn_empty(void) {
	if (! traced)
		fprintf(stderr, "\ntnylpo-pz80: 記録が空です。--from は命令の先頭の番地か、"
		    "--skip が大きすぎないかを確かめてください\n");
}

int
main(int argc, char **argv) {
	static const char *const names[] = { "trace", "skip", "from", "count", "cpu" };
	const char *file = NULL, *value, *s, *p;
	char **rest = malloc((argc + 2) * sizeof *rest);
	int i, k, n = 0, limits = 0;
	uint64_t v = 0;
	if (! rest) return EXIT_FAILURE;
	rest[n++] = argv[0];
	for (i = 1; i < argc; i++) {
		s = argv[i];
		/* コマンドの名前か "--" まで来たら、残りはすべて CP/M の側に渡す */
		if (s[0] != '-' || ! s[1] || ! strcmp(s, "--")) break;
		if (s[1] != '-') {
			/* tnylpo のオプション。値が次の引数にあれば一緒に写す */
			rest[n++] = argv[i];
			p = s + 1;
			while (*p && ! strchr("cdeflmotvyz", *p)) p++;
			if (*p && ! p[1] && i + 1 < argc) rest[n++] = argv[++i];
			continue;
		}
		if (! strcmp(s, "--check")) { check = 1; continue; }
		for (k = 0; k < 5; k++) {
			size_t l = strlen(names[k]);
			if (! strncmp(s + 2, names[k], l) && (! s[2 + l] || s[2 + l] == '='))
				break;
		}
		if (k == 5) {
			if (strcmp(s, "--help")) {
				fprintf(stderr, "tnylpo-pz80: 知らないオプションです: %s\n%s",
				    s, trace_help);
				return EXIT_FAILURE;
			}
			fputs(trace_help, stdout);
			printf("tnylpo のオプションは -h で表示します\n");
			return EXIT_SUCCESS;
		}
		value = strchr(s, '=');
		if (value) value++;
		else if (i + 1 < argc) value = argv[++i];
		if (! value || ! *value) {
			fprintf(stderr, "tnylpo-pz80: --%s には値が必要です\n", names[k]);
			return EXIT_FAILURE;
		}
		if (k == 0) { file = value; continue; }
		if (k == 4) {
			if (! strcmp(value, "perfectz80")) use_die = 1;
			else if (! strcmp(value, "redcode")) use_die = 0;
			else {
				fprintf(stderr, "tnylpo-pz80: --cpu は redcode か perfectz80 です: %s\n",
				    value);
				return EXIT_FAILURE;
			}
			continue;
		}
		limits = 1;
		if (number(names[k], value, k == 2 ? 16 : 10,
		    k == 2 ? 0xffff : UINT64_MAX, &v)) return EXIT_FAILURE;
		if (k == 1) skip_insns = v;
		else if (k == 2) start_pc = (long) v;
		else if (v) max_insns = v;
		else {
			fprintf(stderr, "tnylpo-pz80: --count は1以上にしてください\n");
			return EXIT_FAILURE;
		}
	}
	if (check) use_die = 1;         /* 比べるときは、いつも両方を動かす */
	if (limits && ! file) {
		fprintf(stderr, "tnylpo-pz80: --skip、--from、--count は --trace と一緒に使います\n");
		return EXIT_FAILURE;
	}
	/* glibc の getopt() はコマンドより後ろの "-x" もオプションとして読むので、
	 * コマンドの前に "--" を入れて、ヘルプの書式どおりに止める */
	if (i < argc && strcmp(argv[i], "--")) rest[n++] = "--";
	while (i < argc) rest[n++] = argv[i++];
	rest[n] = NULL;
	if (file) {
		trace = fopen(file, "w");
		if (! trace) {
			fprintf(stderr, "tnylpo-pz80: 記録ファイルを作れません: %s: %s\n",
			    file, strerror(errno));
			return EXIT_FAILURE;
		}
	}
	if (check) atexit(report_check);
	if (limits) atexit(warn_empty);
	return tnylpo_main(n, rest);
}
