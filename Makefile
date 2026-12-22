PKGS = sdl3 libavformat libavcodec libswresample libavutil
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation
CFLAGS += $(shell pkg-config --cflags $(PKGS))
LDLIBS = $(shell pkg-config --libs $(PKGS)) -lm

SRC = $(wildcard src/*.c)
OBJ = $(SRC:src/%.c=build/%.o)

ccrt: $(OBJ)
	$(CC) -o $@ $^ $(LDLIBS)

build/%.o: src/%.c $(wildcard src/*.h) | build
	$(CC) $(CFLAGS) -c -o $@ $<

build:
	mkdir -p build

clean:
	rm -rf build ccrt

.PHONY: clean
