ARDUINO_CLI := arduino-cli

PROFILE	= esp32s3-ospi
FQBN	= esp32.esp32.esp32s3
INO	= ats-mini.ino
ELF	= ./build/$(FQBN)/$(INO).elf
PORT	?= /dev/cu.usbmodem1101

DEBUG_LEVEL ?= 0

DEFINES = -DDEBUG=$(DEBUG_LEVEL)

ifdef LILYGO_SI473X
        DEFINES += -DLILYGO_SI473X
endif

OPTIONS = \
	--build-property "compiler.cpp.extra_flags=$(DEFINES)" \
	--warnings all

HEADERS = \
	Parser.h ParserTypes.h ParserUtils.h ParserAdhoc.h ParserKenwood.h ParserFmDx.h \
	Common.h Themes.h Menu.h Memories.h Storage.h Display.h Rotary.h \
	Utils.h Button.h EIBI.h Remote.h RemoteAdhoc.h RemoteKenwood.h RemoteFmDx.h Screenshot.h UsbMode.h BleMode.h TcpMode.h BlePeripheral.h \
	BleUartPeripheral.h BleCentral.h BleHidCentral.h \
	SI4735-fixed.h patch_init.h PatchParser.h Patches.h Splash.h Ota.h Web.h \
	$(wildcard Page*.h)

SRC = \
	Parser.cpp ParserAdhoc.cpp ParserKenwood.cpp ParserFmDx.cpp \
	$(INO) Utils.cpp Rotary.cpp Button.cpp Draw.cpp Menu.cpp Memories.cpp \
	Station.cpp Battery.cpp Storage.cpp Themes.cpp Remote.cpp RemoteAdhoc.cpp RemoteKenwood.cpp RemoteFmDx.cpp Screenshot.cpp UsbMode.cpp \
	Network.cpp Web.cpp Patches.cpp Ota.cpp Splash.cpp EIBI.cpp Scan.cpp About.cpp BleMode.cpp TcpMode.cpp \
	BlePeripheral.cpp BleUartPeripheral.cpp \
	BleCentral.cpp BleHidCentral.cpp \
	Layout-Default.cpp Layout-SMeter.cpp

all: build

help:
	@echo 'Run this command to upload the firmware to your radio:'
	@echo
	@echo '  make upload PORT=/dev/cu.usbmodem1101'
	@echo

build: $(ELF)

$(ELF): $(INO) $(SRC) $(HEADERS)
	$(ARDUINO_CLI) compile --jobs 8 -e -p $(PROFILE) $(OPTIONS)

upload: build
	$(ARDUINO_CLI) upload -m $(PROFILE) -p $(PORT)

clean:
	$(ARDUINO_CLI) cache clean
	rm -Rf ./build/


build/TestParser: tests/TestParser.cpp Parser.cpp Parser.h ParserTypes.h ParserUtils.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++11 -Wall -Wextra -UNDEBUG tests/TestParser.cpp Parser.cpp $(LDFLAGS) -o $@

build/TestParserAdhoc: tests/TestParserAdhoc.cpp ParserAdhoc.cpp ParserAdhoc.h Parser.cpp Parser.h ParserTypes.h ParserUtils.h Themes.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++11 -Wall -Wextra -UNDEBUG tests/TestParserAdhoc.cpp ParserAdhoc.cpp Parser.cpp $(LDFLAGS) -o $@

build/TestParserKenwood: tests/TestParserKenwood.cpp ParserKenwood.cpp ParserKenwood.h Parser.cpp Parser.h ParserTypes.h ParserUtils.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++11 -Wall -Wextra -UNDEBUG tests/TestParserKenwood.cpp ParserKenwood.cpp Parser.cpp $(LDFLAGS) -o $@

build/TestParserFmDx: tests/TestParserFmDx.cpp ParserFmDx.cpp ParserFmDx.h Parser.cpp Parser.h ParserTypes.h ParserUtils.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++11 -Wall -Wextra -UNDEBUG tests/TestParserFmDx.cpp ParserFmDx.cpp Parser.cpp $(LDFLAGS) -o $@

test: build/TestParser build/TestParserAdhoc build/TestParserKenwood build/TestParserFmDx
	./build/TestParser
	./build/TestParserAdhoc
	./build/TestParserKenwood
	./build/TestParserFmDx

.PHONY: all help build upload clean test
