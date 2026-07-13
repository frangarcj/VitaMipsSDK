SDK_ROOT := $(abspath .)

.PHONY: all mips test hello-libc libc-heap regression-mips clean

all: test mips

mips:
	$(MAKE) -C sdk/mips SDK_ROOT="$(SDK_ROOT)"

test:
	$(MAKE) -C tests test

hello-libc: mips
	$(MAKE) -C samples/01-hello-libc

libc-heap: mips
	$(MAKE) -C samples/02-libc-heap

regression-mips: mips
	$(MAKE) -C ../VitaMips/payload clean all

clean:
	$(MAKE) -C sdk/mips SDK_ROOT="$(SDK_ROOT)" clean
	$(MAKE) -C samples/01-hello-libc clean
	$(MAKE) -C samples/02-libc-heap clean
	$(MAKE) -C tests clean
