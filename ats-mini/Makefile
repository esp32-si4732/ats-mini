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

FIRMWARE_FILES := $(filter %.ino %.c %.cpp %.h,$(wildcard * src/* src/*/*))

all: build

help:
	@echo 'Run this command to upload the firmware to your radio:'
	@echo
	@echo '  make upload PORT=/dev/cu.usbmodem1101'
	@echo

build: $(ELF)

$(ELF): $(FIRMWARE_FILES)
	$(ARDUINO_CLI) compile --jobs 8 -e --profile $(PROFILE) $(OPTIONS)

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

build/TestTimeDecoder: tests/TestTimeDecoder.cpp TimeDecoder.cpp TimeDecoder.h TimeDecoderCodes.cpp TimeDecoderCodes.h TimeDecoderMinutes.cpp TimeDecoderMinutes.h TimeSignals.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++11 -O2 -Wall -Wextra -UNDEBUG tests/TestTimeDecoder.cpp TimeDecoder.cpp TimeDecoderCodes.cpp TimeDecoderMinutes.cpp $(LDFLAGS) -o $@

build/TestTimeDecoderPower: tests/TestTimeDecoderPower.cpp TimeDecoderPower.cpp TimeDecoderPower.h TimeDecoderFrames.cpp TimeDecoderFrames.h TimeDecoderCodes.cpp TimeDecoderCodes.h TimeDecoder.h TimeDecoderMinutes.h TimeSignals.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++11 -O2 -Wall -Wextra -UNDEBUG tests/TestTimeDecoderPower.cpp TimeDecoderPower.cpp TimeDecoderFrames.cpp TimeDecoderCodes.cpp $(LDFLAGS) -o $@

test: build/TestParser build/TestParserAdhoc build/TestParserKenwood build/TestParserFmDx build/TestTimeDecoder build/TestTimeDecoderPower
	./build/TestParser
	./build/TestParserAdhoc
	./build/TestParserKenwood
	./build/TestParserFmDx
	./build/TestTimeDecoder
	./build/TestTimeDecoderPower

.PHONY: all help build upload clean test
