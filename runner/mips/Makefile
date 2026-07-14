release: all

TARGET = payload
OBJS = start.o main.o
SDK_ROOT = ../..
SAMPLE ?= triangle

ifeq ($(SAMPLE),01-hello-libc)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/01-hello-libc/main.c
else ifeq ($(SAMPLE),02-libc-heap)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/02-libc-heap/main.c
else ifeq ($(SAMPLE),03-timer-probe)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/03-timer-probe/main.c
else ifeq ($(SAMPLE),04-pspsdk-template)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/04-pspsdk-template/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
else ifeq ($(SAMPLE),05-controller)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/05-controller/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
else ifeq ($(SAMPLE),06-display-vblank)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/06-display-vblank/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
else ifeq ($(SAMPLE),07-vita-native-display)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/07-vita-native-display/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
else ifeq ($(SAMPLE),08-msfs)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/08-msfs/main.c
else ifeq ($(SAMPLE),09-kermit-basic)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/09-kermit-basic/main.c
else ifeq ($(SAMPLE),10-upstream-interrupt)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/10-upstream-interrupt/main.c
else ifeq ($(SAMPLE),triangle)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/triangle/mips/main.c
else
$(error Unknown SAMPLE '$(SAMPLE)')
endif

CFLAGS = -Os -G0 -Wall -fno-pic -ffunction-sections -fdata-sections \
	-I$(SDK_ROOT)/sdk/common/include -I$(SDK_ROOT)/sdk/mips/include
ASFLAGS = $(CFLAGS)
LIBS = -L$(SDK_ROOT)/build/mips $(PSPCOMPAT_LIBS) \
	-lvitamips_mips -lc -lgcc
LDFLAGS = -nostdlib -Wl,--gc-sections \
	-T $(SDK_ROOT)/sdk/mips/crt/linker.x

start.o: $(SDK_ROOT)/sdk/mips/crt/start.S
	$(CC) $(ASFLAGS) -c $< -o $@

main.o: $(SAMPLE_SOURCE)
	$(CC) $(CFLAGS) -c $< -o $@

PSPSDK = $(shell psp-config --pspsdk-path)
include build.mak
