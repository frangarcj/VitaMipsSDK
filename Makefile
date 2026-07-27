SDK_ROOT := $(abspath .)

.PHONY: all mips test hello-libc libc-heap timer-probe mmu-probe ku1-fault-probe memory-alias-probe user-ram-probe cdram-region-lifecycle pspsdk-template controller display-vblank vita-native-display msfs kermit-basic upstream-interrupt gu-triangle gum-indexed gum-perspective gu-primitives gum-screen-primitives gu-composite-layout gu-texture gu-texture-formats gu-lena gu-texture-extended gu-texture-swizzle gu-texture-mipmap gum-texture-3d gu-call-list gu-signal-stream ge-queue gu-blend-fix service-echo suspend-resume allegrex-clock \
        regression-mips supermips clean

all: test mips

mips:
	$(MAKE) -C sdk/mips SDK_ROOT="$(SDK_ROOT)"

test:
	$(MAKE) -C tests test

hello-libc: mips
	$(MAKE) -C samples/01-hello-libc

libc-heap: mips
	$(MAKE) -C samples/02-libc-heap

timer-probe: mips
	$(MAKE) -C samples/03-timer-probe

mmu-probe: mips
	$(MAKE) -C runner/mips clean all SAMPLE=25-mmu-probe

ku1-fault-probe: mips
	$(MAKE) -C runner/mips clean all SAMPLE=26-ku1-fault-probe

memory-alias-probe: mips
	$(MAKE) -C runner/mips clean all SAMPLE=27-memory-alias-probe

user-ram-probe: mips
	$(MAKE) -C runner/mips clean all SAMPLE=43-user-ram-probe

cdram-region-lifecycle: mips
	$(MAKE) -C runner/mips clean all SAMPLE=28-cdram-region-lifecycle

pspsdk-template: mips
	$(MAKE) -C samples/04-pspsdk-template

controller: mips
	$(MAKE) -C samples/05-controller

display-vblank: mips
	$(MAKE) -C samples/06-display-vblank

vita-native-display: mips
	$(MAKE) -C samples/07-vita-native-display

msfs: mips
	$(MAKE) -C samples/08-msfs

kermit-basic: mips
	$(MAKE) -C runner/mips clean all SAMPLE=09-kermit-basic

upstream-interrupt: mips
	$(MAKE) -C runner/mips clean all SAMPLE=10-upstream-interrupt

gu-triangle: mips
	$(MAKE) -C samples/15-gu-triangle

gum-indexed: mips
	$(MAKE) -C samples/16-gum-indexed

gum-perspective: mips
	$(MAKE) -C samples/17-gum-perspective

gu-primitives: mips
	$(MAKE) -C samples/18-gu-primitives

gum-screen-primitives: mips
	$(MAKE) -C samples/19-gum-screen-primitives

gu-composite-layout: mips
	$(MAKE) -C samples/20-gu-composite-layout

gu-texture: mips
	$(MAKE) -C samples/21-gu-texture

gu-texture-formats: mips
	$(MAKE) -C samples/22-gu-texture-formats

gu-lena: mips
	$(MAKE) -C samples/23-gu-lena

gu-texture-extended: mips
	$(MAKE) -C samples/24-gu-texture-extended

gu-texture-swizzle: mips
	$(MAKE) -C samples/29-gu-texture-swizzle

gu-texture-mipmap: mips
	$(MAKE) -C samples/30-gu-texture-mipmap

gum-texture-3d: mips
	$(MAKE) -C samples/31-gum-texture-3d

gu-alpha-blend: mips
	$(MAKE) -C samples/32-gu-alpha-blend

gu-alpha-mask: mips
	$(MAKE) -C samples/33-gu-alpha-mask

gu-stencil: mips
	$(MAKE) -C samples/34-gu-stencil

gu-call-list: mips
	$(MAKE) -C samples/35-gu-call-list

gu-signal-stream: mips
	$(MAKE) -C samples/36-gu-signal-stream

ge-queue: mips
	$(MAKE) -C samples/37-ge-queue

gu-blend-fix: mips
	$(MAKE) -C samples/38-gu-blend-fix

service-echo: mips
	$(MAKE) -C samples/39-service-echo

suspend-resume: mips
	$(MAKE) -C samples/40-suspend-resume

allegrex-clock: mips
	$(MAKE) -C samples/41-allegrex-clock

supermips: mips
	$(MAKE) -C samples/supermips

regression-mips: mips
	$(MAKE) -C runner/mips clean all SAMPLE=triangle

clean:
	$(MAKE) -C sdk/mips SDK_ROOT="$(SDK_ROOT)" clean
	$(MAKE) -C samples/01-hello-libc clean
	$(MAKE) -C samples/02-libc-heap clean
	$(MAKE) -C samples/03-timer-probe clean
	$(MAKE) -C samples/04-pspsdk-template clean
	$(MAKE) -C samples/05-controller clean
	$(MAKE) -C samples/06-display-vblank clean
	$(MAKE) -C samples/07-vita-native-display clean
	$(MAKE) -C samples/08-msfs clean
	$(MAKE) -C samples/15-gu-triangle clean
	$(MAKE) -C samples/16-gum-indexed clean
	$(MAKE) -C samples/17-gum-perspective clean
	$(MAKE) -C samples/18-gu-primitives clean
	$(MAKE) -C samples/19-gum-screen-primitives clean
	$(MAKE) -C samples/20-gu-composite-layout clean
	$(MAKE) -C samples/21-gu-texture clean
	$(MAKE) -C samples/22-gu-texture-formats clean
	$(MAKE) -C samples/23-gu-lena clean
	$(MAKE) -C samples/24-gu-texture-extended clean
	$(MAKE) -C samples/29-gu-texture-swizzle clean
	$(MAKE) -C samples/30-gu-texture-mipmap clean
	$(MAKE) -C samples/31-gum-texture-3d clean
	$(MAKE) -C samples/32-gu-alpha-blend clean
	$(MAKE) -C samples/33-gu-alpha-mask clean
	$(MAKE) -C samples/34-gu-stencil clean
	$(MAKE) -C samples/35-gu-call-list clean
	$(MAKE) -C samples/36-gu-signal-stream clean
	$(MAKE) -C samples/37-ge-queue clean
	$(MAKE) -C samples/38-gu-blend-fix clean
	$(MAKE) -C samples/39-service-echo clean
	$(MAKE) -C samples/40-suspend-resume clean
	$(MAKE) -C samples/41-allegrex-clock clean
	$(MAKE) -C samples/supermips clean
	$(MAKE) -C runner/mips clean
	$(MAKE) -C tests clean
