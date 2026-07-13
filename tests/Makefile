CC ?= cc
SDK_ROOT := $(abspath ..)
CPPFLAGS += -I$(SDK_ROOT)/sdk/common/include -I../../research
CFLAGS ?= -O1 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -pedantic
SANITIZERS ?= -fsanitize=address,undefined
BUILD_DIR := .build
RPC_TARGET := $(BUILD_DIR)/test_rpc
DISPATCH_TARGET := $(BUILD_DIR)/test_dispatcher
LOG_TARGET := $(BUILD_DIR)/test_log
TARGETS := $(RPC_TARGET) $(DISPATCH_TARGET) $(LOG_TARGET)
SOURCE := ../../VitaMips/tests/test_rpc.c

.PHONY: all test clean

all: $(TARGETS)

$(RPC_TARGET): $(SOURCE) $(SDK_ROOT)/sdk/common/include/vitamips/rpc.h \
           $(SDK_ROOT)/sdk/common/include/vitamips/rpc_contract.h \
           ../../research/kermit_protocol.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) $< -o $@

$(DISPATCH_TARGET): test_dispatcher.c ../sdk/arm/src/dispatcher.c \
                    ../sdk/arm/include/vitamips/arm/dispatcher.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I../sdk/arm/include $(CFLAGS) $(SANITIZERS) \
		test_dispatcher.c ../sdk/arm/src/dispatcher.c -o $@

$(LOG_TARGET): test_log.c ../sdk/common/include/vitamips/log.h
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SANITIZERS) $< -o $@

test: $(TARGETS)
	ASAN_OPTIONS=abort_on_error=1 $(RPC_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(DISPATCH_TARGET)
	ASAN_OPTIONS=abort_on_error=1 $(LOG_TARGET)

clean:
	rm -rf $(BUILD_DIR)
