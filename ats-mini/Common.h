#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>
#include <atomic>
#include "Display.h"
#include <SI4735-fixed.h>

static constexpr uint16_t DISPLAY_WIDTH  = 320;
static constexpr uint16_t DISPLAY_HEIGHT = 170;
static constexpr uint32_t BACKGROUND_REFRESH_TIME = 5000; // Fallback screen refresh and date/time alternation interval (ms).
static constexpr uint32_t BMP_FILE_SIZE = 66 + (uint32_t)DISPLAY_WIDTH * DISPLAY_HEIGHT * 2;

// Shorthands for the LovyanGFX fonts used by the UI
static constexpr const lgfx::IFont* FONT_DEFAULT = &lgfx::fonts::Font0;  // 6x8 system font
static constexpr const lgfx::IFont* FONT_SMALL   = &lgfx::fonts::Font2;  // 16px general UI text
static constexpr const lgfx::IFont* FONT_LARGE   = &lgfx::fonts::Font4;  // 26px values and titles
static constexpr const lgfx::IFont* FONT_DIGITS  = &lgfx::fonts::Font7;  // 48px 7-segment digits

#define RECEIVER_DESC  "ESP32-SI4732 Receiver"
#define RECEIVER_NAME  "ATS-Mini"
#define FIRMWARE_URL   "https://github.com/esp32-si4732/ats-mini"
#define MANUAL_URL     "https://esp32-si4732.github.io/ats-mini/manual.html"
#define AUTHORS_LINE1  "Authors: PU2CLR (Ricardo Caratti),"
#define AUTHORS_LINE2  "Volos Projects, Ralph Xavier, Sunnygold,"
#define AUTHORS_LINE3  "Goshante, G8PTN (Dave), R9UCL (Max Arnold),"
#define AUTHORS_LINE4  "Marat Fayzullin"

#define VER_APP        250  // Firmware version
#define VER_OTA          1  // OTA compatibility; bump when a full USB flash is required
#define VER_SETTINGS    71  // Settings version
#define VER_MEMORIES    71  // Memories version
#define VER_BANDS       73  // Bands and VFO slots version
#define VER_STORAGE      0  // LittleFS storage version

// Modes
#define FM            0
#define LSB           1
#define USB           2
#define AM            3

// RDS Modes
#define RDS_OFF       0b00000000  // Off
#define RDS_PS        0b00000001  // Station name
#define RDS_CT        0b00000010  // Time
#define RDS_PI        0b00000100  // PI code
#define RDS_RT        0b00001000  // Radio text
#define RDS_PT        0b00010000  // Program type
#define RDS_RBDS      0b00100000  // Use US PTYs

// DSP patch options
#define DSP_PATCHES_DEFAULT      0

// FM stereo modes
#define FM_STEREO_AUTO 0 // Let the receiver blend down to mono on weak signals
#define FM_STEREO_MONO 1 // Force mono audio

// Sleep modes
#define SLEEP_ALARM      0 // Receiver off, ESP32 light sleep, wake up at the alarm time
#define SLEEP_CLOCK      1 // Receiver off, ESP32 light sleep, show the time on a dimmed display
#define SLEEP_LOCKED     2 // Lock the encoder
#define SLEEP_UNLOCKED   3 // Do not lock the encoder
#define SLEEP_LIGHT      4 // ESP32 light sleep

// Alarm
#define ALARM_DEFAULT_TIME (7 * 60) // Minutes since local midnight
#define ALARM_DISPLAY_OFF   0       // Alarm sleep mode turns the display off
#define ALARM_DISPLAY_CLOCK 1       // Alarm sleep mode shows the clock and an alarm symbol
#define ALARM_CLOCK_BRIGHTNESS 10   // Default backlight level while showing the clock in sleep

#if defined(LILYGO_SI473X)

// SI4732/5 PINs for LilyGo T-Embed SI473x Shield
#define PIN_POWER_ON  46            // GPIO46   Board/shield power enable (1 = Enable)
#define RESET_PIN     16            // GPIO16   SI4732/5 Reset
#define ESP32_I2C_SCL  8            // GPIO8    SI4732/5 Clock
#define ESP32_I2C_SDA 18            // GPIO18   SI4732/5 Data
#define AUDIO_MUTE    -1            // No separate audio clamp
#define PIN_AMP_EN    17            // GPIO17   Amplifier control (0 = Enable)
#define AMP_ENABLE_LEVEL LOW

// Display PINs
#define PIN_LCD_BL    15            // GPIO15   LCD backlight (PWM brightness control)
// All other pins are defined in the LovyanGFX configuration

// Rotary Enconder PINs
#define ENCODER_PIN_A  2            // GPIO02
#define ENCODER_PIN_B  1            // GPIO01
#define ENCODER_PUSH_BUTTON 0       // GPIO0

