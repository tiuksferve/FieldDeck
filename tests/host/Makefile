# Testes da camada portátil no Linux: make -C tests/host test
CXX ?= g++
CXXFLAGS = -std=gnu++17 -O1 -g -Wall -Wextra -Wno-unused-parameter -I../../src -fsanitize=address,undefined
PROTO = ../../src/mesh/meshproto.cpp ../../src/app/config.cpp
SRC = $(PROTO) ../../src/mesh/router.cpp ../../src/app/automations.cpp ../../src/app/nodedb.cpp \
      ../../src/app/messages.cpp ../../src/app/metrics.cpp
PY ?= $(HOME)/.venvs/pio/bin/python

all: meshtool unit_tests

meshtool: meshtool.cpp $(PROTO) $(wildcard ../../src/*/*.h)
	$(CXX) $(CXXFLAGS) -o $@ meshtool.cpp $(PROTO) -lmbedcrypto

unit_tests: unit_tests.cpp $(SRC) $(wildcard ../../src/*/*.h)
	$(CXX) $(CXXFLAGS) -o $@ unit_tests.cpp $(SRC) -lmbedcrypto

test: all
	ASAN_OPTIONS=detect_leaks=0 ./unit_tests
	$(PY) -I test_interop.py

clean:
	rm -f meshtool unit_tests sim/screenshots sim/lgfx_c.a

# Capturas de ecrã: o ui.cpp verdadeiro desenhado num sprite LovyanGFX em memória.
LGFX = ../../.pio/libdeps/tdeck/LovyanGFX/src
LGFX_SRC = $(LGFX)/lgfx/v1/lgfx_v1.cpp $(LGFX)/lgfx/v1/LGFXBase.cpp $(LGFX)/lgfx/v1/lgfx_fonts.cpp \
           $(LGFX)/lgfx/v1/lgfx_v1_panel.cpp $(LGFX)/lgfx/v1/lgfx_v1_platforms.cpp $(LGFX)/lgfx/v1/lgfx_v1_touch.cpp \
           $(wildcard $(LGFX)/lgfx/v1/misc/*.cpp)
LGFX_C = $(wildcard $(LGFX)/lgfx/utility/*.c) $(wildcard $(LGFX)/lgfx/Fonts/efont/*.c) $(LGFX)/lgfx/Fonts/IPA/lgfx_font_japan.c
SIMFLAGS = -std=gnu++17 -O1 -g -w -DLGFX_LINUX_FB -Isim/stub -I../../src -I$(LGFX)

sim/lgfx_c.a: $(LGFX_C)
	mkdir -p sim/obj && cd sim/obj && $(CC) -O1 -w -c -DLGFX_LINUX_FB -I../../$(LGFX) $(addprefix ../../,$(LGFX_C))
	ar rcs $@ sim/obj/*.o && rm -rf sim/obj

sim/screenshots: sim/screenshots.cpp ../../src/ui/ui.cpp $(SRC) $(wildcard ../../src/*/*.h) sim/lgfx_c.a
	$(CXX) $(SIMFLAGS) -o $@ sim/screenshots.cpp ../../src/ui/ui.cpp $(SRC) $(LGFX_SRC) sim/lgfx_c.a -lmbedcrypto -lz -lpthread

screenshots: sim/screenshots
	cd sim && rm -rf out && ./screenshots
