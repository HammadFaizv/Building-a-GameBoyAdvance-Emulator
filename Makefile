TARGET = GameBoyAdvance

SRC_DIR   = src
BUILD_DIR = build
BIN_DIR   = bin

CC      = gcc
CFLAGS  = -std=c99 -g -Wall -Ofast -Isrc
LIBS    = -lSDL2

SOURCES = $(shell find $(SRC_DIR) -name '*.c')
OBJECTS = $(patsubst $(SRC_DIR)/%.c, $(BUILD_DIR)/%.o, $(SOURCES))

.PHONY: default all clean

default: $(BIN_DIR)/$(TARGET)
all: default

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BIN_DIR)/$(TARGET): $(OBJECTS)
	@mkdir -p $(BIN_DIR)
	$(CC) $(OBJECTS) -Wall -Ofast $(LIBS) -o $@

clean:
	-rm -rf $(BUILD_DIR)
	-rm -rf $(BIN_DIR)