#else

// SI4732/5 PINs
#define PIN_POWER_ON  15            // GPIO15   External LDO regulator enable (1 = Enable)
#define RESET_PIN     16            // GPIO16   SI4732/5 Reset
#define ESP32_I2C_SCL 17            // GPIO17   SI4732/5 Clock
#define ESP32_I2C_SDA 18            // GPIO18   SI4732/5 Data
#define AUDIO_MUTE     3            // GPIO3    Hardware L/R mute, controlled by firmware (1 = Mute)
#define PIN_AMP_EN    10            // GPIO10   Hardware Audio Amplifer enable (1 = Enable)
#define AMP_ENABLE_LEVEL HIGH

// Display PINs
#define PIN_LCD_BL    38            // GPIO38   LCD backlight (PWM brightness control)
// All other pins are defined in the LovyanGFX configuration

// Rotary Enconder PINs
#define ENCODER_PIN_A  2            // GPIO02
#define ENCODER_PIN_B  1            // GPIO01
#define ENCODER_PUSH_BUTTON 21      // GPIO21

#endif

// Compute number of items in an array
#define ITEM_COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define LAST_ITEM(array)  (ITEM_COUNT(array) - 1)

// BFO and Calibration limits (MAX_BFO + MAX_CAL <= 16000)
#define MAX_BFO       14000  // Maximum SSB offset from the receiver frequency, in Hz
#define MAX_CAL       2000   // Maximum range for currentCAL = +/- MAX_CAL

// Network connection modes
#define NET_OFF        0 // Do not connect to the network
#define NET_AP_ONLY    1 // Create access point, do not connect to network
#define NET_AP_CONNECT 2 // Create access point, connect to a network normally, if possible
#define NET_CONNECT    3 // Connect to a network normally, if possible
#define NET_SYNC       4 // Connect to sync time, then disconnect

// Bluetooth modes
#define BLE_OFF        0 // Bluetooth is disabled
#define BLE_ADHOC      1 // Ad hoc BLE serial protocol
#define BLE_KENWOOD    2 // Kenwood CAT over BLE serial
#define BLE_FMDX       3 // FM-DX protocol over BLE serial
#define BLE_HID        4 // BLE HID central
#define BLE_UNPAIR_ALL 5 // Clear all BLE bonds, then disable Bluetooth

// USB modes
#define USB_OFF        0 // USB is disabled
#define USB_ADHOC      1 // Ad hoc serial protocol
#define USB_KENWOOD    2 // Kenwood CAT protocol
#define USB_FMDX       3 // FM-DX protocol

// TCP modes
#define TCP_OFF        0 // TCP control is disabled
#define TCP_ADHOC      1 // Ad hoc protocol over TCP
#define TCP_KENWOOD    2 // Kenwood CAT over TCP
#define TCP_FMDX       3 // FM-DX protocol over TCP

//
// Data Types
//

typedef struct
{
  const char *bandName;   // Band description
  uint8_t bandType;       // Band type (FM, MW, or SW)
  uint8_t bandMode;       // Current mode (FM, AM, LSB, or USB)
  uint8_t defaultMode;    // Factory mode; not overwritten by preferences
  uint32_t minimumFreq;   // Minimum frequency of the band in Hz
  uint32_t maximumFreq;   // Maximum frequency of the band in Hz
  uint32_t currentFreq;   // Default or current frequency in Hz
  int8_t currentStepIdx;  // Default frequency step
  int8_t bandwidthIdx;    // Index of the table bandwidthFM, bandwidthAM or bandwidthSSB;
  int16_t usbCal;         // USB calibration value
  int16_t lsbCal;         // LSB calibration value
} Band;

typedef struct __attribute__((packed))
{
  uint32_t freq;          // Frequency (Hz)
  uint8_t  band;          // Band
  uint8_t  mode;          // Modulation
  char     name[10];      // Name
} Memory;

typedef struct
{
  uint32_t freq;          // Frequency in Hz
  const char *name;       // Frequency name
} NamedFreq;

typedef struct
{
  int8_t offset;          // UTC offset in 15 minute intervals
  const char *desc;       // Short description
} UTCOffset;

typedef struct
{
  // From https://www.skyworksinc.com/-/media/Skyworks/SL/documents/public/application-notes/AN332.pdf
  // Property 0x1100. FM_DEEMPHASIS
  uint8_t value;
  const char* desc;
} FMRegion;

//
// Global Variables
//

extern SI4735_fixed rx;
extern LGFX_Sprite spr;
extern LGFX tft;

extern bool pushAndRotate;
extern volatile bool seekStop;
extern uint8_t rssi;
extern uint8_t snr;

