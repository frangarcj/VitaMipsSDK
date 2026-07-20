release: all

TARGET = payload
OBJS = start.o main.o
SDK_ROOT = ../..
SAMPLE ?= triangle
PSP_OBJDUMP ?= psp-objdump
PSP_NM ?= psp-nm
PSP_READELF ?= psp-readelf

.PHONY: check-payload check-runtime-codegen check-threadman-codegen \
	check-cache-codegen check-kermit-codegen check-mmu-probe-codegen \
	check-exception-codegen check-cdram-codegen check-power-codegen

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
PSPCOMPAT_LIBS = -lvitamips_pspcompat
ifeq ($(MSFS_TRUSTED),1)
SAMPLE_DEFINES = -DVITAMIPS_MSFS_TRUSTED=1
endif
else ifeq ($(SAMPLE),09-kermit-basic)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/09-kermit-basic/main.c
else ifeq ($(SAMPLE),10-upstream-interrupt)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/10-upstream-interrupt/main.c
else ifeq ($(SAMPLE),11-wavegen)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/11-wavegen/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lm
else ifeq ($(SAMPLE),12-threadman)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/12-threadman/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
else ifeq ($(SAMPLE),13-audiolib)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/13-audiolib/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lm
else ifeq ($(SAMPLE),14-audio-audible)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/14-audio-audible/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lm
else ifeq ($(SAMPLE),15-gu-triangle)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/15-gu-triangle/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),16-gum-indexed)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/16-gum-indexed/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgum -lpspgu -lm
else ifeq ($(SAMPLE),17-gum-perspective)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/17-gum-perspective/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgum -lpspgu -lm
else ifeq ($(SAMPLE),18-gu-primitives)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/18-gu-primitives/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),19-gum-screen-primitives)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/19-gum-screen-primitives/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgum -lpspgu -lm
else ifeq ($(SAMPLE),20-gu-composite-layout)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/20-gu-composite-layout/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),21-gu-texture)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/21-gu-texture/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),22-gu-texture-formats)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/22-gu-texture-formats/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),23-gu-lena)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/23-gu-lena/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
LENA_SOURCE ?= $(SDK_ROOT)/../../ps2/superpsx/tests/gpu/benchmark/lena.h
LENA_GENERATED = $(SDK_ROOT)/build/generated/23-gu-lena/vitamips_lena_tim.h
SAMPLE_GENERATED = $(LENA_GENERATED)
SAMPLE_DEFINES = -I$(dir $(LENA_GENERATED))
else ifeq ($(SAMPLE),24-gu-texture-extended)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/24-gu-texture-extended/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),25-mmu-probe)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/25-mmu-probe/main.c
else ifeq ($(SAMPLE),26-ku1-fault-probe)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/26-ku1-fault-probe/main.c
else ifeq ($(SAMPLE),27-memory-alias-probe)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/27-memory-alias-probe/main.c
else ifeq ($(SAMPLE),28-cdram-region-lifecycle)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/28-cdram-region-lifecycle/main.c
else ifeq ($(SAMPLE),29-gu-texture-swizzle)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/29-gu-texture-swizzle/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),30-gu-texture-mipmap)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/30-gu-texture-mipmap/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu -lm
else ifeq ($(SAMPLE),31-gum-texture-3d)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/31-gum-texture-3d/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgum -lpspgu -lm
else ifeq ($(SAMPLE),32-gu-alpha-blend)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/32-gu-alpha-blend/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),33-gu-alpha-mask)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/33-gu-alpha-mask/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),34-gu-stencil)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/34-gu-stencil/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),35-gu-call-list)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/35-gu-call-list/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),36-gu-signal-stream)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/36-gu-signal-stream/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),37-ge-queue)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/37-ge-queue/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
else ifeq ($(SAMPLE),38-gu-blend-fix)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/38-gu-blend-fix/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
SAMPLE_LIBS = -lpspgu
else ifeq ($(SAMPLE),39-service-echo)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/39-service-echo/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
else ifeq ($(SAMPLE),40-suspend-resume)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/40-suspend-resume/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
else ifeq ($(SAMPLE),41-allegrex-clock)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/41-allegrex-clock/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
else ifeq ($(SAMPLE),42-host-contract)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/42-host-contract/main.c
PSPCOMPAT_LIBS = -lvitamips_pspcompat
else ifeq ($(SAMPLE),triangle)
SAMPLE_SOURCE = $(SDK_ROOT)/samples/triangle/mips/main.c
else
$(error Unknown SAMPLE '$(SAMPLE)')
endif

