SDK_ROOT := $(abspath ../..)
BUILD_DIR := $(SDK_ROOT)/build/samples/04-pspsdk-template
TARGET := $(BUILD_DIR)/pspsdk-template.elf
MIPS_CC ?= psp-gcc
MIPS_STRIP ?= psp-strip
PSPSDK := $(shell psp-config --pspsdk-path)
CFLAGS := -Os -G0 -Wall -fno-pic -ffunction-sections -fdata-sections \
          -I$(SDK_ROOT)/sdk/common/include -I$(SDK_ROOT)/sdk/mips/include \
          -I$(PSPSDK)/include
LDFLAGS := -nostdlib -Wl,--gc-sections \
           -T $(SDK_ROOT)/sdk/mips/crt/linker.x

.PHONY: all clean check
all: $(BUILD_DIR)/pspsdk-template.bin check

$(BUILD_DIR):
	mkdir -p $@

$(BUILD_DIR)/start.o: $(SDK_ROOT)/sdk/mips/crt/start.S | $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/main.o: main.c | $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(BUILD_DIR)/start.o $(BUILD_DIR)/main.o \
           $(SDK_ROOT)/build/mips/libvitamips_mips.a \
           $(SDK_ROOT)/build/mips/libvitamips_pspcompat.a
	$(MIPS_CC) $(LDFLAGS) $(BUILD_DIR)/start.o $(BUILD_DIR)/main.o \
		-L$(SDK_ROOT)/build/mips -lvitamips_pspcompat \
		-lvitamips_mips -lc -lgcc -o $@

$(BUILD_DIR)/pspsdk-template.bin: $(TARGET)
	$(MIPS_STRIP) -s -O binary $< -o $@

check: $(TARGET)
	@if psp-nm -u $(TARGET) | grep -q .; then \
		echo "error: unresolved symbols"; psp-nm -u $(TARGET); exit 1; \
	fi
	@if psp-readelf -S $(TARGET) | grep -Eq 'sceStub|\.lib\.stub'; then \
		echo "error: PSP import stubs survived link"; exit 1; \
	fi
	@echo "ok: original PSPSDK template uses VitaMips compatibility symbols"

clean:
	rm -rf $(BUILD_DIR)
