#ifndef PARSER_FMDX_H
#define PARSER_FMDX_H

#include "ParserTypes.h"

struct FmDxCommand {
  enum class Id : uint8_t {
    Unknown = 0,
    StartSession,
    EndSession,
    Cancel,
    Mode,
    Tune,
    Seek,
    Deemphasis,
    Agc,
    Bandwidth,
    Volume,
    Squelch,
    ForcedMono,
    ReportInterval,
    Scan,
    ScanFrom,
    ScanTo,
    ScanStep,
    ScanBandwidth,
  };

  Id id;
  // Numeric commands, including scan settings, use unsigned_value.
  // Squelch uses signed_value.
  // Tune uses kHz; Seek uses 1 = down, 2 = up (PE5PVB extension).
  // Bandwidth (W) uses Hz; the handler resolves 0 according to the current mode.
  // ReportInterval is in milliseconds.
  // Values retain protocol units; handlers validate receiver limits and support.
  uint32_t unsigned_value;
  int32_t signed_value;
};


// Exactly one LF-terminated, case-sensitive command; CRLF is also accepted.
// An empty line is Cancel, not a no-op. StartSession, EndSession and S take no arguments.
// Unimplemented commands and scan subcommands return UnknownCommand.
// No command execution, reply formatting, or session handling.
// On errors the output may be partially filled and must not be executed.
ParseResult parseFmDx(ByteSpan frame, FmDxCommand& out);

namespace command_parser {
extern const FramingRules fmdxFraming;
}

#endif
