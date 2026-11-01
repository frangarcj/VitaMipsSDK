CC ?= cc
SDK_ROOT := $(abspath ..)
CPPFLAGS += -I$(SDK_ROOT)/sdk/common/include
CFLAGS ?= -O1 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -pedantic -Wno-missing-field-initializers
SANITIZERS ?= -fsanitize=address,undefined
BUILD_DIR := .build
RPC_TARGET := $(BUILD_DIR)/test_rpc
DISPATCH_TARGET := $(BUILD_DIR)/test_dispatcher
LOG_TARGET := $(BUILD_DIR)/test_log
MEMORY_TARGET := $(BUILD_DIR)/test_memory
MIPS_MEMORY_TARGET := $(BUILD_DIR)/test_mips_memory
CLOCK_TARGET := $(BUILD_DIR)/test_clock
SERVICE_TARGET := $(BUILD_DIR)/test_service
SERVICE_OPS_TARGET := $(BUILD_DIR)/test_service_ops
CONTROL_TARGET := $(BUILD_DIR)/test_control
LIFECYCLE_TARGET := $(BUILD_DIR)/test_lifecycle
POWER_PROTOCOL_TARGET := $(BUILD_DIR)/test_power_protocol
TIMER_TARGET := $(BUILD_DIR)/test_timer
MODULE_TARGET := $(BUILD_DIR)/test_module
INPUT_TARGET := $(BUILD_DIR)/test_input
DISPLAY_TARGET := $(BUILD_DIR)/test_display
MSFS_TARGET := $(BUILD_DIR)/test_msfs
AUDIOTARGET := $(BUILD_DIR)/test_audio
AUDIO_QUEUE_TARGET := $(BUILD_DIR)/test_audio_queue
ME_TARGET := $(BUILD_DIR)/test_me
GE_TARGET := $(BUILD_DIR)/test_ge
GE_VERTEX_TARGET := $(BUILD_DIR)/test_ge_vertex
GE_PRIMITIVE_TARGET := $(BUILD_DIR)/test_ge_primitive
GE_TRANSFORM_TARGET := $(BUILD_DIR)/test_ge_transform
GE_PATCH_TARGET := $(BUILD_DIR)/test_ge_patch
GE_TEXTURE_CODEC_TARGET := $(BUILD_DIR)/test_ge_texture_codec
KERMIT_CHANNELS_TARGET := $(BUILD_DIR)/test_kermit_channels
GPU_ARENA_TARGET := $(BUILD_DIR)/test_gpu_arena
SHADER_CACHE_TARGET := $(BUILD_DIR)/test_shader_cache
TARGETS := $(RPC_TARGET) $(DISPATCH_TARGET) $(LOG_TARGET) $(MEMORY_TARGET) \
           $(MIPS_MEMORY_TARGET) \
           $(CLOCK_TARGET) $(SERVICE_TARGET) $(SERVICE_OPS_TARGET) \
           $(CONTROL_TARGET) \
           $(LIFECYCLE_TARGET) $(POWER_PROTOCOL_TARGET) \
           $(TIMER_TARGET) $(MODULE_TARGET) \
           $(INPUT_TARGET) $(DISPLAY_TARGET) $(MSFS_TARGET) $(AUDIOTARGET) \
           $(AUDIO_QUEUE_TARGET) $(ME_TARGET) $(GE_TARGET) $(GE_VERTEX_TARGET) \
           $(GE_PRIMITIVE_TARGET) $(GE_TRANSFORM_TARGET) $(GE_PATCH_TARGET) \
           $(GE_TEXTURE_CODEC_TARGET) $(KERMIT_CHANNELS_TARGET) \
           $(GPU_ARENA_TARGET) $(SHADER_CACHE_TARGET)
SOURCE := test_rpc.c

.PHONY: all test clean

all: $(TARGETS)

$(RPC_TARGET): $(SOURCE) $(SDK_ROOT)/sdk/common/include/vitamips/rpc.h \
           $(SDK_ROOT)/sdk/common/include/vitamips/rpc_contract.h \
           $(SDK_ROOT)/sdk/mips/include/vitamips/mips/kermit_hw.h \
           kermit_protocol_reference.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I$(SDK_ROOT)/sdk/mips/include \
		$(CFLAGS) $(SANITIZERS) $< -o $@

