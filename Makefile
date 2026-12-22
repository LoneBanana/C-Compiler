CC     = gcc
CFLAGS = -Wall -Wextra -g -I$(HDR_DIR)

SRC_DIR = src
BIN_DIR = bin
HDR_DIR = headers

TARGET = $(BIN_DIR)/driver
SRCS   = $(wildcard $(SRC_DIR)/*.c)
HDRS   = $(wildcard $(HDR_DIR)/*.h)
OBJS   = $(SRCS:$(SRC_DIR)/%.c=$(BIN_DIR)/%.o)

all: $(TARGET)

# Link step: combine the object files into one executable
$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

# Compile step: src/foo.c becomes bin/foo.o
$(BIN_DIR)/%.o: $(SRC_DIR)/%.c $(HDRS) | $(BIN_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BIN_DIR):
	mkdir -p $@

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all clean

# Compile a program to Verilog and simulate it (needs Icarus Verilog):
#   make sim PROG=examples/primes.c
PROG ?= examples/primes.c
NAME = $(basename $(notdir $(PROG)))

sim: $(TARGET)
	$(TARGET) -o $(BIN_DIR)/$(NAME) $(PROG)
	iverilog -o $(BIN_DIR)/$(NAME).vvp verilog/tb.v $(BIN_DIR)/$(NAME).v
	vvp $(BIN_DIR)/$(NAME).vvp

.PHONY: sim

# Compare every program against the host compiler (see bench/run.py)
check: $(TARGET)
	python3 bench/run.py

.PHONY: check
