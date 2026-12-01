#include "../Parser.h"
#include "../ParserFmDx.h"
#include <cassert>
#include <initializer_list>
#include <string>

using Id = FmDxCommand::Id;
using command_parser::fmdxFraming;

// The view is used only during the immediately following parser call.
static ByteSpan bytes(const std::string& text) {
  return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

static void expectEvents(FramerState& state, const std::string& input,
                         FmDxCommand& out, std::initializer_list<FrameEvent> expected) {
  auto next = expected.begin();
  ByteSpan frame;
  for (uint8_t byte : input) {
    const auto event = feed(state, fmdxFraming, byte, frame);
    if (event == FrameEvent::None) continue;
    assert(next != expected.end() && event == *next++);
    if (event == FrameEvent::Ready) assert(parseFmDx(frame, out) == ParseResult::Ready);
    else assert(frame.size == 0);
  }
  assert(next == expected.end());
}

static void testCommands() {
  const struct {
    const char* input;
    Id id;
    uint32_t value;
  } cases[] = {
    {"x\n", Id::StartSession, 0},
    {"X\n", Id::EndSession, 0},
    {"\n", Id::Cancel, 0},
    {"\r\n", Id::Cancel, 0},
    {"T87500\n", Id::Tune, 87500},
    {"T0\n", Id::Tune, 0},
    {"T4294967295\n", Id::Tune, UINT32_MAX},
    {"M1\r\n", Id::Mode, 1},
    {"D2\n", Id::Deemphasis, 2},
    {"A3\n", Id::Agc, 3},
    {"W60000\n", Id::Bandwidth, 60000},
    {"Y50\n", Id::Volume, 50},
    {"B1\n", Id::ForcedMono, 1},
    {"I66\n", Id::ReportInterval, 66},
    {"I500,0\n", Id::ReportInterval, 500},
    {"I66,1\r\n", Id::ReportInterval, 66},
    {"I0,0\n", Id::ReportInterval, 0},
    {"I1000,1\n", Id::ReportInterval, 1000},
    {"C1\n", Id::Seek, 1},
    {"C2\n", Id::Seek, 2},
    {"S\n", Id::Scan, 0},
    {"Sa87500\n", Id::ScanFrom, 87500},
    {"Sb108000\n", Id::ScanTo, 108000},
    {"Sc100\n", Id::ScanStep, 100},
    {"Sw60000\n", Id::ScanBandwidth, 60000},
  };
  FmDxCommand command;
  for (const auto& expected : cases) {
    assert(parseFmDx(bytes(expected.input), command) == ParseResult::Ready);
    assert(command.id == expected.id);
    assert(command.unsigned_value == expected.value);
  }
}

static void testSquelch() {
  const struct {
    const char* input;
    int32_t value;
  } cases[] = {
    {"Q-1\n", -1}, {"Q0\n", 0}, {"Q+50\n", 50},
    {"Q2147483647\n", INT32_MAX}, {"Q-2147483648\n", INT32_MIN},
  };
  FmDxCommand command;
  for (const auto& expected : cases) {
    assert(parseFmDx(bytes(expected.input), command) == ParseResult::Ready);
    assert(command.id == Id::Squelch);
    assert(command.signed_value == expected.value);
  }
}

static void testInvalidCommands() {
  FmDxCommand command;
  for (const char* input : {"H1\n", "V0\n", "Z2\n", "G\n",
                            "GHELLO=1,2,3\n", "Sm\n", "Szwhip\n", "Sx\n"})
    assert(parseFmDx(bytes(input), command) == ParseResult::UnknownCommand);
  for (const char* input : {"", "T87500", "T\n", "Q\n", "Sa\n", "x1\n", "X1\n", "I\n", "I,0\n"})
    assert(parseFmDx(bytes(input), command) == ParseResult::InvalidSyntax);
  for (const char* input : {"T-1\n", "T1x\n", "T1.5\n", "T4294967296\n",
                            "Q+\n", "Q2147483648\n", "Q-2147483649\n",
                            "I500,\n", "I500,2\n", "I500,-1\n", "I500,01\n",
                            "I500,0,1\n", "I500, 0\n", "I-1,0\n", "I4294967296,1\n",
                            "W60000,0\n"})
    assert(parseFmDx(bytes(input), command) == ParseResult::InvalidArgument);
}

static void testOverflowWaitsForLf() {
  FramerState parser;
  FmDxCommand result;
  expectEvents(parser, std::string(256, 'A'), result, {FrameEvent::FrameTooLong});
  expectEvents(parser, "\rT100000\n", result, {FrameEvent::DiscardComplete});

  expectEvents(parser, "T87500\n", result, {FrameEvent::Ready});
  assert(result.unsigned_value == 87500);
  expectEvents(parser, "x\n", result, {FrameEvent::Ready});
  assert(result.unsigned_value == 0);
}

static void testStreaming() {
  FramerState state;
  FmDxCommand command;
  expectEvents(state, "M1\r", command, {});
  expectEvents(state, "\n", command, {FrameEvent::Ready});
  assert(command.id == Id::Mode && command.unsigned_value == 1);

  const struct {
    Id id;
    uint32_t value;
  } expected[] = {{Id::Mode, 1}, {Id::Volume, 2}, {Id::StartSession, 0}};
  size_t count = 0;
  ByteSpan frame;
  for (uint8_t byte : std::string("M1\nY2\nx\n")) {
    const auto event = feed(state, fmdxFraming, byte, frame);
    if (event == FrameEvent::None) continue;
    assert(event == FrameEvent::Ready);
    assert(count < sizeof(expected) / sizeof(expected[0]));
    assert(parseFmDx(frame, command) == ParseResult::Ready);
    assert(command.id == expected[count].id);
    assert(command.unsigned_value == expected[count].value);
    count++;
  }
  assert(count == sizeof(expected) / sizeof(expected[0]));
}

int main() {
  testCommands();
  testSquelch();
  testInvalidCommands();
  testStreaming();
  testOverflowWaitsForLf();
  return 0;
}
