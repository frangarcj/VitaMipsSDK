SDK_ROOT := $(abspath .)

.PHONY: all mips test regression-mips clean

all: test mips

mips:
	$(MAKE) -C sdk/mips SDK_ROOT="$(SDK_ROOT)"

test:
	$(MAKE) -C tests test

regression-mips: mips
	$(MAKE) -C ../VitaMips/payload clean all

clean:
	$(MAKE) -C sdk/mips SDK_ROOT="$(SDK_ROOT)" clean
	$(MAKE) -C tests clean
