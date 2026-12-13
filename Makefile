TARGET = GameBoyAdvance

SRC_DIR   = src
BUILD_DIR = build
BIN_DIR   = bin

CC      = gcc
CFLAGS  = -std=c11 -g -Wall -Ofast -Isrc
LIBS    = -lSDL2

SOURCES = $(shell find $(SRC_DIR) -name '*.c')
OBJECTS = $(patsubst $(SRC_DIR)/%.c, $(BUILD_DIR)/%.o, $(SOURCES))

# -MMD writes build/x.d listing every header x.c includes, so editing a header
# rebuilds the files that use it. -MP keeps deleted headers from breaking make.
DEPS = $(OBJECTS:.o=.d)

.PHONY: default all clean

default: $(BIN_DIR)/$(TARGET)
all: default

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BIN_DIR)/$(TARGET): $(OBJECTS)
	@mkdir -p $(BIN_DIR)
	$(CC) $(OBJECTS) -Wall -Ofast $(LIBS) -o $@

-include $(DEPS)

clean:
	-rm -rf $(BUILD_DIR)
	-rm -rf $(BIN_DIR)

# Headless regression tests. Section GC permits focused tests to include a
# renderer implementation without linking its unrelated frame scheduler.
TEST_SOURCES = $(shell find test -name '*.c')
TEST_BINS = $(patsubst test/%.c,$(BUILD_DIR)/test/%,$(TEST_SOURCES))
TEST_CFLAGS = -std=c11 -g -O1 -Wall -Wextra -Isrc -ffunction-sections -fdata-sections $(TEST_SANITIZERS)
TEST_LDFLAGS = -Wl,--gc-sections -pthread $(TEST_SANITIZERS)
CORE_TEST_SOURCES = $(filter-out src/main.c,$(SOURCES))

$(BUILD_DIR)/test/core/cpu_edges: TEST_EXTRA = $(filter-out src/core/cpu_arm.c,$(CORE_TEST_SOURCES))
$(BUILD_DIR)/test/core/cpu_edges: TEST_LIBS = $(LIBS)
$(BUILD_DIR)/test/memory/bus_dma_backup: TEST_EXTRA = $(CORE_TEST_SOURCES)
$(BUILD_DIR)/test/memory/bus_dma_backup: TEST_LIBS = $(LIBS)
$(BUILD_DIR)/test/apu/audio_queue: TEST_EXTRA = $(filter-out src/apu/apu.c,$(wildcard src/apu/*.c))

$(BUILD_DIR)/test/%: test/%.c $(SOURCES) $(shell find src -name '*.h')
	@mkdir -p $(dir $@)
	$(CC) $(TEST_CFLAGS) $< $(TEST_EXTRA) $(TEST_LDFLAGS) $(TEST_LIBS) -o $@

.PHONY: test test-sanitize
test: $(TEST_BINS)
	@set -e; for test_bin in $(TEST_BINS); do ./$$test_bin; done

test-sanitize:
	$(MAKE) test BUILD_DIR=build/sanitize TEST_SANITIZERS='-fsanitize=undefined -fno-sanitize-recover=all'

.PHONY: test-audio-thread
test-audio-thread:
	$(MAKE) $(BUILD_DIR)/thread/test/apu/audio_queue BUILD_DIR=$(BUILD_DIR)/thread TEST_SANITIZERS='-fsanitize=thread'
	./$(BUILD_DIR)/thread/test/apu/audio_queue
