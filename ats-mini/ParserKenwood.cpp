#include "ParserKenwood.h"
#include "ParserUtils.h"

using namespace command_parser;
using Id = KenwoodCommand::Id;
using Action = KenwoodCommand::Action;

namespace {
struct CommandSpec { const char* name; Id id; };
const CommandSpec commands[] = {
  {"FA", Id::Frequency},
  {"FB", Id::FrequencyB},
  {"MD", Id::Mode},
  {"AG", Id::Volume},
  {"SQ", Id::Squelch},
  {"AI", Id::AutoInformation},
  {"PS", Id::Power},
  {"FR", Id::ReceiveVfo},
  {"FT", Id::TransmitVfo},
  {"FW", Id::FilterWidth},
  {"SM", Id::SignalStrength},
  {"ID", Id::Identity},
  {"IF", Id::Status},
  {"RX", Id::Receive},
  {"UP", Id::StepUp},
  {"DN", Id::StepDown},
  {"VV", Id::CopyVfo},
  {"EX", Id::BeepVolume},
  {"RM", Id::Meter},
  {"NR", Id::NoiseReduction},
  {"RL", Id::NoiseReductionLevel},
  {"AC", Id::AntennaTuner},
  {"SL", Id::FilterLowCut},
  {"SH", Id::FilterHighCut},
  {"PA", Id::Preamp},
  {"RA", Id::Attenuator},
  {"RG", Id::RfGain},
  {"NB", Id::NoiseBlanker},
  {"BC", Id::BeatCanceller},
  {"NT", Id::AutoNotch},
  {"PC", Id::TransmitPower},
  {"MG", Id::MicrophoneGain},
  {"KS", Id::KeyerSpeed}
};
}

static FramingDecision frameKenwood(ByteSpan input) {
  if (input.size == 1 && (newline(input.data[0]) || kenwoodFraming.isTerminator(input.data[0]))) {
    return FramingDecision::Ignore;
  }
  if (kenwoodFraming.isTerminator(input.data[input.size - 1])) return FramingDecision::Complete;
  return FramingDecision::Incomplete;
}

const FramingRules command_parser::kenwoodFraming = {frameKenwood, [](uint8_t byte) { return byte == ';'; }};

// Parse a fixed-width decimal value without assigning a command action.
static ParseResult parseDigits(ByteSpan arguments, uint8_t digits, uint64_t& value) {
  if (arguments.size != digits) return ParseResult::InvalidSyntax;
  return unsignedNumber(arguments, value) ? ParseResult::Ready : ParseResult::InvalidArgument;
}

// Read or set a fixed-width value within the command's range.
static ParseResult parseSetting(ByteSpan arguments, KenwoodCommand& out, uint8_t digits, uint64_t maximum) {
  if (!arguments.size) return ParseResult::Ready;
  out.action = Action::Set;
  const ParseResult result = parseDigits(arguments, digits, out.value);
  if (result != ParseResult::Ready) return result;
  return out.value <= maximum ? ParseResult::Ready : ParseResult::InvalidArgument;
}

// Call only after checking the argument length includes a receiver selector.
static ParseResult parseReceiver(ByteSpan& arguments) {
  if (arguments.data[0] == '1') return ParseResult::Unsupported; // TS-2000 sub-receiver.
  if (arguments.data[0] != '0') return ParseResult::InvalidArgument;
  arguments = drop(arguments, 1);
  return ParseResult::Ready;
}

