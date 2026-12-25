CC     = gcc
CFLAGS = -std=c11 -Wall -Wextra -O2 $(shell pkg-config --cflags sdl2)
LIBS   = $(shell pkg-config --libs sdl2)

chip8: src/*.c
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)

clean:
	rm -f chip8
