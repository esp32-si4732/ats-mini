#include "Common.h"
#include "Menu.h"
#include "Utils.h"
#include "Storage.h"
#include "RemoteFmDx.h"
#include "ParserFmDx.h"
#include "ParserUtils.h"

#include <esp_random.h>
#include <mbedtls/sha1.h>

bool FmDxAuth::begin(Stream& stream)
{
  static const char hex[] = "0123456789abcdef";
  // XDR-GTK expects a 16-character salt followed by LF.
  uint8_t random[8];
  esp_fill_random(random, sizeof(random));
  char salt[sizeof(random) * 2 + 1];
  for(size_t i = 0; i < sizeof(random); i++)
  {
    salt[i * 2] = hex[random[i] >> 4];
    salt[i * 2 + 1] = hex[random[i] & 15];
  }
  salt[sizeof(salt) - 1] = '\0';

  Preferences networkPrefs;
  networkPrefs.begin("network", true, STORAGE_PARTITION);
  const String challenge = String(salt) + networkPrefs.getString("loginpassword", "");
  networkPrefs.end();
  uint8_t digest[20];
  if(mbedtls_sha1((const unsigned char*)challenge.c_str(), challenge.length(), digest) != 0)
    return false;
  for(size_t i = 0; i < sizeof(digest); i++)
  {
    expected[i * 2] = hex[digest[i] >> 4];
    expected[i * 2 + 1] = hex[digest[i] & 15];
  }
  expected[40] = '\0';
  started = millis();
  stream.printf("%s\n", salt);
  return true;
}

bool FmDxAuth::poll(Stream& stream, FramerState& input)
{
  static constexpr uint32_t AUTH_TIMEOUT_MS = 10000;
  if(millis() - started >= AUTH_TIMEOUT_MS) return false;
  // Borrow the normal session buffer, leaving any queued x command unread.
  for(size_t i = 0; i < FramerState::BUFFER_SIZE; i++)
  {
    const int byte = stream.read();
    if(byte < 0) return true;
    ByteSpan frame, text;
    const FrameEvent event = feed(input, command_parser::fmdxFraming, byte, frame);
    if(event == FrameEvent::None) continue;
    if(event == FrameEvent::Ready &&
       command_parser::stripLineEnding(frame, command_parser::fmdxFraming.isTerminator, text) &&
       text.size == 40)
    {
      uint8_t difference = 0;
      for(size_t j = 0; j < text.size; j++) difference |= text.data[j] ^ expected[j];
      if(!difference)
      {
        expected[0] = '\0';
        stream.print("o1,0\n");
        return true;
      }
    }
    stream.print("a\n");
    return false;
  }
  return true;
}

static uint8_t fmDxMode()
{
  return currentMode == FM ? 0 : 1;
}

// Server presets: auto, high gain, low gain, medium gain.
static int fmDxGain(uint32_t preset)
{
  const int maximum = currentMode == FM ? 27 : isSSB() ? 1 : 37;
  switch(preset)
  {
    case 0: return 0;
    case 1: return 1;
    case 2: return maximum;
    default: return (maximum + 1) / 2;
  }
}

static uint8_t fmDxAgc()
{
  uint8_t closest = 0;
  for(uint8_t i = 1; i < 4; i++)
    if(abs(agcIdx - fmDxGain(i)) < abs(agcIdx - fmDxGain(closest))) closest = i;
  return closest;
}

static void fmDxFrequency(Stream& stream, FmDxState& state)
{
  state.frequency = currentFrequency;
  state.mode = fmDxMode();
  stream.printf("M%u\nT%lu,%d\n", state.mode,
                (unsigned long)(currentFrequency / 1000), getCurrentStep()->step / 1000);
}

void remoteFmDxTick(Stream& stream, FmDxState& state)
{
  const uint32_t now = millis();
  if(!state.active || now - state.reportTimer < state.interval) return;
  state.reportTimer = now;
  if(state.frequency != currentFrequency || state.mode != fmDxMode()) fmDxFrequency(stream, state);
  const uint32_t bandwidth = getCurrentBandwidth()->hz;
  if(state.bandwidth != bandwidth)
  {
    state.bandwidth = bandwidth;
    stream.printf("W%lu\n", (unsigned long)bandwidth);
  }
  const uint8_t agc = fmDxAgc();
  if(state.agc != agc)
  {
    state.agc = agc;
    stream.printf("A%u\n", agc);
  }
  rx.getCurrentReceivedSignalQuality();
  const bool pilot = currentMode == FM && rx.getCurrentPilot();
  const bool mono = currentMode == FM && fmStereoIdx == FM_STEREO_MONO;
  // Convert dBµV to dBf (+11.25); CCI, ACI and measured bandwidth are unavailable.
  stream.printf("S%c%u.25,0,0,-1\n", mono ? (pilot ? 'S' : 'M') : (pilot ? 's' : 'm'),
                (unsigned int)rx.getCurrentRSSI() + 11);
}

