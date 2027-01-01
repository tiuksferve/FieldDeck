# Testes da camada portátil no Linux: make -C tests/host test
CXX ?= g++
CXXFLAGS = -std=gnu++17 -O1 -g -Wall -Wextra -Wno-unused-parameter -I../../src -I../../lib/ed25519/src -fsanitize=address,undefined
PROTO = ../../src/mesh/meshproto.cpp ../../src/app/config.cpp
SRC = $(PROTO) ../../src/mesh/pki.cpp ../../src/mesh/router.cpp ../../src/app/automations.cpp ../../src/app/nodedb.cpp \
      ../../src/app/messages.cpp ../../src/app/metrics.cpp ../../src/app/persist.cpp
PY ?= $(HOME)/.venvs/pio/bin/python
# Python com o pacote "meshcore" (pip install meshcore) para o teste do Companion.
MCPY ?= $(PY)

all: meshtool unit_tests mc_tests mc_config_tests phone_sim mc_phone_sim gesture_tests mapper_tests ham_tests voice_tests airguard_tests blebonds_tests config_nvs_tests nvsroom_tests

meshtool: meshtool.cpp $(PROTO) $(wildcard ../../src/*/*.h)
	$(CXX) $(CXXFLAGS) -o $@ meshtool.cpp $(PROTO) -lmbedcrypto

# mc_c.a: lib/ed25519 em C (Curve25519 da PKI do Meshtastic e Ed25519 do MeshCore).
unit_tests: unit_tests.cpp $(SRC) $(wildcard ../../src/*/*.h) mc_c.a
	$(CXX) $(CXXFLAGS) -o $@ unit_tests.cpp $(SRC) mc_c.a -lmbedcrypto

# PhoneAPI: o protocolo da app Meshtastic por TCP, testado com a biblioteca Python oficial.
phone_sim: phone_sim.cpp $(SRC) ../../src/mesh/phoneapi.cpp $(wildcard ../../src/*/*.h) mc_c.a
	$(CXX) $(CXXFLAGS) -o $@ phone_sim.cpp $(SRC) ../../src/mesh/phoneapi.cpp mc_c.a -lmbedcrypto

test: all
	./gesture_tests
	ASAN_OPTIONS=detect_leaks=0 ./unit_tests
	$(PY) -I test_interop.py
	ASAN_OPTIONS=detect_leaks=0 ./mc_tests
	ASAN_OPTIONS=detect_leaks=0 ./mc_config_tests
	ASAN_OPTIONS=detect_leaks=0 ./mapper_tests
	./ham_tests
	./airguard_tests
	./blebonds_tests
	./config_nvs_tests
	./nvsroom_tests
	ASAN_OPTIONS=detect_leaks=0 ./voice_tests
	$(PY) -I test_phoneapi.py ./phone_sim
	@if $(MCPY) -I -c "import meshcore" 2>/dev/null; then $(MCPY) -I test_companion.py ./mc_phone_sim; \
	 else echo "test_companion.py saltado: falta o pacote meshcore (MCPY=… com pip install meshcore)"; fi

clean:
	rm -f meshtool unit_tests mc_tests mc_config_tests phone_sim mc_phone_sim gesture_tests mapper_tests ham_tests voice_tests airguard_tests blebonds_tests config_nvs_tests nvsroom_tests sim/screenshots sim/screenshots_mc sim/screenshots_mapper sim/screenshots_radio sim/screenshots_voice sim/lgfx_c.a mc_c.a c2.a

# Capturas de ecrã: o ui.cpp verdadeiro desenhado num sprite LovyanGFX em memória.
LGFX = ../../.pio/libdeps/tdeck/LovyanGFX/src
LGFX_SRC = $(LGFX)/lgfx/v1/lgfx_v1.cpp $(LGFX)/lgfx/v1/LGFXBase.cpp $(LGFX)/lgfx/v1/lgfx_fonts.cpp \
           $(LGFX)/lgfx/v1/lgfx_v1_panel.cpp $(LGFX)/lgfx/v1/lgfx_v1_platforms.cpp $(LGFX)/lgfx/v1/lgfx_v1_touch.cpp \
           $(wildcard $(LGFX)/lgfx/v1/misc/*.cpp)
LGFX_C = $(wildcard $(LGFX)/lgfx/utility/*.c) $(wildcard $(LGFX)/lgfx/Fonts/efont/*.c) $(LGFX)/lgfx/Fonts/IPA/lgfx_font_japan.c
SIMFLAGS = -std=gnu++17 -O1 -g -w -DLGFX_LINUX_FB -DUI_LAYOUT_CHECK -Isim/stub -I../../src -I$(LGFX) -I../../lib/ed25519/src

sim/lgfx_c.a: $(LGFX_C)
	mkdir -p sim/obj && cd sim/obj && $(CC) -O1 -w -c -DLGFX_LINUX_FB -I../../$(LGFX) $(addprefix ../../,$(LGFX_C))
	ar rcs $@ sim/obj/*.o && rm -rf sim/obj

sim/screenshots: sim/screenshots.cpp ../../src/ui/ui.cpp ../../src/ui/specview.h ../../src/app/spectrum.cpp $(SRC) $(wildcard ../../src/*/*.h) sim/lgfx_c.a mc_c.a
	$(CXX) $(SIMFLAGS) -o $@ sim/screenshots.cpp ../../src/ui/ui.cpp ../../src/app/spectrum.cpp $(SRC) $(LGFX_SRC) sim/lgfx_c.a mc_c.a -lmbedcrypto -lz -lpthread

