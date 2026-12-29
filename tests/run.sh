#!/bin/sh
# make test から呼ばれる。1分ほどかかる。
cd "$(dirname "$0")/.." || exit 1
if [ "$(id -u)" = 0 ]; then
	echo "tnylpo は root では動きません。普通のユーザーで実行してください" >&2
	exit 1
fi
top=$(pwd)
bin=$top/tnylpo-pz80
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
cp examples/hello.com tests/args.com "$tmp" || exit 1
cd "$tmp" || exit 1
failed=0

ok() {      # ok <説明> <コマンド...>
	name=$1; shift
	if "$@" >out.txt 2>&1 </dev/null; then
		echo "ok    $name"
	else
		echo "FAIL  $name"
		sed 's/^/      /' out.txt
		failed=1
	fi
}

same_trace() {      # hello の記録が、保存してあるものと同じか
	"$bin" --cpu "$1" --trace hello.log -b hello && cmp hello.log "$top/examples/hello.log"
}

args_are() {        # args_are <表示されるはずの引数> <tnylpo-pz80 の引数...>
	want=$1; shift
	got=$("$bin" "$@") && echo "表示: [$got]" && [ "$got" = "$want" ]
}

rejects() {         # 間違った指定なら、エラーで終わるか
	! "$bin" "$@"
}

random_program() {  # いろいろな命令を、両方の CPU で比べる
	"${PYTHON:-python3}" "$top/tests/gen_random.py" "$1" random.com &&
	    "$bin" --check -b random
}

ok "hello の記録（redcode/Z80）" same_trace redcode
ok "hello の記録（perfectz80）" same_trace perfectz80
ok "hello を両方で比べる" "$bin" --check -b hello
ok "コマンドより後ろは .COM の引数になる" args_are " FOO -B --TRACE" -b args foo -b --trace
ok "値のない --trace はエラー" rejects -b --trace
ok "知らないオプションはエラー" rejects --unknown -b hello
ok "いろいろな命令を両方で比べる（1/2）" random_program 2
ok "いろいろな命令を両方で比べる（2/2）" random_program 3
[ $failed = 0 ] && echo "すべて合格しました"
exit $failed
