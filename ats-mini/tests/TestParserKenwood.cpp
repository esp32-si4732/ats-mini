#include "../Parser.h"
#include "../ParserKenwood.h"
#include <cassert>
#include <cstring>
#include <initializer_list>

using Id = KenwoodCommand::Id;
using Action = KenwoodCommand::Action;
using command_parser::kenwoodFraming;

static ByteSpan bytes(const char* text) {
  return {reinterpret_cast<const uint8_t*>(text), std::strlen(text)};
}

static void testCommands() {
  const struct {
    const char* input;
    Id id;
    Action action;
    uint64_t value;
  } cases[] = {
    {"FA;", Id::Frequency, Action::Read, 0},
    {"FA00014074000;", Id::Frequency, Action::Set, 14074000},
    {"FA04294967296;", Id::Frequency, Action::Set, 4294967296ULL},
    {"FB;", Id::FrequencyB, Action::Read, 0},
    {"fb00007074000;", Id::FrequencyB, Action::Set, 7074000},
    {"FB99999999999;", Id::FrequencyB, Action::Set, 99999999999ULL},
    {"FB00000000000;", Id::FrequencyB, Action::Set, 0},
    {"FR;", Id::ReceiveVfo, Action::Read, 0},
    {"FR0;", Id::ReceiveVfo, Action::Set, 0},
    {"FR1;", Id::ReceiveVfo, Action::Set, 1},
    {"FT;", Id::TransmitVfo, Action::Read, 0},
    {"FT0;", Id::TransmitVfo, Action::Set, 0},
    {"FT1;", Id::TransmitVfo, Action::Set, 1},
    {"MD;", Id::Mode, Action::Read, 0},
    {"MD1;", Id::Mode, Action::Set, 1},
    {"MD2;", Id::Mode, Action::Set, 2},
    {"MD4;", Id::Mode, Action::Set, 4},
    {"MD5;", Id::Mode, Action::Set, 5},
    {"IF;", Id::Status, Action::Read, 0},
    {"ID;", Id::Identity, Action::Read, 0},
    {"PS;", Id::Power, Action::Read, 0},
    {"PS0;", Id::Power, Action::Set, 0},
    {"PS1;", Id::Power, Action::Set, 1},
    {"AI;", Id::AutoInformation, Action::Read, 0},
    {"AI0;", Id::AutoInformation, Action::Set, 0},
    {"AI1;", Id::AutoInformation, Action::Set, 1},
    {"AI2;", Id::AutoInformation, Action::Set, 2},
    {"AI3;", Id::AutoInformation, Action::Set, 3},
    {"RX;", Id::Receive, Action::Set, 0},
    {"AG0;", Id::Volume, Action::Read, 0},
    {"AG0000;", Id::Volume, Action::Set, 0},
    {"AG0255;", Id::Volume, Action::Set, 255},
    {"AG0;", Id::Volume, Action::Read, 0}, // A query clears the previous set value/action.
    {"SQ0;", Id::Squelch, Action::Read, 0},
    {"SQ0000;", Id::Squelch, Action::Set, 0},
    {"SQ0255;", Id::Squelch, Action::Set, 255},
    {"FW;", Id::FilterWidth, Action::Read, 0},
    {"FW0000;", Id::FilterWidth, Action::Set, 0},
    {"FW0001;", Id::FilterWidth, Action::Set, 1},
    {"FW0002;", Id::FilterWidth, Action::Set, 2},
    {"FW2400;", Id::FilterWidth, Action::Set, 2400},
    {"FW9999;", Id::FilterWidth, Action::Set, 9999},
    {"SM0;", Id::SignalStrength, Action::Read, 0},
    {"UP;", Id::StepUp, Action::Set, 1},
    {"UP00;", Id::StepUp, Action::Set, 0},
    {"UP99;", Id::StepUp, Action::Set, 99},
    {"UP;", Id::StepUp, Action::Set, 1}, // An omitted count restores the default.
    {"DN;", Id::StepDown, Action::Set, 1},
    {"DN00;", Id::StepDown, Action::Set, 0},
    {"DN99;", Id::StepDown, Action::Set, 99},
    {"VV;", Id::CopyVfo, Action::Set, 0},
    {"EX0120000;", Id::BeepVolume, Action::Read, 0},
    {"EX01200000;", Id::BeepVolume, Action::Set, 0},
    {"ex01200009;", Id::BeepVolume, Action::Set, 9},
    {"RM;", Id::Meter, Action::Read, 0},
    {"RM0;", Id::Meter, Action::Set, 0},
    {"RM1;", Id::Meter, Action::Set, 1},
    {"RM3;", Id::Meter, Action::Set, 3},
    {"NR;", Id::NoiseReduction, Action::Read, 0},
    {"NR0;", Id::NoiseReduction, Action::Set, 0},
    {"NR1;", Id::NoiseReduction, Action::Set, 1},
    {"NR2;", Id::NoiseReduction, Action::Set, 2},
    {"RL;", Id::NoiseReductionLevel, Action::Read, 0},
    {"RL00;", Id::NoiseReductionLevel, Action::Set, 0},
    {"RL09;", Id::NoiseReductionLevel, Action::Set, 9},
    {"SL;", Id::FilterLowCut, Action::Read, 0},
    {"SL00;", Id::FilterLowCut, Action::Set, 0},
    {"SL11;", Id::FilterLowCut, Action::Set, 11},
    {"SH;", Id::FilterHighCut, Action::Read, 0},
    {"SH00;", Id::FilterHighCut, Action::Set, 0},
    {"SH11;", Id::FilterHighCut, Action::Set, 11},
    {"PA;", Id::Preamp, Action::Read, 0},
    {"PA0;", Id::Preamp, Action::Set, 0},
    {"PA1;", Id::Preamp, Action::Set, 1},
    {"RA;", Id::Attenuator, Action::Read, 0},
    {"RA00;", Id::Attenuator, Action::Set, 0},
    {"RA99;", Id::Attenuator, Action::Set, 99},
    {"RG;", Id::RfGain, Action::Read, 0},
    {"RG000;", Id::RfGain, Action::Set, 0},
    {"RG255;", Id::RfGain, Action::Set, 255},
    {"NB;", Id::NoiseBlanker, Action::Read, 0},
    {"NB0;", Id::NoiseBlanker, Action::Set, 0},
    {"NB1;", Id::NoiseBlanker, Action::Set, 1},
    {"BC;", Id::BeatCanceller, Action::Read, 0},
    {"BC0;", Id::BeatCanceller, Action::Set, 0},
    {"BC2;", Id::BeatCanceller, Action::Set, 2},
    {"NT;", Id::AutoNotch, Action::Read, 0},
    {"NT0;", Id::AutoNotch, Action::Set, 0},
    {"NT1;", Id::AutoNotch, Action::Set, 1},
    {"PC;", Id::TransmitPower, Action::Read, 0},
    {"PC000;", Id::TransmitPower, Action::Set, 0},
    {"PC100;", Id::TransmitPower, Action::Set, 100},
    {"MG;", Id::MicrophoneGain, Action::Read, 0},
    {"MG000;", Id::MicrophoneGain, Action::Set, 0},
    {"MG100;", Id::MicrophoneGain, Action::Set, 100},
    {"KS;", Id::KeyerSpeed, Action::Read, 0},
    {"KS010;", Id::KeyerSpeed, Action::Set, 10},
    {"ks020;", Id::KeyerSpeed, Action::Set, 20},
    {"KS060;", Id::KeyerSpeed, Action::Set, 60},
    {"KS;", Id::KeyerSpeed, Action::Read, 0},
    {"AC;", Id::AntennaTuner, Action::Read, 0},
    {"AC000;", Id::AntennaTuner, Action::Set, 0},
    {"AC101;", Id::AntennaTuner, Action::Set, 101},
    {"ac111;", Id::AntennaTuner, Action::Set, 111},
  };
  KenwoodCommand command;
  for (const auto& expected : cases) {
    assert(parseKenwood(bytes(expected.input), command) == ParseResult::Ready);
    assert(command.id == expected.id);
    assert(command.action == expected.action);
    assert(command.value == expected.value);
  }
}

