PKGS = sdl3 libavformat libavcodec libswresample libavutil
# libshaderc es opcional: sin ella no hay filtros con shaders (bicúbico, Anime4K)
ifeq ($(shell pkg-config --exists shaderc && echo si),si)
PKGS += shaderc
CFLAGS_EXTRA = -DCCRT_SHADERC
endif
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation
CFLAGS += $(shell pkg-config --cflags $(PKGS)) $(CFLAGS_EXTRA)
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