$(DISPATCH_TARGET): test_dispatcher.c ../sdk/arm/src/dispatcher.c \
                    ../sdk/arm/include/vitamips/arm/dispatcher.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_dispatcher.c ../sdk/arm/src/dispatcher.c -o $@

$(LOG_TARGET): test_log.c ../sdk/common/include/vitamips/log.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) $< -o $@

$(MEMORY_TARGET): test_memory.c ../sdk/common/include/vitamips/memory.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) $< -o $@

$(MIPS_MEMORY_TARGET): test_mips_memory.c \
                       ../sdk/mips/include/vitamips/mips/mmu.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/mips/include $(CFLAGS) $(SANITIZERS) $< -o $@

$(CLOCK_TARGET): test_clock.c ../sdk/common/include/vitamips/clock.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) $< -o $@

$(SERVICE_TARGET): test_service.c ../sdk/arm/src/service.c \
                   ../sdk/arm/src/services/display.c \
                   ../sdk/arm/include/vitamips/arm/service.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_service.c ../sdk/arm/src/service.c \
		../sdk/arm/src/services/display.c -o $@

$(SERVICE_OPS_TARGET): test_service_ops.c ../sdk/arm/src/service_ops.c \
                       ../sdk/arm/src/services/control.c \
                       ../sdk/arm/include/vitamips/arm/service_ops.h \
                       ../sdk/common/include/vitamips/service_registry.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_service_ops.c ../sdk/arm/src/service_ops.c \
		../sdk/arm/src/services/control.c -o $@

$(CONTROL_TARGET): test_control.c ../sdk/arm/src/services/control.c \
                   ../sdk/arm/src/services/echo.c \
                   ../sdk/arm/include/vitamips/arm/services/control.h \
                   ../sdk/arm/include/vitamips/arm/services/echo.h \
                   ../sdk/common/include/vitamips/service_registry.h \
                   ../sdk/common/include/vitamips/echo.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_control.c ../sdk/arm/src/services/control.c \
		../sdk/arm/src/services/echo.c -o $@

$(LIFECYCLE_TARGET): test_lifecycle.c ../sdk/common/src/lifecycle.c \
                     ../sdk/common/include/vitamips/lifecycle.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) \
		test_lifecycle.c ../sdk/common/src/lifecycle.c -o $@

$(POWER_PROTOCOL_TARGET): test_power_protocol.c \
                          ../sdk/common/src/power_protocol.c \
                          ../sdk/common/include/vitamips/power_protocol.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) \
		test_power_protocol.c ../sdk/common/src/power_protocol.c -o $@

$(TIMER_TARGET): test_timer.c \
                 ../sdk/mips/include/vitamips/mips/timer.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/mips/include $(CFLAGS) $(SANITIZERS) $< -o $@

$(MODULE_TARGET): test_module.c ../sdk/mips/src/module.c \
                  ../sdk/mips/include/vitamips/mips/module.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/mips/include \
		-DVITAMIPS_MODULE_REGISTRY_ONLY $(CFLAGS) $(SANITIZERS) \
		test_module.c ../sdk/mips/src/module.c -o $@

$(INPUT_TARGET): test_input.c ../sdk/arm/src/services/input.c \
                 ../sdk/arm/include/vitamips/arm/services/input.h \
                 ../sdk/common/include/vitamips/input.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_input.c ../sdk/arm/src/services/input.c -o $@

$(DISPLAY_TARGET): test_display.c ../sdk/common/include/vitamips/display.h \
                   ../sdk/common/include/vitamips/display_model.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) $< -o $@

$(MSFS_TARGET): test_msfs.c ../sdk/arm/src/services/msfs.c \
                ../sdk/arm/include/vitamips/arm/services/msfs.h \
                ../sdk/common/include/vitamips/msfs.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_msfs.c ../sdk/arm/src/services/msfs.c -o $@

$(AUDIOTARGET): test_audio.c ../sdk/arm/src/services/audio.c \
                ../sdk/arm/include/vitamips/arm/services/audio.h \
                ../sdk/common/include/vitamips/audio.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_audio.c ../sdk/arm/src/services/audio.c -o $@

$(AUDIO_QUEUE_TARGET): test_audio_queue.c ../sdk/arm/src/audio_queue.c \
                       ../sdk/arm/include/vitamips/arm/audio_queue.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_audio_queue.c ../sdk/arm/src/audio_queue.c -o $@

