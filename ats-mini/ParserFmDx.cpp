#include "ParserFmDx.h"
#include "ParserUtils.h"

using namespace command_parser;

static FramingDecision frameFmDx(ByteSpan input) {
  return frameLine(input, fmdxFraming.isTerminator, FramingDecision::Complete);
}

const FramingRules command_parser::fmdxFraming = {frameFmDx, lineFeed};

ParseResult parseFmDx(ByteSpan frame, FmDxCommand& out) {
  out = {};
  using Id = FmDxCommand::Id;
  ByteSpan text;
  if (!stripLineEnding(frame, fmdxFraming.isTerminator, text)) return ParseResult::InvalidSyntax;
  if (text.size == 0) { out.id = Id::Cancel; return ParseResult::Ready; }
  ByteSpan value = drop(text, 1);
  switch (text.data[0]) {
    case 'x':
    case 'X':
      out.id = text.data[0] == 'x' ? Id::StartSession : Id::EndSession;
      return value.size == 0 ? ParseResult::Ready : ParseResult::InvalidSyntax;
    case 'M': out.id = Id::Mode; break;
    case 'T': out.id = Id::Tune; break;
    case 'C': out.id = Id::Seek; break;
    case 'D': out.id = Id::Deemphasis; break;
    case 'A': out.id = Id::Agc; break;
    case 'W': out.id = Id::Bandwidth; break;
    case 'Y': out.id = Id::Volume; break;
    case 'B': out.id = Id::ForcedMono; break;
    case 'I': {
      out.id = Id::ReportInterval;
      Cursor cursor(value);
      ByteSpan interval;
      if (cursor.field(',', interval)) {
        // Accept XDR-GTK's fast-detector flag; only the interval is applied.
        if (!equal(cursor.rest, "0") && !equal(cursor.rest, "1")) return ParseResult::InvalidArgument;
        value = interval;
      }
      break;
    }
    case 'Q':
      out.id = Id::Squelch;
      if (value.size == 0) return ParseResult::InvalidSyntax;
      return signedNumber(value, out.signed_value) ? ParseResult::Ready : ParseResult::InvalidArgument;
    case 'S':
      out.id = Id::Scan;
      if (value.size == 0) return ParseResult::Ready;
      switch (value.data[0]) {
        case 'a': out.id = Id::ScanFrom; break;
        case 'b': out.id = Id::ScanTo; break;
        case 'c': out.id = Id::ScanStep; break;
        case 'w': out.id = Id::ScanBandwidth; break;
        default: return ParseResult::UnknownCommand;
      }
      value = drop(value, 1);
      break;
    default: return ParseResult::UnknownCommand;
  }
  if (value.size == 0) return ParseResult::InvalidSyntax;
  return unsignedNumber(value, out.unsigned_value) ? ParseResult::Ready : ParseResult::InvalidArgument;
}
