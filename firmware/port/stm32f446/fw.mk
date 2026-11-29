# Cross build for the NUCLEO-F446RE. Invoked from the top-level Makefile.
PORT  := firmware/port/stm32f446
CORE  := firmware/core
RTOS  := third_party/FreeRTOS-Kernel
OUT   := build/fw
CROSS ?= arm-none-eabi-

CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

CPU    := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
CFLAGS := $(CPU) -std=c11 -O2 -g3 -Wall -Wextra -Werror -Wno-unused-parameter \
          -ffunction-sections -fdata-sections -DSTM32F446xx \
          -I$(PORT) -I$(CORE) -I$(RTOS)/include -I$(RTOS)/portable/GCC/ARM_CM4F \
          -Ithird_party/cmsis_device_f4/Include -Ithird_party/CMSIS_5/CMSIS/Core/Include
LDFLAGS := $(CPU) -T$(PORT)/STM32F446RE.ld -Wl,--gc-sections -Wl,-Map=$(OUT)/vibmon.map \
           --specs=nano.specs -Wl,--print-memory-usage

SRC := $(wildcard $(PORT)/*.c) $(wildcard $(CORE)/*.c) \
       $(RTOS)/tasks.c $(RTOS)/queue.c $(RTOS)/list.c \
       $(RTOS)/portable/GCC/ARM_CM4F/port.c $(RTOS)/portable/MemMang/heap_4.c
OBJ := $(patsubst %.c,$(OUT)/%.o,$(SRC))

all: $(OUT)/vibmon.bin
	@$(SIZE) $(OUT)/vibmon.elf

$(OUT)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/vibmon.elf: $(OBJ)
	$(CC) $(LDFLAGS) $^ -o $@ -lm

$(OUT)/vibmon.bin: $(OUT)/vibmon.elf
	$(OBJCOPY) -O binary $< $@
