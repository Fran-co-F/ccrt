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
	rm -rf build ccrt dist

.PHONY: clean win android web

# Windows x86_64 con MinGW: antes, tools/deps.sh win64 (SDL3 y FFmpeg mínimo en third_party/win64).
# Queda en dist/win64/: ccrt.exe + SDL3.dll. Sin shaderc: filtros lineal y cercano.
WIN = third_party/win64
WIN_CC = x86_64-w64-mingw32-gcc
WIN_CFLAGS = -O2 -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation \
             -I$(WIN)/sdl/x86_64-w64-mingw32/include -I$(WIN)/include
WIN_LIBS = -L$(WIN)/sdl/x86_64-w64-mingw32/lib -L$(WIN)/lib -lavformat -lavcodec -lswresample -lavutil \
           -lSDL3 -lws2_32 -lbcrypt -lm -static-libgcc -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic
WIN_OBJ = $(SRC:src/%.c=build/win64/%.o)

win: dist/win64/ccrt.exe

dist/win64/ccrt.exe: $(WIN_OBJ) build/win64/ccrt.res.o
	mkdir -p dist/win64
	$(WIN_CC) -mwindows -o $@ $^ $(WIN_LIBS)
	cp $(WIN)/sdl/x86_64-w64-mingw32/bin/SDL3.dll dist/win64/

build/win64/%.o: src/%.c $(wildcard src/*.h) | build/win64
	$(WIN_CC) $(WIN_CFLAGS) -c -o $@ $<

build/win64/ccrt.res.o: win/ccrt.rc win/ccrt.manifest win/ccrt.ico | build/win64
	x86_64-w64-mingw32-windres -I win -O coff -o $@ $<

build/win64:
	mkdir -p build/win64

# Android (arm64-v8a y x86_64): antes, tools/deps.sh android; ANDROID_NDK_HOME y ANDROID_HOME como en
# tools/local.sh.example. Queda en dist/android/ccrt.apk, firmada con una clave de prueba local.
AND = third_party/android
AND_API = 24
AND_TC = $(ANDROID_NDK_HOME)/toolchains/llvm/prebuilt/linux-x86_64/bin
AND_BT = $(ANDROID_HOME)/build-tools/35.0.0
AND_JAR = $(ANDROID_HOME)/platforms/android-35/android.jar
AND_ABIS = arm64-v8a x86_64
AND_CC_arm64-v8a = $(AND_TC)/aarch64-linux-android$(AND_API)-clang
AND_CC_x86_64 = $(AND_TC)/x86_64-linux-android$(AND_API)-clang
AND_CFLAGS = -O2 -fPIC -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation \
             -I$(AND)/sdl/prefab/modules/SDL3-Headers/include
AND_KEY = $(AND)/debug.keystore

define AND_ABI
build/android/$(1)/%.o: src/%.c $(wildcard src/*.h)
	@mkdir -p $$(@D)
	$(AND_CC_$(1)) $(AND_CFLAGS) -I$(AND)/$(1)/include -c -o $$@ $$<

build/android/apk/lib/$(1)/libmain.so: $(SRC:src/%.c=build/android/$(1)/%.o)
	@mkdir -p $$(@D)
	$(AND_CC_$(1)) -shared -o $$@ $$^ -L$(AND)/sdl/prefab/modules/SDL3-shared/libs/android.$(1) -L$(AND)/$(1)/lib \
	    -lavformat -lavcodec -lswresample -lavutil -lSDL3 -lm -llog -Wl,-z,max-page-size=16384 -Wl,-Bsymbolic
	cp $(AND)/sdl/prefab/modules/SDL3-shared/libs/android.$(1)/libSDL3.so $$(@D)/
endef
$(foreach abi,$(AND_ABIS),$(eval $(call AND_ABI,$(abi))))

android: dist/android/ccrt.apk

$(AND_KEY):
	keytool -genkeypair -keystore $@ -storepass android -keypass android -alias ccrt -keyalg RSA \
	    -keysize 2048 -validity 10000 -dname "CN=ccrt"

dist/android/ccrt.apk: $(AND_ABIS:%=build/android/apk/lib/%/libmain.so) android/AndroidManifest.xml $(AND_KEY) \
                       $(shell find android/res -type f)
	rm -rf build/android/dex build/android/*.apk build/android/res.zip
	mkdir -p build/android/dex dist/android
	$(AND_BT)/aapt2 compile --dir android/res -o build/android/res.zip
	$(AND_BT)/aapt2 link -o build/android/base.apk --manifest android/AndroidManifest.xml -I $(AND_JAR) \
	    --min-sdk-version $(AND_API) --target-sdk-version 35 build/android/res.zip
	$(AND_BT)/d8 --release --min-api $(AND_API) --lib $(AND_JAR) --output build/android/dex $(AND)/sdl/classes.jar
	cd build/android/dex && zip -q ../base.apk classes.dex
	cd build/android/apk && zip -q -r ../base.apk lib
	$(AND_BT)/zipalign -f 4 build/android/base.apk build/android/alineada.apk
	$(AND_BT)/apksigner sign --ks $(AND_KEY) --ks-pass pass:android --ks-key-alias ccrt --out $@ build/android/alineada.apk

# Navegador: antes, tools/deps.sh web; emcc en el PATH (third_party/emsdk/emsdk_env.sh). Queda en
# dist/web/ (index.html, ccrt.js, ccrt.wasm), para servir con cualquier servidor estático.
WEB = third_party/web
EMCC ?= emcc
WEB_CFLAGS = -O2 -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -sUSE_SDL=3 -I$(WEB)/include
WEB_OBJ = $(SRC:src/%.c=build/web/%.o)

web: dist/web/ccrt.js

build/web/%.o: src/%.c $(wildcard src/*.h)
	@mkdir -p $(@D)
	$(EMCC) $(WEB_CFLAGS) -c -o $@ $<

# ASYNCIFY: plat_leer espera los pedazos de archivo que da el navegador (web/pre.js)
dist/web/ccrt.js: $(WEB_OBJ) web/pre.js web/index.html
	@mkdir -p $(@D)
	$(EMCC) -O2 -o $@ $(WEB_OBJ) -L$(WEB)/lib -lavformat -lavcodec -lswresample -lavutil -sUSE_SDL=3 \
	    -sASYNCIFY -sASYNCIFY_STACK_SIZE=1048576 -sSTACK_SIZE=8MB -sALLOW_MEMORY_GROWTH -sMAXIMUM_MEMORY=4GB \
	    -sINVOKE_RUN=0 -sEXIT_RUNTIME=0 -lidbfs.js --pre-js web/pre.js
	cp web/index.html dist/web/
