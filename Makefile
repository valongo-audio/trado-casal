# Thin wrapper around CMake + Ninja commands for Trado and Casal.
PLUGIN := $(HOME)/Library/Audio/Plug-Ins/VST3/Trado.vst3
PLUGIN_AU := $(HOME)/Library/Audio/Plug-Ins/Components/Trado MIDI.component
CASAL_PLUGIN := $(HOME)/Library/Audio/Plug-Ins/VST3/Casal.vst3
CASAL_PLUGIN_AU := $(HOME)/Library/Audio/Plug-Ins/Components/Casal MIDI.component
PLUGINVAL ?= /Applications/pluginval.app/Contents/MacOS/pluginval
VALONGO_BIN := $(HOME)/Library/Application Support/Valongo Audio/bin

.PHONY: all build build-universal package-trado-pkg release-pkg test validate validate-installed snapshot vital-presets surge-presets clean

all: build

# Build and install the VST3 (~/Library/Audio/Plug-Ins/VST3) and the AU MIDI FX (~/Library/Audio/Plug-Ins/Components).
# pazo-link and pazo-midi go to Valongo Audio/bin, by rename: overwriting a signed binary in place makes macOS kill it.
build:
	cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
	cmake --build build --target Trado_All TradoMIDI_All Casal_All CasalMIDI_All pazo_link pazo_midi
	mkdir -p "$(VALONGO_BIN)"
	cp build/pazo-link "$(VALONGO_BIN)/pazo-link.new"
	mv -f "$(VALONGO_BIN)/pazo-link.new" "$(VALONGO_BIN)/pazo-link"
	cp build/pazo-midi "$(VALONGO_BIN)/pazo-midi.new"
	mv -f "$(VALONGO_BIN)/pazo-midi.new" "$(VALONGO_BIN)/pazo-midi"

