SDK_ROOT ?= $(abspath ../..)
COMMON_INCLUDE := $(SDK_ROOT)/sdk/common/include
MIPS_INCLUDE := $(SDK_ROOT)/sdk/mips/include
BUILD_DIR := $(SDK_ROOT)/build/mips
TARGET := $(BUILD_DIR)/libvitamips_mips.a
OBJS := $(BUILD_DIR)/runtime.o $(BUILD_DIR)/interrupt.o \
        $(BUILD_DIR)/crt0.o $(BUILD_DIR)/libcglue.o $(BUILD_DIR)/time.o \
        $(BUILD_DIR)/timer.o

MIPS_CC ?= psp-gcc
MIPS_AR ?= psp-ar
CFLAGS := -Os -G0 -Wall -Wextra -fno-pic -ffreestanding \
          -I$(COMMON_INCLUDE) -I$(MIPS_INCLUDE)
ASFLAGS := $(CFLAGS)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS)
	$(MIPS_AR) rcs $@ $^

$(BUILD_DIR)/runtime.o: src/runtime.c include/vitamips/mips/runtime.h \
                        $(COMMON_INCLUDE)/vitamips/rpc.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/interrupt.o: src/interrupt.S
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/crt0.o: crt/crt0.c include/vitamips/mips/runtime.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/libcglue.o: src/libcglue.c include/vitamips/mips/runtime.h \
                        $(COMMON_INCLUDE)/vitamips/log.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/time.o: src/time.c include/vitamips/mips/time.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/timer.o: src/timer.c include/vitamips/mips/timer.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD_DIR)
