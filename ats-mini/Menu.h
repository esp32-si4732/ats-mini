#ifndef MENU_H
#define MENU_H

#include "Common.h"

// Band Types
#define FM_BAND_TYPE  0
#define MW_BAND_TYPE  1
#define SW_BAND_TYPE  2
#define LW_BAND_TYPE  3

// Commands
#define CMD_NONE       0x0000
#define CMD_FREQ       0x0100
#define CMD_TUNE       0x0200 // Temporary main-screen tuning shortcut
#define CMD_BAND       0x1000 //-MENU MODE starts here
#define CMD_VOLUME     0x1100 // |
#define CMD_AGC        0x1200 // |
#define CMD_BANDWIDTH  0x1300 // |
#define CMD_STEP       0x1400 // |
#define CMD_MODE       0x1500 // |
#define CMD_MENU       0x1600 // |
#define CMD_SOFTMUTE   0x1700 // |
#define CMD_AVC        0x1800 // |
#define CMD_MEMORY     0x1900 // |
#define CMD_SEEK       0x1A00 // |
#define CMD_SCAN       0x1B00 // |
#define CMD_SQUELCH    0x1C00 //-+
#define CMD_SETTINGS   0x2000 //-SETTINGS MODE starts here
#define CMD_BRT        0x2100 // |
#define CMD_CAL        0x2200 // |
#define CMD_RDS        0x2300 // |
#define CMD_UTCOFFSET  0x2400 // |
#define CMD_FM_REGION  0x2500 // |
#define CMD_THEME      0x2600 // |
#define CMD_UI         0x2700 // |
#define CMD_ZOOM       0x2800 // |
#define CMD_SCROLL     0x2900 // |
#define CMD_SLEEP      0x2A00 // |
#define CMD_SLEEPMODE  0x2B00 // |
#define CMD_LOADEIBI   0x2C00 // |
#define CMD_USBMODE    0x2D00 // |
#define CMD_TCPMODE    0x2E00 // |
#define CMD_BLEMODE    0x2F00 // |
#define CMD_WIFIMODE   0x3000 // |
#define CMD_DATETIME   0x3100 // |
#define CMD_UPDATEFW   0x3200 // |
#define CMD_FM_STEREO  0x3300 // |
#define CMD_DSP_PATCHES 0x3400 // |
#define CMD_ABOUT      0x3500 // |
#define CMD_OFFTIMER   0x3600 // |
#define CMD_ANTCAP     0x3700 // |
#define CMD_ENC_ACCEL  0x3800 // |
#define CMD_AMP_CLASS  0x3900 // |
#define CMD_ALARMTIME  0x3A00 // |
#define CMD_ALARM      0x3B00 // |
#define CMD_ALARM_DISPLAY 0x3C00 // |
#define CMD_ALARM_BRT  0x3D00 //-+

// UI Layouts
#define UI_DEFAULT  0
#define UI_SMETER   1

// Seek modes
#define SEEK_DEFAULT  0
#define SEEK_SCHEDULE 1

//
// Data Types
//

typedef struct
{
  uint8_t idx;      // SI473X device bandwidth index
  const char *desc; // Bandwidth description
  uint32_t hz;     // Nominal filter width; 0 means automatic
} Bandwidth;

typedef struct
{
  uint32_t freq;    // Frequency in Hz
  uint8_t band;
  uint8_t mode;
  int8_t stepIdx;
  int8_t bandwidthIdx;
} VfoState;

typedef struct
{
  int step;         // Tuning step in Hz
  const char *desc; // Step description
  uint8_t spacing;  // Receiver seek spacing: 10 kHz for FM, 1 kHz for AM/SSB
} Step;

typedef struct
{
  uint8_t mode;     // Combination of RDS_* values
  const char *desc; // Mode description
} RDSMode;

//
// Global Variables
//

extern Band bands[];
extern uint8_t memoryIdx;
extern const UTCOffset utcOffsets[];
extern const char *bandModeDesc[];
extern const FMRegion fmRegions[];
extern const char *const fmStereoDesc[];
extern const char *const sleepModeDesc[];
extern const char *const uiLayoutDesc[];
extern const char *const usbModeDesc[];
extern const char *const tcpModeDesc[];
extern const char *const bleModeDesc[];
extern const char *const wifiModeDesc[];
extern const RDSMode rdsMode[];
extern int bandIdx;
extern VfoState vfos[2];
extern uint8_t vfoIdx;
extern bool vfoInitialized;

void initVfo();
VfoState captureVfo();
// Index must be 0 or 1. The active VFO reflects live receiver settings.
VfoState getVfo(uint8_t index);
bool selectVfo(uint8_t index);
void copyVfo();
// Apply a frequency in the current band and refresh station information.
// Callers handle validation, VFO bookkeeping and saving preferences.
bool applyFrequency(uint32_t freq);
// A preferred mode selects bands with that default mode and applies it before tuning.
bool setVfoFrequency(uint8_t index, uint32_t freq, int8_t preferredMode = -1);
bool setMode(uint8_t mode);

uint8_t seekMode(bool toggle = false);
void drawSideBar(uint16_t cmd, int x, int y);
bool doSideBar(uint16_t cmd, int16_t enc, int16_t enca);
void doSelectDigit(int16_t enc);
bool clickHandler(uint16_t cmd, bool shortPress);
void selectBand(uint8_t idx, bool drawLoadingPatch = true);
void applyFmStereo();
int getTotalBands();
int getTotalModes();
int getTotalFMRegions();
int getTotalFMStereoModes();
int getTotalSleepModes();
int getTotalUILayouts();
int getTotalUSBModes();
int getTotalTCPModes();
int getTotalBluetoothModes();
int getTotalWiFiModes();
Band *getCurrentBand();
uint8_t getFreqInputPos();
int getFreqInputStep();
const Step *getCurrentStep();
const Bandwidth *getCurrentBandwidth();
const Bandwidth *getDefaultBandwidth();
bool setBandwidthHz(uint32_t hz);
// Temporarily select an FM/AM band and bandwidth covering the range; restore
// receiver settings afterward without requesting a preferences save.
bool scanBandRange(uint32_t from, uint32_t to, uint32_t step, uint32_t bandwidth,
                   ScanSample sample, void *context);
uint8_t getRDSMode();
int getTotalRDSModes();

int8_t getCurrentUTCOffset();
int getTotalUTCOffsets();

void doSoftMute(int16_t enc);
void doAgc(int16_t enc);
void doAvc(int16_t enc);
void doFmRegion(int16_t enc);
void doFmStereo(int16_t enc);
void doRDSMode(int16_t enc);
void doBandwidth(int16_t enc);
void doVolume(int16_t enc);
void doSquelch(int16_t enc);
void doBrt(int16_t enc);
void doCal(int16_t enc);
void doStep(int16_t enc);
void doMode(int16_t enc);
void doBand(int16_t enc);

#endif // MENU_H