static void testInvalidCommands() {
  KenwoodCommand command;
  for (const char* input : {"", "F;", "FB", "FB123;", "FB000000000000;",
                            "FR01;", "FT01;", "FW000;", "FW00000;", "VV0;",
                            "SM;", "SM00;", "AG;", "SQ00;", "AG000;", "SQ00000;",
                            "UP1;", "DN100;", "EX;", "EX012000;", "EX012000000;",
                            "RM01;", "NR01;", "RL0;", "RL000;",
                            "AC0;", "AC00;", "AC0000;", "SL000;", "SL0;",
                            "SH000;", "SH0;", "PA00;", "RA000;", "RA0;",
                            "RG0000;", "RG00;", "NB00;", "BC00;", "NT00;",
                            "PC0000;", "PC00;", "MG0000;", "MG00;",
                            "KS0;", "KS20;", "KS0020;",
                            "RX0;", "ID0;", "IF0;", "F B;", "FB\r;", "FA;FB;"}) {
    assert(parseKenwood(bytes(input), command) == ParseResult::InvalidSyntax);
  }
  for (const char* input : {"FB0000707400x;", "FW24x0;", "FW-001;", "FR3;", "FT3;",
                            "FRx;", "FTx;", "MD0;", "MD8;", "PS2;", "AI4;", "AI9;",
                            "AG2;", "SQ2;", "SM2;", "AG0x00;", "SQ00x0;", "AG2000;",
                            "UPxx;", "DN-1;", "EX0120000x;", "RM4;", "RMx;",
                            "AC200;", "AC020;", "AC002;", "AC00x;", "SL0x;",
                            "SL12;", "SH0x;", "SH12;", "PAx;", "PA2;",
                            "RA0x;", "RG00x;", "RG256;", "NBx;", "NB2;",
                            "BCx;", "BC3;", "NTx;", "NT2;", "PC00x;",
                            "PC101;", "MG00x;", "MG101;",
                            "KS000;", "KS009;", "KS061;", "KS999;", "KS0x0;", "KS-10;",
                            "NR3;", "NRx;", "RL10;", "RL99;", "RL0x;"}) {
    assert(parseKenwood(bytes(input), command) == ParseResult::InvalidArgument);
  }
  for (const char* input : {"FR2;", "FT2;", "MD3;", "MD6;", "MD7;", "MD9;",
                            "PS9;", "AG1;", "SQ1;", "SM1;", "AG1000;", "SQ1255;",
                            "EX0130000;", "EX01300000;", "EX0120001;"}) {
    assert(parseKenwood(bytes(input), command) == ParseResult::Unsupported);
  }
  for (const char* input : {"AG0256;", "SQ0256;", "SQ0999;"}) {
    assert(parseKenwood(bytes(input), command) == ParseResult::OutOfRange);
  }
  assert(parseKenwood(bytes("ZZ;"), command) == ParseResult::UnknownCommand);
  assert(parseKenwood(bytes("TX;"), command) == ParseResult::UnknownCommand);
  assert(parseKenwood(bytes(";"), command) == ParseResult::None);
}

static void testStreaming() {
  FramerState state;
  ByteSpan frame;
  KenwoodCommand command;
  const Id expected[] = {Id::FrequencyB, Id::ReceiveVfo, Id::TransmitVfo,
                         Id::FilterWidth, Id::CopyVfo};
  size_t count = 0;
  for (const char byte : "\r\n;FB00007074000;FR1;\r\nFT0;FW2400;VV;") {
    if (!byte) break;
    const FrameEvent event = feed(state, kenwoodFraming, byte, frame);
    if (event == FrameEvent::None) continue;
    assert(event == FrameEvent::Ready);
    assert(count < sizeof(expected) / sizeof(expected[0]));
    // Consume the borrowed frame before feeding the next byte.
    assert(parseKenwood(frame, command) == ParseResult::Ready);
    assert(command.id == expected[count]);
    ++count;
  }
  assert(count == sizeof(expected) / sizeof(expected[0]));
  assert(state.length == 0);
}

int main() {
  testCommands();
  testInvalidCommands();
  testStreaming();
}