CFLAGS = -Os -G0 -Wall -fno-pic -ffunction-sections -fdata-sections \
	-I$(SDK_ROOT)/sdk/common/include -I$(SDK_ROOT)/sdk/mips/include \
	$(SAMPLE_DEFINES)
ASFLAGS = $(CFLAGS)
LIBS = -L$(SDK_ROOT)/build/mips $(SAMPLE_LIBS) $(PSPCOMPAT_LIBS) \
	-lvitamips_mips -lc -lgcc
LDFLAGS = -nostdlib -Wl,--gc-sections \
	-T $(SDK_ROOT)/sdk/mips/crt/linker.x

start.o: $(SDK_ROOT)/sdk/mips/crt/start.S
	$(CC) $(ASFLAGS) -c $< -o $@

ifeq ($(SAMPLE),23-gu-lena)
$(LENA_GENERATED): $(LENA_SOURCE) $(SDK_ROOT)/tools/extract_lena_tim.py
	python3 $(SDK_ROOT)/tools/extract_lena_tim.py $< $@
endif

main.o: $(SAMPLE_SOURCE) $(SAMPLE_GENERATED)
	$(CC) $(CFLAGS) -c $< -o $@

check-payload: payload.elf check-runtime-codegen check-threadman-codegen \
	check-cache-codegen check-exception-codegen check-cdram-codegen \
	check-power-codegen
	@if $(PSP_NM) -u $< | grep -q .; then \
		$(PSP_NM) -u $< >&2; exit 1; \
	fi
	@if $(PSP_READELF) -S $< | grep -Eq '\.lib\.stub|\.sceStub'; then \
		echo "PSP import stubs found in $(SAMPLE)" >&2; exit 1; \
	fi
	@echo "ok: $(SAMPLE) has no unresolved symbols or PSP import stubs"

# Bare-metal payloads do not have Sony's ThreadMan to enable the Allegrex
# coprocessors lazily.  Inspect the linked entry point so a CRT refactor cannot
# silently turn the first Newlib/libm float instruction into Coprocessor
# Unusable on hardware.
check-runtime-codegen: payload.elf
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<_start>:/,/^$$/p' | grep -Eq 'lui[[:space:]].*,0x6000'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<_start>:/,/^$$/p' | grep -q 'ctc1'
	@echo "ok: Allegrex CU1/CU2 and FCSR initialized by CRT"

check-threadman-codegen: payload.elf
	@if $(PSP_NM) $< | grep -q 'vitamips_thread_context_switch'; then \
		$(PSP_OBJDUMP) -dr $< | \
			sed -n '/<vitamips_thread_context_switch>:/,/^$$/p' | \
			grep -q 'swc1.*f20' || exit 1; \
		$(PSP_OBJDUMP) -dr $< | \
			sed -n '/<vitamips_thread_context_switch>:/,/^$$/p' | \
			grep -q 'lwc1.*f31' || exit 1; \
		$(PSP_OBJDUMP) -dr $< | \
			sed -n '/<vitamips_thread_context_switch>:/,/^$$/p' | \
			grep -q 'ctc1' || exit 1; \
		echo "ok: ThreadMan context saves Allegrex callee-saved FPU state"; \
	fi

check-cache-codegen: payload.elf
	@if $(PSP_NM) $< | grep -q 'vitamips_cache_writeback_range'; then \
		$(PSP_OBJDUMP) -dr $< | \
			sed -n '/<vitamips_cache_writeback_range>:/,/^$$/p' | \
			grep -q 'cache.*0x1a' || exit 1; \
		$(PSP_OBJDUMP) -dr $< | \
			sed -n '/<vitamips_cache_writeback_invalidate_range>:/,/^$$/p' | \
			grep -q 'cache.*0x1b' || exit 1; \
		echo "ok: Sony D-cache range operations retained"; \
	fi