void remoteFmDxRds(Stream& stream, const FmDxState& state, const uint8_t* group)
{
  if(!state.active) return;
  char report[29]; // Optional Pxxxx?? line, R + 18 hex digits + LF, NUL.
  char *p = report;
  static const char hex[] = "0123456789ABCDEF";
  const uint8_t piErrors = group[8] >> 6;
  if(piErrors != 3)
  {
    *p++ = 'P';
    for(int i = 0; i < 2; i++) { *p++ = hex[group[i] >> 4]; *p++ = hex[group[i] & 15]; }
    // Block A: 0 = clean, 1 = 1–2 corrected bits, 2 = 3–5 corrected bits.
    for(uint8_t i = 0; i < piErrors; i++) *p++ = '?';
    *p++ = '\n';
  }
  *p++ = 'R';
  for(int i = 0; i < 9; i++) { *p++ = hex[group[i] >> 4]; *p++ = hex[group[i] & 15]; }
  *p++ = '\n';
  *p = '\0';
  stream.print(report);
}

static bool fmDxSetMode(uint32_t value)
{
  if(value > 1) return false;
  const uint8_t mode = value == 0 ? FM : AM;
  if((currentMode == FM) == (mode == FM)) return setVfoFrequency(vfoIdx, currentFrequency, mode);
  // Select the first matching band using its remembered frequency.
  for(int i = 0; i < getTotalBands(); i++)
  {
    if((bands[i].bandType == FM_BAND_TYPE) != (mode == FM)) continue;
    return setVfoFrequency(vfoIdx, bands[i].currentFreq, mode);
  }
  return false;
}

struct FmDxScanOutput {
  Stream& stream;
  FmDxState& state;
  bool first = true;
};

static bool fmDxScanSample(uint32_t frequency, uint8_t rssi, uint8_t snr, void *context)
{
  (void)snr;
  auto& output = *static_cast<FmDxScanOutput *>(context);
  if(!output.state.active || !output.state.scanning) return false;
  char point[32];
  const int length = snprintf(point, sizeof(point), "%c%lu=%u.25",
                              output.first ? 'U' : ',', (unsigned long)(frequency / 1000),
                              (unsigned int)rssi + 11);
  output.first = false;
  return output.stream.write((const uint8_t*)point, length) == (size_t)length;
}

static bool fmDxScan(Stream& stream, FmDxState& state)
{
  FmDxScanOutput output{stream, state};
  state.scanning = true;
  const bool complete = scanBandRange(state.scanFrom, state.scanTo, state.scanStep,
                                     state.scanBandwidth, fmDxScanSample, &output);
  state.scanning = false;
  if(!output.first && state.active)
  {
    // Spectrum Graph recognizes a trailing comma as an incomplete sweep.
    stream.print(complete ? "\n" : ",\n");
  }
  return true; // Refresh station information cleared by temporary band selection.
}

