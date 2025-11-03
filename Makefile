CC = emcc
CXX = em++

SKIA_DIR = skia-builder/build
INCLUDE_DIRS = -I. -I$(SKIA_DIR)/include
LIBS_DIRS = -L$(SKIA_DIR)/wasm/lib/Release
SKIA_LIBS = -lskia -lskottie -lskparagraph -lsksg -lskshaper -lskunicode_core -lskunicode_icu -lsvg
EMCC_FLAGS = -v \
	-O3 \
	-sASYNCIFY \
	-sALLOW_MEMORY_GROWTH=1 \
	--use-port=contrib.glfw3 \
	--use-port=emdawnwebgpu \
	--emrun

all:
	$(CXX) main.cpp -o build/app.html $(INCLUDE_DIRS) $(LIBS_DIRS) $(SKIA_LIBS) $(EMCC_FLAGS)

run:
	emrun --no_browser --port 8088 build/app.html

clean:
	rm -rf build/*