check-exception-codegen: payload.elf
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<mips_interrupt_entry>:/,/<mips_general_exception>:/p' | \
		grep -q 'mfc0.*\$$13'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<mips_interrupt_entry>:/,/<mips_general_exception>:/p' | \
		grep -q 'bnez.*<mips_general_exception>'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<mips_general_exception>:/,/^$$/p' | \
		grep -q 'jal.*<mips_exception_dispatch>'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<mips_general_exception>:/,/^$$/p' | \
		grep -q '70000000'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<mips_general_exception>:/,/^$$/p' | \
		grep -q 'b.*<mips_exception_restore>'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<mips_exception_restore>:/,/^$$/p' | grep -q 'eret'
	@if $(PSP_NM) $< | grep -q 'vitamips_guarded_load_u32'; then \
		$(PSP_OBJDUMP) -dr $< | \
			sed -n '/<vitamips_guarded_load_u32>:/,/^$$/p' | \
			grep -q 'lw.*0(a0)' || exit 1; \
		$(PSP_OBJDUMP) -dr $< | \
			sed -n '/<vitamips_guarded_load_fault>:/,/^$$/p' | \
			grep -q 'li.*v0,-1' || exit 1; \
	fi
	@echo "ok: IRQ, guarded recovery and fatal exception paths remain separated"

check-cdram-codegen: payload.elf
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<vitamips_cdram_user_region_acquire>:/,/^$$/p' | \
		grep -q 'mfic'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<vitamips_cdram_user_region_acquire>:/,/^$$/p' | \
		grep -q 'mtic.*zero'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<vitamips_cdram_user_region_acquire>:/,/^$$/p' | \
		grep -q 'li.*a1,15'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<vitamips_mips_exit>:/,/^$$/p' | \
		grep -q 'jal.*<vitamips_cdram_user_region_release_all>'
	@echo "ok: reference-counted CDRAM protection and CRT rollback retained"

# Cold resume enters this payload outside the normal CRT, so a partial
# setjmp-style save is not sufficient: enforce the sysmem-sized image, the
# last VFPU row in both directions, and the C restore trampoline in the final
# linked ELF rather than trusting that archive extraction kept them.
check-power-codegen: payload.elf
	@$(PSP_NM) -S $< | \
		grep -Eq '[[:xdigit:]]+[[:space:]]+00000400[[:space:]]+[Bb][[:space:]]+vitamips_power_context$$'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<vitamips_power_context_save_to>:/,/<vitamips_power_context_store8>:/p' | \
		grep -q 'sv.q.*C730'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<vitamips_power_context_restore_to>:/,/<vitamips_power_context_load8>:/p' | \
		grep -q 'lv.q.*C730'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<vitamips_power_resume_entry>:/,/^$$/p' | \
		grep -q 'jal.*<vitamips_power_cold_resume>'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<vitamips_mips_power_service>:/,/^$$/p' | \
		grep -q 'sw.*508('
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<vitamips_mips_power_service>:/,/^$$/p' | \
		grep -q 'jal.*<restore_bfc>'
	@echo "ok: complete pcff/sysmem cold-resume context retained"

# The hardware accepts the Sony-shaped out-of-line BC300050 edge and rejected
# an otherwise equivalent generation after GCC inlined it.  Check the linked
# payload, not merely the C attribute, so every deploy of the smoke test keeps
# the code shape that was verified on a real Vita.
check-kermit-codegen: payload.elf
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<vitamips_kermit_request>:/,/^$$/p' | \
		grep -Eq 'jal[[:space:]].*<raise_compat_interrupt>'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<raise_compat_interrupt>:/,/^$$/p' | grep -q 'mfic'
	@$(PSP_OBJDUMP) -dr $< | \
		sed -n '/<raise_compat_interrupt>:/,/^$$/p' | grep -q 'mtic'
	@echo "ok: Sony-shaped Kermit IRQ call boundary"

check-mmu-probe-codegen: payload.elf
	@if $(PSP_OBJDUMP) -dr $< | \
		grep -Eq '(^|[^[:alnum:]_])tlb(r|wi|wr)([^[:alnum:]_]|$$)'; then \
		echo "Allegrex probe unexpectedly contains a TLB instruction" >&2; exit 1; \
	fi
	@echo "ok: Allegrex probe contains no unsupported TLB instruction"

PSPSDK = $(shell psp-config --pspsdk-path)
include build.mak
