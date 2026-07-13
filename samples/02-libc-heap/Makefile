SDK_ROOT := $(abspath ../..)
BUILD_DIR := $(SDK_ROOT)/build/samples/02-libc-heap
TARGET := $(BUILD_DIR)/libc-heap
PSPSDK := $(shell psp-config --pspsdk-path)

CC := psp-gcc
STRIP := psp-strip
NM := psp-nm
READELF := psp-readelf
CFLAGS := -Os -G0 -Wall -fno-pic -ffunction-sections -fdata-sections \
          -I$(SDK_ROOT)/sdk/common/include -I$(SDK_ROOT)/sdk/mips/include \
          -I$(PSPSDK)/include
LDFLAGS := -nostdlib -Wl,--gc-sections \
           -T $(SDK_ROOT)/sdk/mips/crt/linker.x

.PHONY: all check clean

all: $(TARGET).bin check

$(SDK_ROOT)/build/mips/libvitamips_mips.a:
	$(MAKE) -C $(SDK_ROOT) mips

$(BUILD_DIR)/start.o: $(SDK_ROOT)/sdk/mips/crt/start.S
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/main.o: main.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(BUILD_DIR)/start.o $(BUILD_DIR)/main.o \
               $(SDK_ROOT)/build/mips/libvitamips_mips.a
	$(CC) $(LDFLAGS) $^ -L$(SDK_ROOT)/build/mips \
		-lvitamips_mips -lc -lgcc -o $@

$(TARGET).bin: $(TARGET).elf
	$(STRIP) -s -O binary $< -o $@

check: $(TARGET).elf
	@if $(NM) -u $< | grep -q .; then $(NM) -u $< >&2; exit 1; fi
	@if $(READELF) -S $< | grep -Eq '\.lib\.stub|\.sceStub'; then \
		echo "PSP import stubs found" >&2; exit 1; \
	fi
	@echo "ok: libc-heap has no unresolved symbols or PSP import stubs"

clean:
	rm -rf $(BUILD_DIR)
