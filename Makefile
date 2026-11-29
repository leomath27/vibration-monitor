# Top-level build.
#   make deps      fetch pinned FreeRTOS / CMSIS / Unity into third_party/
#   make test      build and run the host unit tests (no hardware needed)
#   make sim       build the software-in-the-loop simulator
#   make firmware  cross-compile for the NUCLEO-F446RE (needs arm-none-eabi-gcc)
#   make flash     flash with st-flash (or drag build/fw/vibmon.bin onto the NUCLEO drive)
#   make all       deps + test + sim + firmware

TP      := third_party
CORE    := firmware/core
BUILD   := build
UNITY   := $(TP)/Unity/src

HOST_CC     ?= cc
HOST_CFLAGS := -std=c11 -O2 -g -Wall -Wextra -Werror -Wshadow -Wconversion -Wno-sign-conversion \
               -I$(CORE) -Itests/fakes -I$(UNITY) -D_POSIX_C_SOURCE=199309L
SAN         ?= -fsanitize=address,undefined -fno-omit-frame-pointer

CORE_SRC := $(wildcard $(CORE)/*.c)
FAKE_SRC := tests/fakes/fake_adxl345.c
TESTS    := adxl345 dsp protocol vibmon
TEST_BINS := $(addprefix $(BUILD)/test_,$(TESTS))

.PHONY: all deps test sim firmware flash clean

all: deps test sim firmware

deps:
	./scripts/fetch_deps.sh

$(BUILD)/test_%: tests/test_%.c $(CORE_SRC) $(FAKE_SRC) $(UNITY)/unity.c | $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) $(SAN) -Wno-conversion -Wno-double-promotion $^ -o $@ -lm

test: $(TEST_BINS)
	@set -e; for t in $(TEST_BINS); do echo "== $$t"; ./$$t; done

sim: $(BUILD)/sim
$(BUILD)/sim: sim/sim_main.c $(CORE_SRC) $(FAKE_SRC) | $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) $^ -o $@ -lm

firmware:
	$(MAKE) -f firmware/port/stm32f446/fw.mk

flash: firmware
	st-flash --reset write $(BUILD)/fw/vibmon.bin 0x08000000

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)
