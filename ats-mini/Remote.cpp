#include "Remote.h"
#include "UsbMode.h"
#include "TcpMode.h"
#include "BleMode.h"
#include "ParserAdhoc.h"
#include "ParserKenwood.h"
#include "ParserFmDx.h"
#include "TimeScreens.h"
#include <string.h>

static constexpr uint32_t REMOTE_INPUT_TIMEOUT_MS = 30000;

static void remoteTickSession(Stream& stream, RemoteState& state, RemoteProtocol protocol)
{
  const uint32_t now = millis();
  if(state.input.length && now - state.inputTimer >= REMOTE_INPUT_TIMEOUT_MS)
  {
    if(protocol == RemoteProtocol::Kenwood)
    {
      if(!state.input.ignoring) remoteKenwoodError(stream);
    }
    else if(protocol == RemoteProtocol::Adhoc) remoteAdhocTimeout(stream, state.input);
    discardFrame(state.input);
  }
  if(state.input.length || state.input.discarding || timeScreensOpened()) return;
  if(protocol == RemoteProtocol::Kenwood) remoteKenwoodTick(stream, state.kenwood);
  else if(protocol == RemoteProtocol::FmDx) remoteFmDxTick(stream, state.fmdx);
  else remoteAdhocTick(stream, state.adhoc);
}

// While Time Signals has the receiver chip, only the ad hoc commands for the
// encoder and for screenshots are carried out. FM-DX has no error reply.
static bool remoteRefuse(Stream& stream, RemoteProtocol protocol, ByteSpan frame)
{
  if(!timeScreensOpened()) return false;
  if(protocol == RemoteProtocol::Adhoc)
  {
    if(memchr("RreECc", frame.data[0], 6)) return false;
    remoteAdhocBusy(stream);
  }
  else if(protocol == RemoteProtocol::Kenwood) remoteKenwoodError(stream);
  return true;
}

// Normal polling and seek cancellation share framing, timestamps and resets.
// A null output means cancellation: skip ignored input, then suppress a command.
static bool remotePoll(Stream* output, RemoteState& state, RemoteReadInput readInput, RemoteProtocol protocol)
{
  const FramingRules& framing = protocol == RemoteProtocol::Kenwood
    ? command_parser::kenwoodFraming : protocol == RemoteProtocol::FmDx
    ? command_parser::fmdxFraming : command_parser::adhocFraming;
  for(size_t i = 0; i < FramerState::BUFFER_SIZE; ++i)
  {
    const bool scanning = protocol == RemoteProtocol::FmDx && state.fmdx.scanning;
    uint8_t byte;
    const InputEvent input = readInput(byte);
    if(input == InputEvent::SessionReset)
    {
      state = RemoteState{};
      return scanning;
    }
    // Observe connection changes before timeout or periodic output.
    if(output && i == 0) remoteTickSession(*output, state, protocol);
    if(input == InputEvent::NoData) return false;

    if(!output)
    {
      if(protocol == RemoteProtocol::FmDx) remoteFmDxPrepareAbort(state.fmdx, state.input);
      else ignoreCurrentFrame(state.input);
    }
    else if(protocol == RemoteProtocol::Adhoc) remoteAdhocEcho(*output, state.input, byte);

    ByteSpan frame;
    const FrameEvent event = feed(state.input, framing, byte, frame);
    state.inputTimer = millis();
    if(protocol == RemoteProtocol::FmDx) remoteFmDxFrameEvent(state.fmdx, event, frame, !output);
    if(!output)
    {
      // An ignored separator leaves no frame or discard in progress.
      if(event == FrameEvent::None && !state.input.length && !state.input.discarding)
        continue;
      return true;
    }

    switch(event)
    {
      case FrameEvent::None: continue;
      case FrameEvent::Ready:
        if(remoteRefuse(*output, protocol, frame)) return false;
        if(protocol == RemoteProtocol::Kenwood) return remoteKenwoodFrame(*output, state.kenwood, frame);
        if(protocol == RemoteProtocol::FmDx) return remoteFmDxFrame(*output, state.fmdx, frame);
        return remoteAdhocFrame(*output, state.adhoc, frame);
      case FrameEvent::FrameTooLong:
        if(protocol == RemoteProtocol::Kenwood) remoteKenwoodError(*output);
        else if(protocol == RemoteProtocol::Adhoc) remoteAdhocOverflow(*output);
        return false;
      default: return false;
    }
  }
  return false;
}

bool remoteLoop(Stream& stream, RemoteState& state, RemoteReadInput readInput, RemoteProtocol protocol)
{
  return remotePoll(&stream, state, readInput, protocol);
}

bool remoteConsumeAbortPending(RemoteState& state, RemoteReadInput readInput, RemoteProtocol protocol)
{
  return remotePoll(nullptr, state, readInput, protocol);
}

void remotePublishRds(const uint8_t* group)
{
  usbPublishRds(group);
  tcpPublishRds(group);
  blePublishRds(group);
}

void remoteRds(Stream& stream, const RemoteState& state, RemoteProtocol protocol, const uint8_t* group)
{
  if(protocol == RemoteProtocol::FmDx) remoteFmDxRds(stream, state.fmdx, group);
}
