# Necronomicon: a CLAP synthesizer for the Akai MPC Sample (64-bit ARM Linux, Cortex-A55).
# Build inside a Linux arm64 image with ./build.sh, which runs `make all test`.
#   make            build/Necronomicon.clap
#   make test       the engine's own checks (tests/unit.cpp), the tests against the built plug-in (tests/host.cpp)
#                   and the sound's fingerprint (tests/fingerprint.cpp: the output to the bit, against
#                   tests/fingerprint.txt)
#   make bench      build/bench: renders a busy pattern; tools/bench.sh counts its instructions
#   make sanitize   the unit and host tests against a build with AddressSanitizer and UBSan
# The SP-16 edition (in the sp16-toolchain image: NECRONOMICON_IMAGE=sp16-toolchain:gcc11-egl ./build.sh sp16-test):
#   make sp16                    build/Necronomicon-sp16.clap, for the Pioneer TORAIZ SP-16 (ARMv7, Cortex-A9)
#   make sp16-test               its glibc check, then under qemu-arm the engine's checks, the host tests, the SP-16
#                                page's tests (captures in build/sp16/) and the fingerprint (tests/fingerprint-sp16.txt)
#   make sp16-preview            an arm64 Linux copy for the DriftOS desktop preview
#   make sp16-fingerprint-update the SP-16 hashes after a change meant to change the sound
CXX ?= g++
OUT := build
WARN := -Wall -Wextra -Werror
# The MPC's cores. -ffp-contract=fast lets the compiler fuse multiply-adds; nothing here relies on IEEE errno,
# traps or exceptions.
OPT := -O3 -mcpu=cortex-a55 -ffp-contract=fast -fno-math-errno -fno-trapping-math
CXXFLAGS := -std=c++17 $(OPT) $(WARN) -fno-exceptions -fno-rtti -fvisibility=hidden -fPIC -Ithird_party/clap/include -Isrc
# Only clap_entry is exported; libstdc++ and libgcc are linked in so the MPC needs nothing beyond libc and libm. -s
# leaves out the symbol table (the code is the same; the exported clap_entry stays).
LDFLAGS := -shared -s -static-libgcc -static-libstdc++ -Wl,--gc-sections -Wl,-z,now -Wl,-O1 -Wl,--version-script=src/exports.map