screenshots: sim/screenshots
	cd sim && rm -rf out && ./screenshots

# MeshCore: o código oficial (lib/MeshCore) + a nossa app (src/mc) no Linux.
MCLIB = ../../lib/MeshCore/src
CRYPTO = ../../.pio/libdeps/tdeck-meshcore/Crypto
B64 = ../../.pio/libdeps/tdeck-meshcore/base64/src
MC_SRC = $(wildcard $(MCLIB)/*.cpp) $(wildcard $(MCLIB)/helpers/*.cpp) ../../src/mc/mc_node.cpp ../../src/mc/mc_config.cpp \
         ../../src/app/persist.cpp $(filter-out $(CRYPTO)/RNG.cpp $(CRYPTO)/NoiseSource.cpp $(CRYPTO)/AESEsp32.cpp,$(wildcard $(CRYPTO)/*.cpp))
MCDEFS = -include sim/stub/mc_compat.h -DMD_MESHCORE -DMAX_CONTACTS=200 -DMAX_GROUP_CHANNELS=8
MCINC = -Isim/stub -I../../src -I$(MCLIB) -I../../lib/ed25519/src -I$(CRYPTO) -I$(B64)

mc_c.a: $(wildcard ../../lib/ed25519/src/*.c)
	mkdir -p obj_ed && cd obj_ed && $(CC) -O1 -w -c $(addprefix ../,$(wildcard ../../lib/ed25519/src/*.c))
	ar rcs $@ obj_ed/*.o && rm -rf obj_ed

mc_tests: mc_tests.cpp mc_sim.h $(MC_SRC) $(wildcard ../../src/mc/*.h) mc_c.a sim/stub/rng_stub.cpp
	$(CXX) -std=gnu++17 -O1 -g -w -fsanitize=address,undefined $(MCDEFS) $(MCINC) -o $@ mc_tests.cpp $(MC_SRC) sim/stub/rng_stub.cpp mc_c.a

# Definições do MeshCore num NVS simulado (nvs_stub/): conversões e NVS cheio.
mc_config_tests: mc_config_tests.cpp nvs_stub/Preferences.h ../../src/mc/mc_config.cpp ../../src/mc/mc_config.h mc_c.a
	$(CXX) -std=gnu++17 -O1 -g -w -fsanitize=address,undefined $(MCDEFS) -DMC_NVS_TEST -Invs_stub $(MCINC) -o $@ mc_config_tests.cpp ../../src/mc/mc_config.cpp $(MCLIB)/Utils.cpp $(filter-out $(CRYPTO)/RNG.cpp $(CRYPTO)/NoiseSource.cpp $(CRYPTO)/AESEsp32.cpp,$(wildcard $(CRYPTO)/*.cpp)) sim/stub/rng_stub.cpp mc_c.a

# Companion: o protocolo da app MeshCore por TCP, testado com a biblioteca Python oficial.
mc_phone_sim: mc_phone_sim.cpp mc_sim.h $(MC_SRC) ../../src/mc/mc_companion.cpp $(wildcard ../../src/mc/*.h) mc_c.a
	$(CXX) -std=gnu++17 -O1 -g -w -fsanitize=address,undefined $(MCDEFS) $(MCINC) -o $@ mc_phone_sim.cpp $(MC_SRC) \
	  ../../src/mc/mc_companion.cpp sim/stub/rng_stub.cpp mc_c.a

# Capturas da interface MeshCore (rede simulada com o código oficial do MeshCore).
sim/screenshots_mc: sim/screenshots_mc.cpp ../../src/app/appinfo.h mc_sim.h ../../src/mc/ui_mc.cpp ../../src/ui/specview.h ../../src/ui/kit.h ../../src/ui/bootanim.h $(MC_SRC) \
                    $(wildcard ../../src/mc/*.h) sim/lgfx_c.a mc_c.a
	$(CXX) $(SIMFLAGS) $(MCDEFS) $(MCINC) -o $@ sim/screenshots_mc.cpp $(MC_SRC) ../../src/app/spectrum.cpp sim/stub/rng_stub.cpp \
	  $(LGFX_SRC) sim/lgfx_c.a mc_c.a -lz -lpthread

screenshots-mc: sim/screenshots_mc
	cd sim && rm -rf out-mc && ./screenshots_mc

gesture_tests: gesture_tests.cpp ../../src/ui/gesture.h
	$(CXX) -std=gnu++17 -O1 -g -Wall -fsanitize=address,undefined -I../../src -o $@ gesture_tests.cpp

# Cobertura: as duas pilhas (Meshtastic e MeshCore) no mesmo programa, como no T-Deck.
MAPPER_SRC = ../../src/mapper/cov.cpp ../../src/mapper/engine.cpp ../../src/app/spectrum.cpp ../../src/mapper/net_mt.cpp ../../src/mapper/net_mc.cpp
MAPDEFS = -include sim/stub/mc_compat.h -DMD_MAPPER -DMAX_CONTACTS=200 -DMAX_GROUP_CHANNELS=8
mapper_tests: mapper_tests.cpp mc_sim.h $(MAPPER_SRC) $(SRC) $(MC_SRC) $(wildcard ../../src/*/*.h) mc_c.a
	$(CXX) -std=gnu++17 -O1 -g -w -fsanitize=address,undefined $(MAPDEFS) $(MCINC) -o $@ mapper_tests.cpp \
	  $(MAPPER_SRC) $(sort $(SRC) $(MC_SRC)) sim/stub/rng_stub.cpp mc_c.a -lmbedcrypto