# Universal (x86_64 + arm64) plugins and CLI helpers for CI and releases.
# COPY_PLUGIN_AFTER_BUILD installs the plugins; helpers are installed into Valongo Audio/bin by atomic rename.
UNI_DIR := build-universal
BUILD_TYPE := Release
# -g keeps the debug map so tools/archive-dsyms.sh can make dSYMs (M1-33.4); it does not change the generated code.
DEBUG_INFO_FLAGS := -DCMAKE_C_FLAGS=-g -DCMAKE_CXX_FLAGS=-g -DCMAKE_OBJC_FLAGS=-g -DCMAKE_OBJCXX_FLAGS=-g
build-universal:
	cmake -S . -B $(UNI_DIR) -G Ninja -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) "-DCMAKE_OSX_ARCHITECTURES=x86_64;arm64" $(DEBUG_INFO_FLAGS)
	cmake --build $(UNI_DIR) --target Trado_All TradoMIDI_All Casal_All CasalMIDI_All pazo_link pazo_midi
	@for b in $(UNI_DIR)/*_artefacts/$(BUILD_TYPE)/*/*/Contents/MacOS/* \
		$(UNI_DIR)/casal/*_artefacts/$(BUILD_TYPE)/*/*/Contents/MacOS/* \
		$(UNI_DIR)/pazo-link $(UNI_DIR)/pazo-midi; do \
		lipo "$$b" -verify_arch x86_64 arm64 || { echo "Not universal: $$b"; exit 1; }; \
		echo "universal: $$b"; \
	done
	mkdir -p "$(VALONGO_BIN)"
	cp "$(UNI_DIR)/pazo-link" "$(VALONGO_BIN)/pazo-link.new"
	mv -f "$(VALONGO_BIN)/pazo-link.new" "$(VALONGO_BIN)/pazo-link"
	cp "$(UNI_DIR)/pazo-midi" "$(VALONGO_BIN)/pazo-midi.new"
	mv -f "$(VALONGO_BIN)/pazo-midi.new" "$(VALONGO_BIN)/pazo-midi"

# Package the Universal Trado & Casal macOS installer (.pkg) into dist/ (set CODESIGN_IDENTITY, INSTALLER_SIGN_IDENTITY, and NOTARY_* to sign/notarize).
# PKG_ARGS adds options to the packaging script, e.g. PKG_ARGS="--reza-build ../drum-synth/build-universal" for the package with Reza.
package-trado-pkg: build-universal
	bash tools/package-trado-macos-pkg.sh "$(UNI_DIR)" "$(BUILD_TYPE)" dist --require-universal $(PKG_ARGS)

release-pkg:
	@VERSION="$(VERSION)" bash tools/release-macos-pkg.sh

# Unit tests (do not build or install the plugin)
TEST_BUILD_DIR ?= build
test:
	cmake -S . -B "$(TEST_BUILD_DIR)" -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADO_BUILD_TESTS=ON -DTRADO_BUILD_STYLECHECK=ON -DTRADO_BUILD_SONGCHECK=ON
	cmake --build "$(TEST_BUILD_DIR)" --target trado_tests trado_processor_tests trado_stylecheck trado_songcheck trado_song_reference trado_part_tear casal_tests casal_check_song casal_processor_tests casal_song_reference casal_part_tear pazo_link pazo_batch_tests pazo_midi_tests
	ctest --test-dir "$(TEST_BUILD_DIR)" --output-on-failure --no-tests=error

# pluginval on all four plugins, then auval on both AU MIDI FX (after refreshing macOS's AU registry)
validate: build
	$(MAKE) validate-installed

# The same checks on what is installed now, without building: the release script uses it on the Universal build.
validate-installed:
	$(PLUGINVAL) --strictness-level 5 --validate "$(PLUGIN)"
	$(PLUGINVAL) --strictness-level 5 --validate "$(CASAL_PLUGIN)"
	$(PLUGINVAL) --strictness-level 5 --validate "$(PLUGIN_AU)"
	$(PLUGINVAL) --strictness-level 5 --validate "$(CASAL_PLUGIN_AU)"
	-killall -9 AudioComponentRegistrar
	auval -v aumi Trdm Vlng
	auval -v aumi Csam Vlng

# Editor and icon sheet to PNG in build/snapshots (development only; never part of the .vst3)
snapshot:
	cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADO_BUILD_UI_SNAPSHOT=ON
	cmake --build build --target trado_ui_snapshot
	build/trado_ui_snapshot build/snapshots
	cmake --build build --target casal_ui_snapshot
	build/casal/casal_ui_snapshot build/snapshots

# Install Casal's Vital presets into Vital's user library without touching other user presets
VITAL_PRESETS_SRC := casal/presets/vital
VITAL_PRESETS_DST := $(HOME)/Music/Vital/User/Presets/Casal
vital-presets:
	@mkdir -p "$(VITAL_PRESETS_DST)"
	@if [ -d "$(VITAL_PRESETS_SRC)" ]; then \
		find "$(VITAL_PRESETS_SRC)" -type f -name '*.vital' | sort | while IFS= read -r f; do \
			rel="$${f#$(VITAL_PRESETS_SRC)/}"; \
			mkdir -p "$(VITAL_PRESETS_DST)/$$(dirname "$$rel")"; \
			cp "$$f" "$(VITAL_PRESETS_DST)/$$rel"; \
		done; \
		count=$$(find "$(VITAL_PRESETS_SRC)" -type f -name '*.vital' | wc -l | tr -d ' '); \
	else \
		count=0; \
	fi; \
	echo "Installed $$count Vital preset(s) to $(VITAL_PRESETS_DST)"

# Install missing Surge XT factory presets without replacing user files.
surge-presets:
	@mkdir -p "$(HOME)/Documents/Surge XT/Patches/Casal"
	@rsync -a --ignore-existing "casal/presets/surge/" "$(HOME)/Documents/Surge XT/Patches/Casal/"

clean:
	rm -rf build build-universal
