#ifndef REMOTE_FMDX_H
#define REMOTE_FMDX_H

#include <Arduino.h>
#include "Parser.h"

// Owned only by TCP; USB and BLE do not use the xdrd handshake.
class FmDxAuth {
public:
  bool begin(Stream& stream); // Load the configured password and send a challenge.
  bool pending() const { return expected[0] != '\0'; }
  void reset() { expected[0] = '\0'; started = 0; }
  // Return false to close the connection; pending() indicates completion.
  // Caller handles connection resets. Borrows the session's frame buffer and
  // stops after the reply, leaving subsequent commands unread.
  bool poll(Stream& stream, FramerState& input);

private:
  char expected[41] = {}; // Expected SHA-1 hex digest; empty after authentication.
  uint32_t started = 0;
};

struct FmDxState {
  bool active = false;
  uint16_t interval = 500;
  uint32_t reportTimer = 0;
  uint32_t frequency = UINT32_MAX;
  uint32_t bandwidth = UINT32_MAX;
  uint8_t mode = 0xff;
  uint8_t agc = 0xff;
  uint32_t scanFrom = 0; // Hz
  uint32_t scanTo = 0;
  uint32_t scanStep = 0;
  uint32_t scanBandwidth = 0; // Hz; zero selects the mode default.
  bool scanning = false;
  bool cancelPending = false; // Consume the rest of a scan-cancelling command.
};

// Consume the borrowed frame synchronously; return whether the display needs updating.
bool remoteFmDxFrame(Stream& stream, FmDxState& state, ByteSpan frame);
// Abort polling preserves scan cancellation frames; observe framing events in both polling modes.
void remoteFmDxPrepareAbort(FmDxState& state, FramerState& input);
void remoteFmDxFrameEvent(FmDxState& state, FrameEvent event, ByteSpan frame, bool abort);
void remoteFmDxTick(Stream& stream, FmDxState& state);
// Forward one group already read by the main RDS decoder; never read the FIFO here.
void remoteFmDxRds(Stream& stream, const FmDxState& state, const uint8_t* group);

#endif