# Capturas da Cobertura (as duas redes simuladas).
sim/screenshots_mapper: sim/screenshots_mapper.cpp mc_sim.h ../../src/mapper/ui_map.cpp ../../src/ui/kit.h ../../src/ui/bootanim.h $(MAPPER_SRC) \
                        $(SRC) $(MC_SRC) $(wildcard ../../src/*/*.h) sim/lgfx_c.a mc_c.a
	$(CXX) $(SIMFLAGS) $(MAPDEFS) $(MCINC) -I$(LGFX) -DLGFX_LINUX_FB -o $@ sim/screenshots_mapper.cpp $(MAPPER_SRC) \
	  $(sort $(SRC) $(MC_SRC)) sim/stub/rng_stub.cpp $(LGFX_SRC) sim/lgfx_c.a mc_c.a -lz -lpthread -lmbedcrypto

screenshots-map: sim/screenshots_mapper
	cd sim && rm -rf out-map && ./screenshots_mapper

# Rádio: locator, Sol e Lua, satélites (SGP4 da biblioteca hopperpop/Sgp4, descarregada pelo pio), registo…
# (pio run -e tdeck-radio uma vez antes, para haver a biblioteca em .pio/libdeps)
SGP4 = ../../.pio/libdeps/tdeck-radio/Sgp4/src
SGP4_SRC = $(SGP4)/sgp4unit.cpp $(SGP4)/sgp4ext.cpp $(SGP4)/sgp4io.cpp
HAM_SRC = $(filter-out ../../src/ham/ham_main.cpp ../../src/ham/ham_config.cpp ../../src/ham/ui_ham.cpp,$(wildcard ../../src/ham/*.cpp))
# Duty cycle (hw/airguard) entre arranques, com NVS e relógio simulados.
airguard_tests: airguard_tests.cpp nvs_stub/Preferences.h ../../src/hw/airguard.cpp ../../src/hw/airguard.h ../../src/app/airledger.h
	$(CXX) -std=gnu++17 -O1 -g -w -fsanitize=address,undefined -Invs_stub -I../../src -o $@ airguard_tests.cpp

nvsroom_tests: nvsroom_tests.cpp nvs_sim/nvs.h ../../src/hw/nvsroom.h
	$(CXX) $(CXXFLAGS) -Invs_sim -o $@ nvsroom_tests.cpp

config_nvs_tests: config_nvs_tests.cpp nvs_stub/Preferences.h ../../src/app/config.cpp ../../src/app/config.h ../../src/app/nvspack.h
	$(CXX) $(CXXFLAGS) -DCFG_NVS_TEST -DMD_MT_NVS_NS_T='"fd-meshtastic"' -Invs_stub -o $@ config_nvs_tests.cpp ../../src/app/config.cpp ../../src/mesh/meshproto.cpp -lmbedcrypto

blebonds_tests: blebonds_tests.cpp nvs_stub/Preferences.h ../../src/hw/blebonds.h ../../src/hw/blerpa.h
	$(CXX) $(CXXFLAGS) -Invs_stub -o $@ blebonds_tests.cpp -lmbedcrypto

ham_tests: ham_tests.cpp $(HAM_SRC) $(wildcard ../../src/ham/*.h)
	$(CXX) $(CXXFLAGS) -I$(SGP4) -o $@ ham_tests.cpp $(HAM_SRC) $(SGP4_SRC)

sim/screenshots_radio: sim/screenshots_radio.cpp ../../src/ham/ui_ham.cpp ../../src/ui/kit.h ../../src/ui/bootanim.h $(HAM_SRC) \
                       $(wildcard ../../src/ham/*.h) sim/lgfx_c.a
	$(CXX) $(SIMFLAGS) -I$(SGP4) -fsanitize=address -o $@ sim/screenshots_radio.cpp $(HAM_SRC) $(SGP4_SRC) \
	  $(LGFX_SRC) sim/lgfx_c.a -lz -lpthread

screenshots-radio: sim/screenshots_radio
	cd sim && rm -rf out-radio && ASAN_OPTIONS=detect_leaks=0 ./screenshots_radio

# Voz: o Codec2 (sh123/esp32_codec2, descarregado pelo pio) só com o codec de voz.
# (pio pkg install -e tdeck-voice uma vez antes, para haver a biblioteca em .pio/libdeps)
C2 = ../../.pio/libdeps/tdeck-voice/esp32_codec2/src
C2_FILES = codebook codebookd codebookge codebookjmv codebookjvm codebooklspmelvq codebookmel codebooknewamp1 \
           codebooknewamp1_energy codebooknewamp2 codebooknewamp2_energy codec2 codec2_fft kiss_fft kiss_fftr lpc lsp \
           mbest newamp1 newamp2 nlp pack phase postfilter quantise sine interp phi0 lpcnet_freq codec2_fifo memtools
c2.a: $(addprefix $(C2)/,$(addsuffix .c,$(C2_FILES)))
	mkdir -p obj_c2 && cd obj_c2 && $(CC) -O2 -w -c -I../$(C2) $(addprefix ../$(C2)/,$(addsuffix .c,$(C2_FILES)))
	ar rcs $@ obj_c2/*.o && rm -rf obj_c2

VOICE_SRC = ../../src/voice/vproto.cpp ../../src/voice/engine.cpp
voice_tests: voice_tests.cpp $(VOICE_SRC) $(wildcard ../../src/voice/*.h) c2.a
	$(CXX) $(CXXFLAGS) -I$(C2) -o $@ voice_tests.cpp $(VOICE_SRC) c2.a -lmbedcrypto -lm

# Capturas da Voz: dois T-Deck simulados com o motor e o Codec2 verdadeiros.
sim/screenshots_voice: sim/screenshots_voice.cpp ../../src/voice/ui_voice.cpp ../../src/voice/voice_config.cpp ../../src/ui/kit.h \
                       ../../src/ui/bootanim.h $(VOICE_SRC) $(wildcard ../../src/voice/*.h) sim/lgfx_c.a c2.a
	$(CXX) $(SIMFLAGS) -I$(C2) -fsanitize=address -o $@ sim/screenshots_voice.cpp ../../src/voice/voice_config.cpp $(VOICE_SRC) \
	  $(LGFX_SRC) sim/lgfx_c.a c2.a -lz -lpthread -lmbedcrypto

screenshots-voice: sim/screenshots_voice
	cd sim && rm -rf out-voice && ASAN_OPTIONS=detect_leaks=0 ./screenshots_voice

# Textos das ajudas ⓘ e dos avisos: todas as capturas das cinco apps, em português e em inglês, e todos
# os avisos escritos no código (tools/toast_texts.py).
# Falha se algum texto ficar cortado ou sair da caixa (linhas LAYOUT).
LAYOUT_SIMS = screenshots screenshots_mc screenshots_mapper screenshots_radio screenshots_voice
layout-check: $(addprefix sim/,$(LAYOUT_SIMS))
	@cd sim && (for l in "" 1; do test -n "$$l" && export FIELDDECK_LANG_EN=1; for s in $(LAYOUT_SIMS); do \
	  ASAN_OPTIONS=detect_leaks=0 ./$$s 2>&1 | grep '^LAYOUT' | sed "s/^/$$s$${l:+ (en)}: /"; \
	done; done; \
	  python3 ../../../tools/toast_texts.py > toasts.txt && LAYOUT_TOASTS=toasts.txt ASAN_OPTIONS=detect_leaks=0 ./screenshots_voice \
	  | grep '^LAYOUT' | sed 's/^/avisos: /') | sort -u | awk '{ print } END { print NR " textos que n\303\243o cabem"; exit NR > 0 }'