SOURCES := src/necronomicon.cpp
HEADERS := $(wildcard src/*.h src/ui/*.h)
ART := $(OUT)/ui/liquid_art.h
CXXFLAGS += -I$(OUT)/ui

.DELETE_ON_ERROR:

.PHONY: all test bench clean fingerprint-update sanitize
all: $(OUT)/Necronomicon.clap

$(ART): tools/liquid_art.py assets/liquid-light/title-mask.pgm assets/liquid-light/silver-thorn.ppm assets/liquid-light/slipstream-eye.ppm assets/liquid-light/controls.ppm
	@mkdir -p $(OUT)/ui
	python3 tools/liquid_art.py $@

$(OUT)/Necronomicon.clap: $(SOURCES) $(HEADERS) $(ART) src/exports.map Makefile
	@mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) $(SOURCES) $(LDFLAGS) -o $@

$(OUT)/unit: tests/unit.cpp $(HEADERS) Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 $(OPT) $(WARN) -Isrc tests/unit.cpp -o $@

$(OUT)/host: tests/host.cpp tests/wav.h tests/sp16_bank.h src/melodee_screen.h Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) -Ithird_party/clap/include tests/host.cpp -ldl -o $@

$(OUT)/fingerprint: tests/fingerprint.cpp tests/fingerprint_scenarios.h tests/sp16_bank.h Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) -Ithird_party/clap/include tests/fingerprint.cpp -ldl -o $@

test: $(OUT)/Necronomicon.clap $(OUT)/unit $(OUT)/host $(OUT)/fingerprint
	$(OUT)/unit
	$(OUT)/host $(OUT)/Necronomicon.clap $(OUT)
	$(OUT)/fingerprint $(OUT)/Necronomicon.clap tests/fingerprint.txt > /dev/null

# The sound's hashes after a change meant to change the sound (see tests/fingerprint.cpp).
fingerprint-update: $(OUT)/Necronomicon.clap $(OUT)/fingerprint
	$(OUT)/fingerprint $(OUT)/Necronomicon.clap > tests/fingerprint.txt

# The unit and host tests against a build with AddressSanitizer and UBSan (any error stops it), in build/san/.
SAN := -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g -O1
sanitize: $(ART) $(SOURCES) $(HEADERS) tests/host.cpp tests/unit.cpp tests/wav.h src/melodee_screen.h Makefile
	@mkdir -p $(OUT)/san
	$(CXX) -std=c++17 $(SAN) -mcpu=cortex-a55 $(WARN) -fPIC -shared -Ithird_party/clap/include -Isrc -I$(OUT)/ui $(SOURCES) -o $(OUT)/san/Necronomicon.clap
	$(CXX) -std=c++17 $(SAN) $(WARN) -Isrc tests/unit.cpp -o $(OUT)/san/unit
	$(CXX) -std=c++17 $(SAN) $(WARN) -Ithird_party/clap/include tests/host.cpp -ldl -o $(OUT)/san/host
	$(OUT)/san/unit
	$(OUT)/san/host $(OUT)/san/Necronomicon.clap $(OUT)/san

# The SP-16 edition: the same sources with NECRONOMICON_SP16, built for the unit's Cortex-A9 (softfp, NEON) with
# sp16plugins 0.2's toolchain. Test programs carry libstdc++ and libgcc and run under qemu-arm on the unit's libraries.
SP16_VERSION := 0.3.3-sp16.5
SP16_CXX ?= arm-linux-gnueabi-g++
SP16_OPT := -O3 -march=armv7-a -mtune=cortex-a9 -mfpu=neon -mfloat-abi=softfp -ffp-contract=fast -fno-math-errno -fno-trapping-math
SP16_FLAGS := -DNECRONOMICON_SP16 -DNECRONOMICON_VERSION='"$(SP16_VERSION)"' -Ithird_party/sp16plugins
SP16_ART := $(OUT)/ui/orbits.h
$(SP16_ART): tools/sp16_orbits.py assets/liquid-light/silver-thorn.ppm assets/liquid-light/controls.ppm
	@mkdir -p $(OUT)/ui
	python3 tools/sp16_orbits.py $@

SP16_HEADERS := $(HEADERS) $(SP16_ART) $(ART) $(wildcard third_party/sp16plugins/sixteen/*.h)
SP16_RUN ?= qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot
SP16_TEST_FLAGS := -std=c++17 -O2 $(WARN) -Wno-psabi -Ithird_party/clap/include
SP16_STATIC := -static-libstdc++ -static-libgcc

.PHONY: sp16 sp16-test sp16-sanitize sp16-preview sp16-fingerprint-update
sp16: $(OUT)/Necronomicon-sp16.clap
sp16-preview: $(OUT)/preview/data/driftos/Plugins/Necronomicon.clap

$(OUT)/Necronomicon-sp16.clap: $(SOURCES) $(SP16_HEADERS) src/exports.map Makefile
	@mkdir -p $(OUT)
	$(SP16_CXX) $(subst $(OPT),$(SP16_OPT),$(CXXFLAGS)) $(SP16_FLAGS) $(SOURCES) $(LDFLAGS) -o $@

$(OUT)/preview/data/driftos/Plugins/Necronomicon.clap: $(SOURCES) $(SP16_HEADERS) src/exports.map Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(SP16_FLAGS) $(SOURCES) $(LDFLAGS) -o $@

$(OUT)/sp16-unit: tests/unit.cpp $(HEADERS) Makefile
	@mkdir -p $(OUT)
	$(SP16_CXX) -std=c++17 $(SP16_OPT) $(WARN) -Wno-psabi -DNECRONOMICON_SP16 -Isrc tests/unit.cpp $(SP16_STATIC) -o $@

$(OUT)/sp16-host: tests/host.cpp tests/wav.h tests/sp16_bank.h src/melodee_screen.h Makefile
	@mkdir -p $(OUT)
	$(SP16_CXX) $(SP16_TEST_FLAGS) tests/host.cpp $(SP16_STATIC) -ldl -o $@

$(OUT)/sp16-panel: tests/sp16.cpp tests/png.h $(SP16_HEADERS) Makefile
	@mkdir -p $(OUT)
	$(SP16_CXX) $(SP16_TEST_FLAGS) -DNECRONOMICON_SP16 -Ithird_party/sp16plugins -Isrc -I$(OUT)/ui tests/sp16.cpp $(SP16_STATIC) -ldl -o $@

$(OUT)/sp16-fingerprint: tests/fingerprint.cpp tests/fingerprint_scenarios.h tests/sp16_bank.h Makefile
	@mkdir -p $(OUT)
	$(SP16_CXX) $(SP16_TEST_FLAGS) tests/fingerprint.cpp $(SP16_STATIC) -ldl -o $@

sp16-test: $(OUT)/Necronomicon-sp16.clap $(OUT)/sp16-unit $(OUT)/sp16-host $(OUT)/sp16-panel $(OUT)/sp16-fingerprint
	@mkdir -p $(OUT)/sp16
	sp16-check-glibc $(OUT)/Necronomicon-sp16.clap
	$(SP16_RUN) $(OUT)/sp16-unit
	$(SP16_RUN) $(OUT)/sp16-host $(OUT)/Necronomicon-sp16.clap $(OUT)/sp16
	$(SP16_RUN) $(OUT)/sp16-panel $(OUT)/Necronomicon-sp16.clap $(OUT)/sp16
	$(SP16_RUN) $(OUT)/sp16-fingerprint $(OUT)/Necronomicon-sp16.clap tests/fingerprint-sp16.txt > $(OUT)/sp16/fingerprint.log

sp16-sanitize: $(SOURCES) $(SP16_HEADERS) tests/host.cpp tests/unit.cpp tests/sp16.cpp tests/wav.h tests/png.h src/melodee_screen.h Makefile
	@mkdir -p $(OUT)/sp16-san
	$(CXX) -std=c++17 $(SAN) $(WARN) -fPIC -shared -Ithird_party/clap/include -Isrc -I$(OUT)/ui $(SP16_FLAGS) $(SOURCES) -o $(OUT)/sp16-san/Necronomicon-sp16.clap
	$(CXX) -std=c++17 $(SAN) $(WARN) -Isrc $(SP16_FLAGS) tests/unit.cpp -o $(OUT)/sp16-san/unit
	$(CXX) -std=c++17 $(SAN) $(WARN) -Ithird_party/clap/include tests/host.cpp -ldl -o $(OUT)/sp16-san/host
	$(CXX) -std=c++17 $(SAN) $(WARN) -Ithird_party/clap/include -DNECRONOMICON_SP16 -Ithird_party/sp16plugins -Isrc -I$(OUT)/ui tests/sp16.cpp -ldl -o $(OUT)/sp16-san/panel
	$(OUT)/sp16-san/unit
	$(OUT)/sp16-san/host $(OUT)/sp16-san/Necronomicon-sp16.clap $(OUT)/sp16-san
	$(OUT)/sp16-san/panel $(OUT)/sp16-san/Necronomicon-sp16.clap $(OUT)/sp16-san

# The bench as the SP-16 edition, at fixed addresses for tools/bench-sp16.sh's markers.
$(OUT)/sp16/bench: tests/bench.cpp $(SOURCES) $(SP16_HEADERS) Makefile
	@mkdir -p $(OUT)/sp16
	$(SP16_CXX) -std=c++17 $(SP16_OPT) $(WARN) -Wno-psabi -fno-exceptions -fno-rtti -no-pie -DNECRONOMICON_BENCH_MARKERS $(SP16_FLAGS) \
		-Ithird_party/clap/include -Isrc -I$(OUT)/ui tests/bench.cpp $(SP16_STATIC) -o $@

sp16-fingerprint-update: $(OUT)/Necronomicon-sp16.clap $(OUT)/sp16-fingerprint
	$(SP16_RUN) $(OUT)/sp16-fingerprint $(OUT)/Necronomicon-sp16.clap > tests/fingerprint-sp16.txt

$(OUT)/bench: $(ART) tests/bench.cpp $(SOURCES) $(HEADERS) Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 $(OPT) $(WARN) -g -Ithird_party/clap/include -Isrc -I$(OUT)/ui tests/bench.cpp -o $@

bench: $(OUT)/bench

clean:
	rm -rf $(OUT)