static bool remoteFmDxCommand(Stream& stream, FmDxState& state, const FmDxCommand& command)
{
  using Id = FmDxCommand::Id;
  if(!state.active && command.id != Id::StartSession) return false;
  const uint32_t value = command.unsigned_value;
  switch(command.id)
  {
    case Id::StartSession:
      state = FmDxState{};
      state.active = true;
      stream.print("\nOK\n");
      fmDxFrequency(stream, state);
      return false;
    case Id::EndSession:
      state.active = false;
      return false;
    case Id::Cancel:
      return false; // During a seek, the shared abort poll consumes this frame.
    case Id::Tune:
      if(value > UINT32_MAX / 1000) return false;
      if(!setVfoFrequency(vfoIdx, value * 1000, FM) &&
         !setVfoFrequency(vfoIdx, value * 1000, AM)) return false;
      fmDxFrequency(stream, state);
      return true;
    case Id::Seek:
    {
      if(value != 1 && value != 2) return false;
      const uint32_t previous = currentFrequency;
      if(!seekStation(value == 2)) return false;
      if(currentFrequency != previous) prefsRequestSave(SAVE_CUR_BAND);
      if(state.active) fmDxFrequency(stream, state);
      return true;
    }
    case Id::Mode:
      if(!fmDxSetMode(value)) return false;
      fmDxFrequency(stream, state);
      return true;
    case Id::Bandwidth:
      if(!setBandwidthHz(!value && currentMode == AM ? getDefaultBandwidth()->hz : value)) return false;
      state.bandwidth = getCurrentBandwidth()->hz;
      stream.printf("W%lu\n", (unsigned long)state.bandwidth);
      return true;
    case Id::Volume:
      if(value > 100) return false;
      doVolume(scaleLevel(value, 100, 63) - volume);
      stream.printf("Y%u\n", scaleLevel(volume, 63, 100));
      return true;
    case Id::Agc:
      if(value > 3) return false;
      doAgc(fmDxGain(value) - agcIdx);
      state.agc = fmDxAgc();
      stream.printf("A%u\n", state.agc);
      return true;
    case Id::Squelch:
    {
      const int32_t level = command.signed_value;
      // Stereo-only squelch is not implemented; reject it without changing RSSI squelch.
      if(level < 0 || level > 127) return false;
      // RSSI is integer dBµV: RSSI + 11.25 >= level means RSSI >= level - 11.
      const uint8_t threshold = level > 11 ? level - 11 : 0;
      bool changed = false;
      // The server sends Q0 before M0: disable squelch across mode changes.
      for(int mode = 0; mode < getTotalModes(); mode++)
      {
        if(level && mode != currentMode) continue;
        if(currentSquelch[mode] == threshold) continue;
        currentSquelch[mode] = threshold; // FM-DX thresholds always use RSSI.
        changed = true;
      }
      if(changed) prefsRequestSave(SAVE_SETTINGS);
      stream.printf("Q%ld\n", (long)level);
      return true;
    }
    case Id::ForcedMono:
      if(value > 1 || currentMode != FM) return false;
      doFmStereo((int)value - fmStereoIdx);
      stream.printf("B%u\n", fmStereoIdx);
      return true;
    case Id::Deemphasis:
    {
      if(value > 2) return false;
      const uint8_t region = value == 1 ? 1 : 0;
      doFmRegion((int)region - FmRegionIdx);
      // Region affects program-type labels, not which RDS fields are displayed.
      uint8_t flags = getRDSMode() & ~RDS_RBDS;
      if(region && (flags & RDS_PT)) flags |= RDS_RBDS;
      for(int i = 0; i < getTotalRDSModes(); i++)
        if(rdsMode[i].mode == flags && i != rdsModeIdx) { doRDSMode(i - rdsModeIdx); break; }
      stream.printf("D%u\n", FmRegionIdx);
      return true;
    }
    case Id::ReportInterval:
      if(value > 1000) return false;
      state.interval = value < 100 ? 100 : value;
      stream.printf("I%u\n", state.interval);
      return false;
    case Id::ScanFrom:
    case Id::ScanTo:
    case Id::ScanStep:
      if(value > UINT32_MAX / 1000) return false;
      if(command.id == Id::ScanFrom) state.scanFrom = value * 1000;
      else if(command.id == Id::ScanTo) state.scanTo = value * 1000;
      else state.scanStep = value * 1000;
      return false;
    case Id::ScanBandwidth:
      state.scanBandwidth = value;
      return false;
    case Id::Scan:
      return fmDxScan(stream, state);
    default: return false;
  }
}

static void remoteFmDxCancelFrame(FmDxState& state, ByteSpan frame)
{
  state.cancelPending = false;
  FmDxCommand command;
  if(parseFmDx(frame, command) == ParseResult::Ready && command.id == FmDxCommand::Id::EndSession)
    state.active = false;
}

bool remoteFmDxFrame(Stream& stream, FmDxState& state, ByteSpan frame)
{
  if(state.cancelPending)
  {
    remoteFmDxCancelFrame(state, frame);
    return false;
  }
  FmDxCommand command;
  if(parseFmDx(frame, command) != ParseResult::Ready) return false;
  return remoteFmDxCommand(stream, state, command);
}

void remoteFmDxPrepareAbort(FmDxState& state, FramerState& input)
{
  // Retain the cancelling frame during a sweep so X can close the session.
  // Other commands are consumed, including tails received after the sweep.
  if(state.scanning) state.cancelPending = true;
  else ignoreCurrentFrame(input);
}

void remoteFmDxFrameEvent(FmDxState& state, FrameEvent event, ByteSpan frame, bool abort)
{
  if(event == FrameEvent::FrameTooLong || event == FrameEvent::DiscardComplete)
    state.cancelPending = false;
  else if(abort && state.scanning && event == FrameEvent::Ready)
    remoteFmDxCancelFrame(state, frame);
}
