#!/bin/sh
# 外部のソースを公開元から third_party/ に取得する。版は下で固定している。
# Makefile から自動で呼ばれる。
set -e
cd "$(dirname "$0")/.."

fetch() {   # fetch <名前> <URL> <コミット>
	dir=third_party/$1
	[ -d "$dir/.git" ] || git clone -q --filter=blob:none --no-checkout "$2" "$dir"
	if ! git -C "$dir" checkout -q "$3" 2>/dev/null; then
		git -C "$dir" fetch -q origin
		git -C "$dir" checkout -q "$3"
	fi
	echo "取得しました: $1 ($3)"
}

mkdir -p third_party
fetch tnylpo https://gitlab.com/gbrein/tnylpo.git    6bf010643c13a9adbcd61d02a7ba9e93f438234e
fetch v6502r https://github.com/floooh/v6502r.git    1bfa22d64a861f330bc4318755cfd91cb78c0c59
fetch z80    https://github.com/redcode/Z80.git      807a0a812319db2d61f438833f1f002383961dc7
fetch zeta   https://github.com/redcode/Zeta.git     009b6494bd9e057ddd584e1e30f3b0dd885d27ec