extern uint8_t volume;
extern uint8_t currentSquelch[];
extern uint32_t currentFrequency;  // Hz
extern uint8_t currentMode;
extern uint16_t currentCmd;
extern uint16_t currentBrt;
extern uint16_t currentSleep;
extern uint8_t sleepModeIdx;
extern uint16_t alarmTime;
extern uint8_t alarmDisplayIdx;
extern uint8_t alarmClockBrt;
extern bool zoomMenu;
extern int8_t scrollDirection;
extern bool encoderHalfStep;
extern bool dialVolume;
extern bool encoderAcceleration;
extern uint8_t utcOffsetIdx;
extern uint8_t uiLayoutIdx;

extern int8_t FmAgcIdx;
extern int8_t AmAgcIdx;
extern int8_t SsbAgcIdx;
extern int8_t AmAvcIdx;
extern int8_t SsbAvcIdx;
extern bool ssbAvcHold;
extern int8_t AmSoftMuteIdx;
extern int8_t SsbSoftMuteIdx;
extern uint8_t rdsModeIdx;
extern uint8_t usbModeIdx;
extern uint8_t tcpModeIdx;
extern uint8_t bleModeIdx;
extern uint8_t wifiModeIdx;
extern uint8_t FmRegionIdx;
extern uint8_t fmStereoIdx;
extern bool audioClamp;
extern bool autoAntennaCapacitor;
extern uint8_t dspPatchesIdx;

extern int8_t agcIdx;
extern int8_t agcNdx;
extern int8_t softMuteMaxAttIdx;
extern uint8_t disableAgc;

extern const int CALMax;

static inline bool isSSB() { return(currentMode>FM && currentMode<AM); }

void useBand(Band *band);
void setEncoderHalfStep(bool enabled);
uint16_t getReceiverFrequency(uint32_t freq);
int getCurrentBFO();
bool updateFrequency(int64_t newFreq, bool wrap = true);
bool doSeek(int16_t enc, int16_t enca);
// FM/AM hardware seek; return whether the display needs updating.
bool seekStation(bool up);
bool clickFreq(bool shortPress);
uint8_t doAbout(int16_t enc);
bool consumeAbortPending();

// Battery.cpp
constexpr float DEFAULT_BATTERY_FACTOR = 1.702f; // Millivolts per ADC count
extern float batteryFactor;
float batteryMonitor(float factor = batteryFactor);
float batteryCalibrationFactor(float measuredVolts);
bool drawBattery(int x, int y);

// Scan.c (frequencies and steps in Hz)
using ScanSample = bool (*)(uint32_t freq, uint8_t rssi, uint8_t snr, void *context);
// Synchronous sweep within the current band/mode/bandwidth. Callback receives
// actual tuned Hz and native RSSI/SNR; it must not retune or change radio settings.
// Return false from the callback to stop the sweep.
// Caller owns muting, BFO setup, seekStop reset and tuning restoration.
// False means invalid range, cancellation or tune failure.
bool scanSweep(uint32_t from, uint32_t to, uint32_t step, ScanSample sample, void *context);
void scanRun(uint32_t centerFreq, uint32_t step);
float scanGetRSSI(uint32_t freq);
float scanGetSNR(uint32_t freq);

// Station.c
const char *getStationName();
const char *getRadioText();
const char *getProgramInfo();
const char *getRdsTime();
uint16_t getRdsPiCode();
void clearStationInfo();
bool checkRds();
bool identifyFrequency(uint32_t freq, bool periodic = false);

// Wi-Fi and Bluetooth LE TX power settings
constexpr int8_t WIFI_POWER_DEFAULT_DBM = 17; // 16.5 dBm, displayed as 17 dBm
constexpr int8_t BLE_POWER_DEFAULT_DBM = 0;   // Whole dBm
struct BlePowerOption
{
  int8_t dbm;
  int8_t level; // SDK enum
};

extern const int8_t wifiPowerOptions[]; // Integer dBm labels
extern const size_t wifiPowerCount;
extern const BlePowerOption blePowerOptions[];
extern const size_t blePowerCount;
extern std::atomic<int8_t> wifiPowerDbm;
extern int8_t blePowerDbm;

bool wifiPowerValid(int power);
bool blePowerValid(int power);
bool wifiApplyPower();
void bleApplyPower();

// Network.cpp
int8_t getWiFiStatus();
char *getWiFiIPAddress();
static constexpr size_t RECEIVER_NAME_MAX = 16;
extern String receiverName;
String receiverHostname(String name);
bool receiverNameValid(const String &name);
void netInit(uint8_t netMode);
void netStop();
bool ntpIsAvailable();

void netSetScanHidden(bool enabled);
void netRequestConnect();
bool netTickTime();

// Shared receiver control actions. Return whether the display needs updating.
bool handleRotation(int16_t enc, int16_t accelerated, bool pressed = false);
bool handleClick(bool shortPress);

#endif // COMMON_H
