SDK_ROOT := $(abspath ../..)
BUILD_DIR := $(SDK_ROOT)/build/samples/42-host-contract

.PHONY: all clean

all:
	$(MAKE) -C $(SDK_ROOT)/runner/mips clean all SAMPLE=42-host-contract
	@mkdir -p $(BUILD_DIR)
	cp $(SDK_ROOT)/runner/mips/payload.bin $(BUILD_DIR)/payload.bin

clean:
	rm -rf $(BUILD_DIR)
