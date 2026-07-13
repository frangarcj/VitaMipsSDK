SDK_ROOT := $(abspath ../..)
BUILD_DIR := $(SDK_ROOT)/build/samples/07-vita-native-display

.PHONY: all clean release

all:
	$(MAKE) -C $(SDK_ROOT)/runner/mips clean all SAMPLE=07-vita-native-display
	@mkdir -p $(BUILD_DIR)
	cp $(SDK_ROOT)/runner/mips/payload.bin $(BUILD_DIR)/payload.bin

clean:
	rm -rf $(BUILD_DIR)

release: all
