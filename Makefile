# tnylpo-pz80
#   make            外部のソースを取得して作る
#   make test       テストを実行する（root では動かない）
#   make clean      作ったものを消す
#   make distclean  取得した外部のソースも消す

CC     ?= cc
OPT    ?= -O3 -march=native
PYTHON ?= python3

BIN    := tnylpo-pz80
BUILD  := build
TP     := third_party
TNYLPO := $(TP)/tnylpo
PZ80   := $(TP)/v6502r/ext/perfect6502
FETCHED := $(TP)/.fetched

ifeq ($(shell uname -s),Darwin)
DEFS := -D_XOPEN_SOURCE_EXTENDED -D_DARWIN_C_SOURCE -DUSE_CURSES
LIBS := -lcurses
else
DEFS := -D_XOPEN_SOURCE=700 -D_XOPEN_SOURCE_EXTENDED -D_FILE_OFFSET_BITS=64 \
	-I/usr/include/ncursesw
LIBS := -lncursesw
endif

# redcode/Z80 は、フラグの隠れた動作（Q）なども再現する設定にする
Z80FLAGS := -I$(TP)/z80/API -I$(TP)/zeta/API -DZ80_STATIC -DZ80_WITH_EXECUTE \
	-DZ80_WITH_Q -DZ80_WITH_PARITY_COMPUTATION -DZ80_WITH_SPECIAL_RESET \
	-DZ80_WITH_FULL_IM0 -DZ80_WITH_UNOFFICIAL_RETI

C99 := $(CC) $(OPT) -std=c99 -Wall $(CFLAGS) -MMD -MP

# tnylpo の cpu.c は、cpu_pz80.c が #include で取り込む
TNYLPO_OBJS := $(patsubst %,$(BUILD)/tnylpo_%.o,main os chario screen readconf util)
OBJS := $(BUILD)/cpu_pz80.o $(BUILD)/ref.o $(BUILD)/z80dis.o $(TNYLPO_OBJS) \
	$(BUILD)/netlist_sim.o $(BUILD)/perfectz80.o $(BUILD)/z80.o

.PHONY: all test clean distclean
all: $(BIN)

$(BIN): $(OBJS)
	$(CC) $(OPT) $(LDFLAGS) -o $@ $(OBJS) $(LIBS)

$(FETCHED): scripts/fetch.sh
	sh scripts/fetch.sh
	@touch $@

$(OBJS): $(FETCHED) Makefile | $(BUILD)

$(BUILD):
	mkdir -p $@

$(BUILD)/cpu_pz80.o: src/cpu_pz80.c
	$(C99) $(DEFS) -Isrc -I$(TNYLPO) -I$(PZ80) -c $< -o $@

$(BUILD)/ref.o: src/ref.c
	$(C99) $(Z80FLAGS) -c $< -o $@

$(BUILD)/z80dis.o: src/z80dis.c
	$(C99) -c $< -o $@

# tnylpo の main() は名前を変えて、cpu_pz80.c の main() から呼ぶ
$(BUILD)/tnylpo_main.o: DEFS += -Dmain=tnylpo_main
$(TNYLPO_OBJS): $(BUILD)/tnylpo_%.o:
	$(C99) $(DEFS) -I$(TNYLPO) -c $(TNYLPO)/$*.c -o $@

# 次の3つは外部のソースなので、警告を消す
$(BUILD)/netlist_sim.o $(BUILD)/perfectz80.o: $(BUILD)/%.o:
	$(CC) $(OPT) $(CFLAGS) -w -I$(PZ80) -c $(PZ80)/$*.c -o $@

$(BUILD)/z80.o:
	$(CC) $(OPT) $(CFLAGS) -w $(Z80FLAGS) -c $(TP)/z80/sources/Z80.c -o $@

test: $(BIN)
	PYTHON=$(PYTHON) sh tests/run.sh

clean:
	rm -rf $(BUILD) $(BIN)

distclean: clean
	rm -rf $(TP)

-include $(OBJS:.o=.d)
