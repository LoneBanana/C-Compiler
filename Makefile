CC     = gcc
CFLAGS = -Wall -Wextra -g
TARGET = driver
OBJS   = driver.o trie.o

all: $(TARGET)

# Link step: combine the object files into one executable
$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

# Compile steps: each .c becomes a .o on its own
driver.o: driver.c trie.h
	$(CC) $(CFLAGS) -c $<

trie.o: trie.c trie.h
	$(CC) $(CFLAGS) -c $<

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all clean