ParseResult parseKenwood(ByteSpan frame, KenwoodCommand& out) {
  out = {};
  out.action = Action::Read;
  if (!frame.size || !kenwoodFraming.isTerminator(frame.data[frame.size - 1])) {
    return ParseResult::InvalidSyntax;
  }
  if (frame.size == 1) return ParseResult::None;
  if (frame.size < 3) return ParseResult::InvalidSyntax;
  for (size_t i = 0; i < frame.size - 1; ++i) {
    const uint8_t byte = frame.data[i];
    if (byte < 0x21 || byte > 0x7e || kenwoodFraming.isTerminator(byte)) return ParseResult::InvalidSyntax;
  }

  const ByteSpan name{frame.data, 2};
  ByteSpan arguments{frame.data + 2, frame.size - 3};
  for (const auto& command : commands) {
    if (equal(name, command.name)) {
      out.id = command.id;
      break;
    }
  }

  switch (out.id) {
    case Id::Frequency:
    case Id::FrequencyB:
      if (!arguments.size) return ParseResult::Ready;
      out.action = Action::Set;
      return parseDigits(arguments, 11, out.value);

    case Id::FilterWidth:
      if (!arguments.size) return ParseResult::Ready;
      out.action = Action::Set;
      return parseDigits(arguments, 4, out.value);

    case Id::Mode: {
      if (!arguments.size) return ParseResult::Ready;
      out.action = Action::Set;
      const ParseResult result = parseDigits(arguments, 1, out.value);
      if (result != ParseResult::Ready) return result;
      if (out.value == 0 || out.value == 8) return ParseResult::InvalidArgument;
      if (out.value != 1 && out.value != 2 && out.value != 4 && out.value != 5) {
        return ParseResult::Unsupported;
      }
      return ParseResult::Ready;
    }

    case Id::Volume:
    case Id::Squelch: {
      // Receiver only for reads; receiver plus three digits for sets.
      if (arguments.size != 1 && arguments.size != 4) return ParseResult::InvalidSyntax;
      const ParseResult receiver = parseReceiver(arguments);
      if (receiver != ParseResult::Ready) return receiver;
      if (!arguments.size) return ParseResult::Ready;
      out.action = Action::Set;
      const ParseResult result = parseDigits(arguments, 3, out.value);
      if (result != ParseResult::Ready) return result;
      if (out.value > 255) return ParseResult::OutOfRange;
      return ParseResult::Ready;
    }

    case Id::SignalStrength:
      if (arguments.size != 1) return ParseResult::InvalidSyntax;
      return parseReceiver(arguments);

    case Id::BeepVolume: {
      if (arguments.size != 7 && arguments.size != 8) return ParseResult::InvalidSyntax;
      if (!equal({arguments.data, 7}, "0120000")) return ParseResult::Unsupported;
      arguments = drop(arguments, 7);
      if (!arguments.size) return ParseResult::Ready;
      out.action = Action::Set;
      return parseDigits(arguments, 1, out.value);
    }

    case Id::AntennaTuner:
      if (!arguments.size) return ParseResult::Ready;
      if (arguments.size != 3) return ParseResult::InvalidSyntax;
      for (size_t i = 0; i < arguments.size; ++i) {
        if (arguments.data[i] != '0' && arguments.data[i] != '1') return ParseResult::InvalidArgument;
      }
      out.action = Action::Set;
      return parseDigits(arguments, 3, out.value);

    case Id::FilterLowCut:
    case Id::FilterHighCut:
      return parseSetting(arguments, out, 2, 11);
    case Id::Preamp:
    case Id::NoiseBlanker:
    case Id::AutoNotch:
      return parseSetting(arguments, out, 1, 1);
    case Id::Attenuator:
      return parseSetting(arguments, out, 2, 99);
    case Id::RfGain:
      return parseSetting(arguments, out, 3, 255);
    case Id::TransmitPower:
    case Id::MicrophoneGain:
      return parseSetting(arguments, out, 3, 100);
    case Id::KeyerSpeed: {
      const ParseResult result = parseSetting(arguments, out, 3, 60);
      if (result != ParseResult::Ready) return result;
      if (out.action == Action::Set && out.value < 10) return ParseResult::InvalidArgument;
      return ParseResult::Ready;
    }
    case Id::BeatCanceller:
    case Id::NoiseReduction: {
      if (!arguments.size) return ParseResult::Ready;
      out.action = Action::Set;
      const ParseResult result = parseDigits(arguments, 1, out.value);
      if (result != ParseResult::Ready) return result;
      if (out.value > 2) return ParseResult::InvalidArgument;
      return ParseResult::Ready;
    }

    case Id::NoiseReductionLevel: {
      if (!arguments.size) return ParseResult::Ready;
      out.action = Action::Set;
      const ParseResult result = parseDigits(arguments, 2, out.value);
      if (result != ParseResult::Ready) return result;
      if (out.value > 9) return ParseResult::InvalidArgument;
      return ParseResult::Ready;
    }

    case Id::Meter:
    case Id::AutoInformation: {
      if (!arguments.size) return ParseResult::Ready;
      out.action = Action::Set;
      const ParseResult result = parseDigits(arguments, 1, out.value);
      if (result != ParseResult::Ready) return result;
      if (out.value > 3) return ParseResult::InvalidArgument;
      return ParseResult::Ready;
    }

    case Id::Power: {
      if (!arguments.size) return ParseResult::Ready;
      out.action = Action::Set;
      const ParseResult result = parseDigits(arguments, 1, out.value);
      if (result != ParseResult::Ready) return result;
      if (out.value == 9) return ParseResult::Unsupported;
      if (out.value > 1) return ParseResult::InvalidArgument;
      return ParseResult::Ready;
    }

    case Id::ReceiveVfo:
    case Id::TransmitVfo: {
      if (!arguments.size) return ParseResult::Ready;
      out.action = Action::Set;
      const ParseResult result = parseDigits(arguments, 1, out.value);
      if (result != ParseResult::Ready) return result;
      if (out.value > 2) return ParseResult::InvalidArgument;
      if (out.value == 2) return ParseResult::Unsupported; // Memory channel selection.
      return ParseResult::Ready;
    }

    case Id::Identity:
    case Id::Status:
      if (arguments.size) return ParseResult::InvalidSyntax;
      return ParseResult::Ready;

    case Id::Receive:
    case Id::CopyVfo:
      if (arguments.size) return ParseResult::InvalidSyntax;
      out.action = Action::Set;
      return ParseResult::Ready;

    case Id::StepUp:
    case Id::StepDown:
      out.action = Action::Set;
      if (!arguments.size) {
        out.value = 1;
        return ParseResult::Ready;
      }
      return parseDigits(arguments, 2, out.value);

    default:
      return ParseResult::UnknownCommand;
  }
}
