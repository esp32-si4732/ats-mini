#include "Common.h"
#include "Utils.h"
#include "Menu.h"

#define SCAN_POINTS      200 // Number of frequencies to scan

struct ScanPoint
{
  uint8_t rssi;
  uint8_t snr;
};

static ScanPoint *scanData = nullptr;

static bool scanDataReady = false;

static uint32_t scanStartFreq; // Hz
static uint32_t scanStep;      // Hz
static uint16_t scanCount;
static uint8_t  scanMinRSSI;
static uint8_t  scanMaxRSSI;
static uint8_t  scanMinSNR;
static uint8_t  scanMaxSNR;

static inline uint8_t min(uint8_t a, uint8_t b) { return(a<b? a:b); }
static inline uint8_t max(uint8_t a, uint8_t b) { return(a>b? a:b); }

float scanGetRSSI(uint32_t freq)
{
  // Input frequency must be in range of existing data
  if(!scanDataReady || (freq<scanStartFreq) || ((freq-scanStartFreq)/scanStep>=scanCount))
    return(0.0);

  uint8_t result = scanData[(freq - scanStartFreq) / scanStep].rssi;
  return((result - scanMinRSSI) / (float)(scanMaxRSSI - scanMinRSSI + 1));
}

float scanGetSNR(uint32_t freq)
{
  // Input frequency must be in range of existing data
  if(!scanDataReady || (freq<scanStartFreq) || ((freq-scanStartFreq)/scanStep>=scanCount))
    return(0.0);

  uint8_t result = scanData[(freq - scanStartFreq) / scanStep].snr;
  return((result - scanMinSNR) / (float)(scanMaxSNR - scanMinSNR + 1));
}

// Tune and sample one point, yielding while waiting for completion.
static bool scanMeasure(uint32_t freq, uint8_t& rssi, uint8_t& snr)
{
  if(consumeAbortPending()) return(false);
  const uint32_t started = millis();
  uint32_t lastPoll = started;
  const uint16_t target = freqFromHz(freq, currentMode);
  rx.setFrequency(target);

  for(;;)
  {
    if(consumeAbortPending() || millis() - started >= TUNE_TIMEOUT_MS) return(false);
    if(millis() - lastPoll >= TUNE_POLL_INTERVAL_MS)
    {
      lastPoll = millis();
      if(rx.pollTuneStatus()) break;
    }
    delay(1);
  }

  // Do not attach measurements to a stale or unexpected frequency.
  if(rx.getCurrentFrequency() != target) return(false);
  rx.getCurrentReceivedSignalQuality();
  rssi = rx.getCurrentRSSI();
  snr = rx.getCurrentSNR();
  return(true);
}

bool scanSweep(uint32_t from, uint32_t to, uint32_t step, ScanSample sample, void *context)
{
  const Band *band = getCurrentBand();
  if(!step || !sample || from > to ||
     !isFreqInBand(band, from) || !isFreqInBand(band, to)) return(false);

  for(uint32_t freq = from;; freq += step)
  {
    uint8_t rssi, snr;
    if(!scanMeasure(freq, rssi, snr)) return(false);
    if(!sample(freqToHz(freqFromHz(freq, currentMode), currentMode), rssi, snr, context)) return(false);
    // Subtraction avoids overflow and allows an end not aligned to the step.
    if(to - freq < step) return(true);
    delay(1);
  }
}

static bool scanStore(uint32_t freq, uint8_t rssi, uint8_t snr, void *context)
{
  (void)freq;
  (void)context;
  scanData[scanCount++] = {rssi, snr};
  scanMinRSSI = min(rssi, scanMinRSSI);
  scanMaxRSSI = max(rssi, scanMaxRSSI);
  scanMinSNR = min(snr, scanMinSNR);
  scanMaxSNR = max(snr, scanMaxSNR);
  return(true);
}

// Run a local graph scan, retaining up to SCAN_POINTS samples for drawing.
void scanRun(uint32_t centerFreq, uint32_t step)
{
  if(!step) return;
  if(!scanData)
  {
    scanData = static_cast<ScanPoint *>(ps_malloc(SCAN_POINTS * sizeof(*scanData)));
    if(!scanData) return;
  }

  scanDataReady = false;
  scanStep = step;
  scanCount = 0;
  scanMinRSSI = scanMinSNR = 255;
  scanMaxRSSI = scanMaxSNR = 0;

  const Band *band = getCurrentBand();
  int64_t freq = ((int64_t)(centerFreq / step) - SCAN_POINTS / 2) * step;
  const int64_t span = (int64_t)step * (SCAN_POINTS - 1);
  if(freq + span > band->maximumFreq) freq = band->maximumFreq - span;
  if(freq < band->minimumFreq) freq = band->minimumFreq;
  scanStartFreq = freq;
  const uint32_t end = freq + span > band->maximumFreq ? band->maximumFreq : freq + span;

  const uint32_t savedFrequency = currentFrequency;
  muteOn(MUTE_TEMP, true);
  seekStop = false;
  // Scan without the SSB tuning or calibration offset.
  if(isSSB()) rx.setSSBBfo(0);
  scanSweep(scanStartFreq, end, step, scanStore, nullptr);
  if(isSSB()) rx.setFrequencyConfirmed(getReceiverFrequency(savedFrequency));
  // Restore the derived BFO and calibration before unmuting.
  updateFrequency(savedFrequency, false);
  muteOn(MUTE_TEMP, false);
  scanDataReady = scanCount != 0;
}