$(ME_TARGET): test_me.c ../sdk/arm/src/services/me.c \
              ../sdk/arm/include/vitamips/arm/services/me.h \
              ../sdk/common/include/vitamips/me.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_me.c ../sdk/arm/src/services/me.c -o $@

$(GE_TARGET): test_ge.c ../sdk/common/src/ge.c \
              ../sdk/arm/src/services/ge.c \
              ../sdk/common/include/vitamips/ge.h \
              ../sdk/arm/include/vitamips/arm/services/ge.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_ge.c ../sdk/common/src/ge.c ../sdk/arm/src/services/ge.c -o $@

$(GE_VERTEX_TARGET): test_ge_vertex.c ../sdk/common/src/ge_vertex.c \
                    ../sdk/common/include/vitamips/ge_vertex.h \
                    ../sdk/common/include/vitamips/ge.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) \
		test_ge_vertex.c ../sdk/common/src/ge_vertex.c ../sdk/common/src/ge.c -o $@

$(GE_PRIMITIVE_TARGET): test_ge_primitive.c \
                       ../sdk/common/src/ge_primitive.c \
                       ../sdk/common/include/vitamips/ge_primitive.h \
                       ../sdk/common/include/vitamips/ge.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) \
		test_ge_primitive.c ../sdk/common/src/ge_primitive.c -lm -o $@

$(GE_PATCH_TARGET): test_ge_patch.c ../sdk/common/src/ge_patch.c \
                   ../sdk/common/src/ge_transform.c ../sdk/common/src/ge.c \
                   ../sdk/common/include/vitamips/ge_patch.h \
                   ../sdk/common/include/vitamips/ge.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) \
		test_ge_patch.c ../sdk/common/src/ge_patch.c \
		../sdk/common/src/ge_transform.c ../sdk/common/src/ge.c -lm -o $@

$(GE_TRANSFORM_TARGET): test_ge_transform.c ../sdk/common/src/ge_transform.c \
                       ../sdk/common/src/ge.c \
                       ../sdk/common/include/vitamips/ge_transform.h \
                       ../sdk/common/include/vitamips/ge.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) \
		test_ge_transform.c ../sdk/common/src/ge_transform.c \
		../sdk/common/src/ge.c -lm -o $@

$(GE_TEXTURE_CODEC_TARGET): test_ge_texture_codec.c \
                           ../sdk/common/src/ge_texture_codec.c \
                           ../sdk/common/include/vitamips/ge_texture_codec.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) \
		test_ge_texture_codec.c ../sdk/common/src/ge_texture_codec.c -o $@

$(KERMIT_CHANNELS_TARGET): test_kermit_channels.c \
                          ../sdk/mips/src/kermit_slots.c \
                          ../sdk/mips/include/vitamips/mips/kermit_slots.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/mips/include $(CFLAGS) $(SANITIZERS) \
		test_kermit_channels.c ../sdk/mips/src/kermit_slots.c -o $@

$(GPU_ARENA_TARGET): test_gpu_arena.c ../sdk/common/src/gpu_arena.c \
                    ../sdk/common/include/vitamips/gpu_arena.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) \
		test_gpu_arena.c ../sdk/common/src/gpu_arena.c -o $@

$(SHADER_CACHE_TARGET): test_shader_cache.c \
                       ../sdk/common/src/shader_cache.c \
                       ../sdk/common/include/vitamips/shader_cache.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) \
		test_shader_cache.c ../sdk/common/src/shader_cache.c -o $@

test: $(TARGETS)
	ASAN_OPTIONS=abort_on_error=1 $(RPC_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(DISPATCH_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(LOG_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(MEMORY_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(MIPS_MEMORY_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(CLOCK_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(SERVICE_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(SERVICE_OPS_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(CONTROL_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(LIFECYCLE_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(POWER_PROTOCOL_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(TIMER_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(MODULE_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(INPUT_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(DISPLAY_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(MSFS_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(AUDIOTARGET)
	ASAN_OPTIONS=abort_on_error=1 $(AUDIO_QUEUE_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(ME_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(GE_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(GE_VERTEX_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(GE_PRIMITIVE_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(GE_TRANSFORM_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(GE_PATCH_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(GE_TEXTURE_CODEC_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(KERMIT_CHANNELS_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(GPU_ARENA_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(SHADER_CACHE_TARGET)

clean:
	rm -rf $(BUILD_DIR)
