SDK_ROOT ?= $(abspath ../..)
COMMON_INCLUDE := $(SDK_ROOT)/sdk/common/include
MIPS_INCLUDE := $(SDK_ROOT)/sdk/mips/include
BUILD_DIR := $(SDK_ROOT)/build/mips
PSPSDK := $(shell psp-config --pspsdk-path)
TARGET := $(BUILD_DIR)/libvitamips_mips.a
PSPCOMPAT_TARGET := $(BUILD_DIR)/libvitamips_pspcompat.a
OBJS := $(BUILD_DIR)/runtime.o $(BUILD_DIR)/kermit_slots.o $(BUILD_DIR)/interrupt.o \
        $(BUILD_DIR)/power.o $(BUILD_DIR)/power_context.o \
        $(BUILD_DIR)/crt0.o $(BUILD_DIR)/libcglue.o $(BUILD_DIR)/time.o \
        $(BUILD_DIR)/timer.o $(BUILD_DIR)/mmu.o $(BUILD_DIR)/cdram.o \
        $(BUILD_DIR)/module.o \
        $(BUILD_DIR)/msfs.o $(BUILD_DIR)/posix_dirent.o \
        $(BUILD_DIR)/service.o $(BUILD_DIR)/common_power_protocol.o \
        $(BUILD_DIR)/lifecycle.o \
        $(BUILD_DIR)/common_lifecycle.o
OBJS += $(BUILD_DIR)/audio.o
PSPCOMPAT_OBJS := $(BUILD_DIR)/pspcompat_debug.o \
                  $(BUILD_DIR)/pspdebug_font.o \
                  $(BUILD_DIR)/pspcompat_lifecycle.o \
                  $(BUILD_DIR)/pspcompat_threadman.o \
                  $(BUILD_DIR)/thread_context.o \
                  $(BUILD_DIR)/pspcompat_intr.o \
                  $(BUILD_DIR)/pspcompat_utils.o \
                  $(BUILD_DIR)/pspcompat_ge.o \
                  $(BUILD_DIR)/pspcompat_display.o \
                  $(BUILD_DIR)/pspcompat_ctrl.o \
                  $(BUILD_DIR)/pspcompat_io.o
PSPCOMPAT_OBJS += $(BUILD_DIR)/pspcompat_audio.o
PSPCOMPAT_OBJS += $(BUILD_DIR)/pspcompat_audiolib.o
PSPCOMPAT_OBJS += $(BUILD_DIR)/pspcompat_power.o
PSPCOMPAT_OBJS += $(BUILD_DIR)/pspcompat_rtc.o

MIPS_CC ?= psp-gcc
MIPS_AR ?= psp-ar
CFLAGS := -Os -G0 -Wall -Wextra -fno-pic -ffreestanding \
          -I$(COMMON_INCLUDE) -I$(MIPS_INCLUDE) -I$(PSPSDK)/include
ASFLAGS := $(CFLAGS)

.PHONY: all clean

all: $(TARGET) $(PSPCOMPAT_TARGET)

$(TARGET): $(OBJS)
	$(MIPS_AR) rcs $@ $^

$(PSPCOMPAT_TARGET): $(PSPCOMPAT_OBJS)
	$(MIPS_AR) rcs $@ $^

$(BUILD_DIR)/runtime.o: src/runtime.c include/vitamips/mips/runtime.h \
                        include/vitamips/mips/kermit_hw.h \
                        include/vitamips/mips/kermit_slots.h \
                        src/power_internal.h \
                        $(COMMON_INCLUDE)/vitamips/rpc.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/kermit_slots.o: src/kermit_slots.c \
                             include/vitamips/mips/kermit_slots.h \
                             $(COMMON_INCLUDE)/vitamips/rpc.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/interrupt.o: src/interrupt.S
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/power.o: src/power.c include/vitamips/mips/runtime.h \
                      include/vitamips/mips/kermit_hw.h \
                      src/power_internal.h \
                      $(COMMON_INCLUDE)/vitamips/power_protocol.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/power_context.o: src/power_context.S
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/crt0.o: crt/crt0.c include/vitamips/mips/runtime.h \
                     include/vitamips/mips/cdram.h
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

$(BUILD_DIR)/mmu.o: src/mmu.c include/vitamips/mips/mmu.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/cdram.o: src/cdram.c include/vitamips/mips/cdram.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/module.o: src/module.c include/vitamips/mips/module.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/msfs.o: src/msfs.c include/vitamips/mips/msfs.h \
                      $(COMMON_INCLUDE)/vitamips/msfs.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/service.o: src/service.c include/vitamips/mips/service.h \
                        $(COMMON_INCLUDE)/vitamips/service_registry.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/common_power_protocol.o: \
        $(SDK_ROOT)/sdk/common/src/power_protocol.c \
        $(COMMON_INCLUDE)/vitamips/power_protocol.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/lifecycle.o: src/lifecycle.c \
                          include/vitamips/mips/lifecycle.h \
                          src/power_internal.h \
                          $(COMMON_INCLUDE)/vitamips/lifecycle.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/common_lifecycle.o: $(SDK_ROOT)/sdk/common/src/lifecycle.c \
                                 $(COMMON_INCLUDE)/vitamips/lifecycle.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/audio.o: src/audio.c include/vitamips/mips/audio.h \
                       $(COMMON_INCLUDE)/vitamips/audio.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_debug.o: src/pspcompat_debug.c
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspdebug_font.o: src/pspdebug_font.c
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_lifecycle.o: src/pspcompat_lifecycle.c
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_threadman.o: src/pspcompat_threadman.c \
                                    include/vitamips/mips/threadman.h \
                                    include/vitamips/mips/module.h \
                                    include/vitamips/mips/time.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/thread_context.o: src/thread_context.S
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_intr.o: src/pspcompat_intr.c
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_utils.o: src/pspcompat_utils.c \
                                include/vitamips/mips/runtime.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_ge.o: src/pspcompat_ge.c \
                             $(COMMON_INCLUDE)/vitamips/ge.h \
                             include/vitamips/mips/runtime.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_display.o: src/pspcompat_display.c \
                                  $(COMMON_INCLUDE)/vitamips/display.h \
                                  $(COMMON_INCLUDE)/vitamips/display_model.h \
                                  include/vitamips/mips/display.h \
                                  include/vitamips/mips/threadman.h \
                                  include/vitamips/mips/time.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_ctrl.o: src/pspcompat_ctrl.c \
                               $(COMMON_INCLUDE)/vitamips/input.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_io.o: src/pspcompat_io.c \
                             include/vitamips/mips/msfs.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_audio.o: src/pspcompat_audio.c \
                                include/vitamips/mips/audio.h \
                                $(COMMON_INCLUDE)/vitamips/audio.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_audiolib.o: src/pspcompat_audiolib.c
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_power.o: src/pspcompat_power.c
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pspcompat_rtc.o: src/pspcompat_rtc.c \
                              include/vitamips/mips/time.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/posix_dirent.o: src/posix_dirent.c \
                             include/vitamips/mips/msfs.h \
                             $(COMMON_INCLUDE)/vitamips/msfs.h
	@mkdir -p $(BUILD_DIR)
	$(MIPS_CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD_DIR)
