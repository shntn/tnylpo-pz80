# 外部のソース

次のソースは、このリポジトリには含まれていません。`scripts/fetch.sh` が公開元から `third_party/` に取得します。どれも変更せずに使っています。

| 名前 | 使っている部分 | 利用条件 |
|---|---|---|
| [tnylpo](https://gitlab.com/gbrein/tnylpo/) | CP/M の処理 | 3条項 BSD。Copyright (c) 2019 Georg Brein |
| [redcode/Z80](https://github.com/redcode/Z80) | 速い CPU | LGPL v3 以降。Copyright (C) 1999-2026 Manuel Sainz de Baranda y Goñi |
| [redcode/Zeta](https://github.com/redcode/Zeta) | redcode/Z80 が使うヘッダー | LGPL v3（各ファイルの記載による） |
| [v6502r](https://github.com/floooh/v6502r) の `ext/perfect6502/netlist_sim.c` | 回路のシミュレータ | MIT。Copyright (c) 2010, 2014 Michael Steil, Brian Silverman, Barry Silverman |
| 同じく `perfectz80.c`、`netlist_z80.h` など | Z80 の回路データ | **はっきり書かれていない** |

- `src/cpu_pz80.c` には、終了の合図（シグナル）を扱う部分など、tnylpo の `cpu.c` から写した所があります。そのため、tnylpo の利用条件の全文を [LICENSES/tnylpo.txt](LICENSES/tnylpo.txt) に入れてあります。
- 作った実行ファイルには、上のすべてが含まれます。Z80 の回路データの利用条件が分からないので、実行ファイルは配布しないでください。
