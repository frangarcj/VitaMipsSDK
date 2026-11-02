# A plain PSP EBOOT, for running GE probes on Sony's path under Adrenaline.
TARGET = VMPROBE
OBJS = probe.o stubs.o
CFLAGS = -O2 -G0 -Wall -I. -I../../sdk/common/include
ASFLAGS = $(CFLAGS)
LIBS = -lpspgu -lpspge -lm
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = VitaMips GE probe
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

probe.o: sample68.inc

sample68.inc: ../../samples/68-ge-measured/main.c
	sed -e 's/0xa0000000u/0x40000000u/' \
	    -e 's/PSP_MODULE_INFO.*//' -e 's/PSP_MAIN_THREAD_ATTR.*//' \
	    -e 's/^int main(void)/static int sample68(void)/' \
	    -e 's/(void \*)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR/(void *)g_list/' \
	    -e 's/  for (;;)$$/  if (0)/' $< > $@
