/* z80dis.h - 小さなZ80逆アセンブラ
 * b[] の先頭の1命令を out に書き、命令の長さ（バイト数）を返す。
 * 命令コードを x/y/z/p/q に分けて規則で解く方式（z80.info/decoding.htm と同じ考え方）。
 */
#ifndef Z80DIS_H
#define Z80DIS_H
int z80dis(const unsigned char *b, unsigned pc, char *out, unsigned long outsize);
#endif
