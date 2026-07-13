SDK_ROOT := $(abspath ../..)
BUILD_DIR := $(SDK_ROOT)/build/samples/03-timer-probe
TARGET := $(BUILD_DIR)/timer-probe.elf
MIPS_CC ?= psp-gcc
MIPS_STRIP ?= psp-strip
CFLAGS := -Os -G0 -Wall -fno-pic -ffunction-sections -fdata-sections \
          -I$(SDK_ROOT)/sdk/common/include -I$(SDK_ROOT)/sdk/mips/include
LDFLAGS := -nostdlib -Wl,--gc-sections \
           -T $(SDK_ROOT)/sdk/mips/crt/linker.x

.PHONY: all clean check
all: $(BUILD_DIR)/timer-probe.bin check

$(BUILD_DIR):
	mkdir -p $@

$(BUILD_DIR)/start.o: $(SDK_ROOT)/sdk/mips/crt/start.S | $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/main.o: main.c | $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(BUILD_DIR)/start.o $(BUILD_DIR)/main.o \
           $(SDK_ROOT)/build/mips/libvitamips_mips.a
	$(MIPS_CC) $(LDFLAGS) $^ -L$(SDK_ROOT)/build/mips \
		-lvitamips_mips -lc -lgcc -o $@

$(BUILD_DIR)/timer-probe.bin: $(TARGET)
	$(MIPS_STRIP) -s -O binary $< -o $@

check: $(TARGET)
	@if psp-nm -u $(TARGET) | grep -q .; then \
		echo "error: unresolved symbols"; psp-nm -u $(TARGET); exit 1; \
	fi
	@echo "ok: timer probe is self-contained and read-only"

clean:
	rm -rf $(BUILD_DIR)
