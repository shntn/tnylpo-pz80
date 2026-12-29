/* ref.h - redcode/Z80 を1命令ずつ動かす部分と、perfectz80 と共通の型 */
#ifndef REF_H
#define REF_H

struct regs {
	unsigned af, bc, de, hl, af2, bc2, de2, hl2, ix, iy, sp, wz, i, r;
};

enum { BUS_MR, BUS_MW, BUS_IR, BUS_IW };
struct bus { int kind; unsigned addr, data; };
#define MAXBUS 24

/* 1命令を実行した後の状態。pc は次に実行する番地 */
struct ref_result {
	struct regs s;
	unsigned pc, clocks;
	struct bus bus[MAXBUS];
	int nbus;
};

/* redcode/Z80 は自分用のメモリとレジスタを持つ。最初にだけ、始まりの状態を写す */
void ref_init(const struct regs *s, unsigned pc, const unsigned char *mem);

/* 1命令進める。DD や FD が続く命令は、回路と同じく全体で1命令と数える。
 * clocks は、比べるときに回路のほうでかかったクロック数（単独なら 0） */
void ref_step(unsigned clocks, struct ref_result *out);

/* CP/M の呼び出し。A、BC、DE、HL とメモリは、tnylpo が決めた値を受け取る */
void ref_service(unsigned a, unsigned bc, unsigned de, unsigned hl,
    const unsigned char *mem, struct ref_result *out);

/* redcode/Z80 のメモリそのもの（単独で動かすとき、CP/M の側と共有する） */
unsigned char *ref_memory(void);

/* 今のレジスタと番地だけを取り出す */
void ref_state(struct ref_result *out);

/* メモリが一致するか。違えば最初の番地、同じなら -1 */
long ref_memory_diff(const unsigned char *mem);
unsigned ref_peek(unsigned addr);

#endif
