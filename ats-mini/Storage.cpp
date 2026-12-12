#include "Common.h"
#include "Storage.h"
#include "Themes.h"
#include "Utils.h"
#include "Menu.h"
#include "Memories.h"
#include <LittleFS.h>
#include "nvs_flash.h"

// Time of inactivity to start writing preferences
#define STORE_TIME    10000

// Preferences saved here
Preferences prefs;

String prefsReceiverName()
{
  Preferences network;
  char name[RECEIVER_NAME_MAX + 1] = {};
  if(network.begin("network", true, STORAGE_PARTITION) && network.isKey("receivername"))
    network.getString("receivername", name, sizeof(name));
  return receiverNameValid(name)? String(name) : String();
}

bool prefsSaveReceiverName(const String &name)
{
  Preferences network;
  if(!network.begin("network", false, STORAGE_PARTITION)) return false;
  if(name.isEmpty()) return !network.isKey("receivername") || network.remove("receivername");
  return network.putString("receivername", name) == name.length();
}

static uint32_t itIsTimeToSave = 0;       // Preferences to save, or 0 for none
static bool savingPrefsFlag    = false;   // TRUE: Saving preferences
static uint32_t storeTime      = millis();

// To store any change to preferences, we need at least STORE_TIME
// milliseconds of inactivity.
void prefsRequestSave(uint32_t what, bool now)
{
  // Underflow is ok here, see prefsTickTime()
  storeTime = millis() - (now? STORE_TIME : 0);
  itIsTimeToSave |= what;
}

void prefsTickTime()
{
  // Save configuration if requested
  if(itIsTimeToSave && ((millis() - storeTime) >= STORE_TIME))
  {
    prefsSave(itIsTimeToSave);
    storeTime = millis();
    itIsTimeToSave = 0;
  }
}

// Return true if preferences have been written
bool prefsAreWritten()
{
  bool result = savingPrefsFlag;
  savingPrefsFlag = false;
  return(result);
}

// Invlaidate all currently saved preferences
void prefsInvalidate()
{
  static const char *sections[] =
  { "settings", "memories", "bands", "network", 0 };

  // Clear all applicable sections
  for(int j = 0 ; sections[j] ; ++j)
  {
    prefs.begin(sections[j], false, STORAGE_PARTITION);
    prefs.clear();
    prefs.end();
  }
}

struct SavedBand
{
  uint32_t currentFreq;   // Current frequency in Hz
  uint8_t bandMode;       // Band mode (FM, AM, LSB, or USB)
  int8_t currentStepIdx;  // Current frequency step
  int8_t bandwidthIdx;    // Index of the table bandwidthFM, bandwidthAM or bandwidthSSB;
  int16_t usbCal;         // USB calibration value
  int16_t lsbCal;         // LSB calibration value
};

void prefsSaveBand(uint8_t idx, bool openPrefs)
{
  SavedBand value;
  char name[32];

  // Will be saving to bands
  if(openPrefs) prefs.begin("bands", false, STORAGE_PARTITION);

  // Compose preference name and value
  sprintf(name, "Band-%d", idx);
  value.currentFreq    = bands[idx].currentFreq;     // Frequency
  value.bandMode       = bands[idx].bandMode;        // Modulation
  value.currentStepIdx = bands[idx].currentStepIdx;  // Step
  value.bandwidthIdx   = bands[idx].bandwidthIdx;    // Bandwidth
  value.usbCal         = bands[idx].usbCal;          // USB Calibration
  value.lsbCal         = bands[idx].lsbCal;          // LSB Calibration

  // Write a preference
  prefs.putBytes(name, &value, sizeof(value));

  // Done with band preferences
  if(openPrefs) prefs.end();
}

bool prefsLoadBand(uint8_t idx, bool openPrefs)
{
  SavedBand value;
  char name[32];

  // Will be loading from bands
  if(openPrefs) prefs.begin("bands", true, STORAGE_PARTITION);

  // Compose preference name
  sprintf(name, "Band-%d", idx);

  // Read preference
  bool result = prefs.getBytes(name, &value, sizeof(value))==sizeof(value);
  if(result)
  {
    bands[idx].currentFreq    = value.currentFreq;    // Frequency
    bands[idx].bandMode       = value.bandMode;       // Modulation
    bands[idx].currentStepIdx = value.currentStepIdx; // Step
    bands[idx].bandwidthIdx   = value.bandwidthIdx;   // Bandwidth
    bands[idx].usbCal         = value.usbCal;         // USB Calibration
    bands[idx].lsbCal         = value.lsbCal;         // LSB Calibration
  }

  // Done with band preferences
  if(openPrefs) prefs.end();

  // Done
  return(result);
}

void prefsSaveMemory(uint8_t idx, bool openPrefs)
{
  char name[32];

  // Will be saving to memories
  if(openPrefs) prefs.begin("memories", false, STORAGE_PARTITION);

  // Compose preference name
  sprintf(name, "Memory-%d", idx);

  // Write a preference
  Memory memory = getMemory(idx);
  prefs.putBytes(name, &memory, sizeof(memory));

  // Done with memory preferences
  if(openPrefs) prefs.end();
}

bool prefsLoadMemory(uint8_t idx, bool openPrefs)
{
  char name[32];

  // Will be loading from memories
  if(openPrefs) prefs.begin("memories", true, STORAGE_PARTITION);

  // Compose preference name
  sprintf(name, "Memory-%d", idx);

  // Read a preference
  Memory memory = {};
  bool result = !!prefs.getBytes(name, &memory, sizeof(memory));

  if(result)
  {
    bool validName = false;
    for(size_t i=0 ; i<sizeof(memory.name) ; i++)
    {
      unsigned char c = memory.name[i];
      if(!c)
      {
        validName = true;
        break;
      }
      if(c<0x20 || c>0x7e) break;
    }
    if(!validName) memset(memory.name, 0, sizeof(memory.name));
    setMemory(idx, memory);
  }

  // Done with memory preferences
  if(openPrefs) prefs.end();

  // Done
  return(result);
}

void prefsSave(uint32_t items)
{
  if(items & SAVE_SETTINGS)
  {
    // Will be saving to settings
    prefs.begin("settings", false, STORAGE_PARTITION);

    // Save main global settings
    prefs.putUChar("Version",  VER_SETTINGS);      // Settings version
    prefs.putUShort("App",     VER_APP);           // Application version
    prefs.putUChar("Volume",   volume);            // Current volume
    prefs.putUChar("Band",     bandIdx);           // Current band
    prefs.putUChar("WiFiMode", wifiModeIdx);       // WiFi connection mode

    // Save additional global settings
    prefs.putUShort("Brightness", currentBrt);     // Brightness
    prefs.putUChar("FmAGC",       FmAgcIdx);       // FM AGC/ATTN
    prefs.putUChar("AmAGC",       AmAgcIdx);       // AM AGC/ATTN
    prefs.putUChar("SsbAGC",      SsbAgcIdx);      // SSB AGC/ATTN
    prefs.putUChar("AmAVC",       AmAvcIdx);       // AM AVC
    prefs.putUChar("SsbAVC",      SsbAvcIdx);      // SSB AVC
    prefs.putUChar("AmSoftMute",  AmSoftMuteIdx);  // AM soft mute
    prefs.putUChar("SsbSoftMute", SsbSoftMuteIdx); // SSB soft mute
    prefs.putUShort("Sleep",      currentSleep);   // Sleep delay
    prefs.putFloat("BatteryFactor", batteryFactor);
    prefs.putUShort("OffTimer", offTimerMinutes);
    prefs.putUChar("Theme",       themeIdx);       // Color theme
    prefs.putUChar("RDSMode",     rdsModeIdx);     // RDS mode
    // Alarm modes were added in front of the old sleep modes; keep the old
    // key compatible with earlier firmware (unknown modes fall back to Locked).
    prefs.putUChar("SleepMode3",  sleepModeIdx);   // Sleep mode
    prefs.putUChar("SleepMode",   sleepModeIdx >= SLEEP_LOCKED ? sleepModeIdx - SLEEP_LOCKED : 0);
    prefs.putUShort("AlarmTime",  alarmTime);      // Alarm time, minutes since local midnight
    prefs.putUChar("AlarmDisplay", alarmDisplayIdx); // Alarm sleep display
    prefs.putUChar("AlarmBrt",    alarmClockBrt);  // Sleep clock brightness
    prefs.putUChar("ZoomMenu",    zoomMenu);       // TRUE: Zoom menu
    prefs.putBool("ScrollDir", scrollDirection<0); // TRUE: Reverse scroll
    prefs.putBool("DialVolume", dialVolume);
    prefs.putBool("EncAccel", encoderAcceleration); // TRUE: Encoder acceleration
    prefs.putBool("EncHalfStep", encoderHalfStep); // TRUE: Encoder half-step mode
    prefs.putUChar("UTCOffset",   utcOffsetIdx);   // UTC Offset
    prefs.putUInt("Squelch",      ((uint32_t)currentSquelch[FM]) |
                                  ((uint32_t)currentSquelch[LSB] << 8) |
                                  ((uint32_t)currentSquelch[USB] << 16) |
                                  ((uint32_t)currentSquelch[AM] << 24)); // Squelch
    prefs.putUChar("FmRegion",    FmRegionIdx);    // FM region
    prefs.putUChar("FmStereo",    fmStereoIdx);    // FM stereo mode
    if(!ampClassFixedD) prefs.putBool("AmpClassD", ampClassD);
    prefs.putBool("AudioClamp",   audioClamp);     // Hardware audio clamp present
    prefs.putBool("AutoAntCap", autoAntennaCapacitor);
    prefs.putUChar("DSPPatchset", dspPatchesIdx);  // DSP patches
    prefs.putUChar("UILayout",    uiLayoutIdx);    // UI Layout
    prefs.putChar("WiFiPower", wifiPowerDbm.load());
    prefs.putChar("BLEPower", blePowerDbm);
    prefs.putUChar("BLEMode",     bleModeIdx);     // Bluetooth mode
    prefs.putUChar("USBMode",     usbModeIdx);     // USB mode
    prefs.putUChar("TCPMode",     tcpModeIdx);     // TCP mode

    // Done with global settings
    prefs.end();
  }

  if(items & (SAVE_BANDS | SAVE_CUR_BAND))
  {
    prefs.begin("bands", false, STORAGE_PARTITION);
    if(items & SAVE_BANDS)
    {
      prefs.putUChar("Version", VER_BANDS);
      for(int i=0 ; i<getTotalBands() ; i++) prefsSaveBand(i, false);
    }
    else
      prefsSaveBand(bandIdx, false);

    // Startup may save defaults before the receiver is ready to capture.
    if(vfoInitialized) vfos[vfoIdx] = captureVfo();
    prefs.putBytes("VFOSlots", vfos, sizeof(vfos));
    prefs.putUChar("VFOActive", vfoIdx);
    prefs.end();
  }

  if(items & SAVE_MEMORIES)
  {
    // Will be saving to memories
    prefs.begin("memories", false, STORAGE_PARTITION);
    prefs.putUChar("Version", VER_MEMORIES);
    // Save current memories
    for(int i=0 ; i<getTotalMemories() ; i++) prefsSaveMemory(i, false);
    // Done with memories
    prefs.end();
  }

  // Preferences have been saved
  savingPrefsFlag = true;
}

bool prefsLoad(uint32_t items)
{
  if(items & SAVE_SETTINGS)
  {
    // Will be loading from settings
    prefs.begin("settings", true, STORAGE_PARTITION);

    // Check currently saved version
    if((items & SAVE_VERIFY) && (prefs.getUChar("Version", 0) != VER_SETTINGS))
    {
      prefs.end();
      return(false);
    }

    // Load main global settings
    volume         = prefs.getUChar("Volume", volume);          // Current volume
    bandIdx        = prefs.getUChar("Band", bandIdx);           // Current band
    wifiModeIdx    = prefs.getUChar("WiFiMode", wifiModeIdx);   // WiFi connection mode
    currentBrt     = prefs.getUShort("Brightness", currentBrt); // Brightness
    FmAgcIdx       = prefs.getUChar("FmAGC", FmAgcIdx);         // FM AGC/ATTN
    AmAgcIdx       = prefs.getUChar("AmAGC", AmAgcIdx);         // AM AGC/ATTN
    SsbAgcIdx      = prefs.getUChar("SsbAGC", SsbAgcIdx);       // SSB AGC/ATTN
    AmAvcIdx       = prefs.getUChar("AmAVC", AmAvcIdx);         // AM AVC
    SsbAvcIdx      = prefs.getUChar("SsbAVC", SsbAvcIdx);       // SSB AVC
    AmSoftMuteIdx  = prefs.getUChar("AmSoftMute", AmSoftMuteIdx);   // AM soft mute
    SsbSoftMuteIdx = prefs.getUChar("SsbSoftMute", SsbSoftMuteIdx); // SSB soft mute
    currentSleep   = prefs.getUShort("Sleep", currentSleep);    // Sleep delay
    float factor = prefs.getFloat("BatteryFactor", DEFAULT_BATTERY_FACTOR);
    batteryFactor = isfinite(factor) && factor > 0 ? factor : DEFAULT_BATTERY_FACTOR;
    offTimerMinutes = prefs.getUShort("OffTimer", 0);
    themeIdx       = prefs.getUChar("Theme", themeIdx);         // Color theme
    rdsModeIdx     = prefs.getUChar("RDSMode", rdsModeIdx);     // RDS mode
    if(prefs.isKey("SleepMode3"))
      sleepModeIdx = prefs.getUChar("SleepMode3", sleepModeIdx); // Sleep mode
    else if(prefs.isKey("SleepMode"))
      sleepModeIdx = prefs.getUChar("SleepMode", 0) + SLEEP_LOCKED; // Sleep mode, older firmware
    if(sleepModeIdx >= getTotalSleepModes()) sleepModeIdx = SLEEP_LOCKED;
    alarmTime      = prefs.getUShort("AlarmTime", alarmTime);   // Alarm time
    if(alarmTime >= 24 * 60) alarmTime = ALARM_DEFAULT_TIME;
    alarmDisplayIdx = prefs.getUChar("AlarmDisplay", alarmDisplayIdx); // Alarm sleep display
    if(alarmDisplayIdx > ALARM_DISPLAY_CLOCK) alarmDisplayIdx = ALARM_DISPLAY_OFF;
    alarmClockBrt  = prefs.getUChar("AlarmBrt", alarmClockBrt);  // Sleep clock brightness
    if(!alarmClockBrt) alarmClockBrt = ALARM_CLOCK_BRIGHTNESS;
    zoomMenu       = prefs.getUChar("ZoomMenu", zoomMenu);      // TRUE: Zoom menu
    scrollDirection = prefs.getBool("ScrollDir", scrollDirection<0)? -1:1; // TRUE: Reverse scroll
    dialVolume = prefs.getBool("DialVolume", false);
    encoderAcceleration = prefs.getBool("EncAccel", true); // Encoder acceleration
    setEncoderHalfStep(prefs.getBool("EncHalfStep", encoderHalfStep)); // Encoder half-step mode
    utcOffsetIdx   = prefs.getUChar("UTCOffset", utcOffsetIdx); // UTC Offset
    uint32_t squelch = prefs.getUInt("Squelch", ((uint32_t)currentSquelch[FM]) |
                                                ((uint32_t)currentSquelch[LSB] << 8) |
                                                ((uint32_t)currentSquelch[USB] << 16) |
                                                ((uint32_t)currentSquelch[AM] << 24)); // Squelch
    currentSquelch[FM]  = squelch & 0xff;
    currentSquelch[LSB] = (squelch >> 8) & 0xff;
    currentSquelch[USB] = (squelch >> 16) & 0xff;
    currentSquelch[AM]  = (squelch >> 24) & 0xff;
    FmRegionIdx    = prefs.getUChar("FmRegion", FmRegionIdx);   // FM region
    fmStereoIdx    = prefs.getUChar("FmStereo", fmStereoIdx);   // FM stereo mode
    if(!ampClassFixedD) ampClassD = prefs.getBool("AmpClassD", false);
    audioClamp     = prefs.getBool("AudioClamp", AUDIO_MUTE >= 0);        // Hardware audio clamp present
    autoAntennaCapacitor = prefs.getBool("AutoAntCap", false);
    dspPatchesIdx  = prefs.getUChar("DSPPatchset", DSP_PATCHES_DEFAULT); // Uploaded patch set
    uiLayoutIdx    = prefs.getUChar("UILayout", uiLayoutIdx);   // UI Layout
    int8_t savedWiFiPowerDbm = prefs.getChar("WiFiPower", WIFI_POWER_DEFAULT_DBM);
    int8_t savedBlePowerDbm = prefs.getChar("BLEPower", BLE_POWER_DEFAULT_DBM);
    wifiPowerDbm = wifiPowerValid(savedWiFiPowerDbm) ? savedWiFiPowerDbm : WIFI_POWER_DEFAULT_DBM;
    blePowerDbm = blePowerValid(savedBlePowerDbm) ? savedBlePowerDbm : BLE_POWER_DEFAULT_DBM;
    bleModeIdx     = prefs.getUChar("BLEMode", bleModeIdx);     // Bluetooth mode
    usbModeIdx     = prefs.getUChar("USBMode", usbModeIdx);     // USB mode
    tcpModeIdx     = prefs.getUChar("TCPMode", TCP_OFF);        // TCP mode

    // Done with global settings
    prefs.end();
  }

  if(items & SAVE_BANDS)
  {
    // Missing or incompatible VFO data is initialized after radio startup.
    vfos[0] = vfos[1] = {};
    vfoIdx = 0;

    // Will be loading from bands
    prefs.begin("bands", true, STORAGE_PARTITION);

    // Check currently saved version
    if((items & SAVE_VERIFY) && (prefs.getUChar("Version", 0) != VER_BANDS))
    {
      prefs.end();
      return(false);
    }

    // Read band settings
    for(int i=0 ; i<getTotalBands() ; i++) prefsLoadBand(i, false);

    if(prefs.getBytesLength("VFOSlots")==sizeof(vfos) &&
       prefs.getBytes("VFOSlots", vfos, sizeof(vfos))==sizeof(vfos))
      vfoIdx = prefs.getUChar("VFOActive", 0);
    else
      vfos[0] = vfos[1] = {};

    // Done with bands
    prefs.end();
  }
  else if(items & SAVE_CUR_BAND)
  {
    // Load current band only
    prefsLoadBand(bandIdx);
  }

  if(items & SAVE_MEMORIES)
  {
    // Will be loading from memories
    prefs.begin("memories", true, STORAGE_PARTITION);

    // Check currently saved version
    if((items & SAVE_VERIFY) && (prefs.getUChar("Version", 0) != VER_MEMORIES))
    {
      prefs.end();
      return(false);
    }

    // Read all memories
    for(int i=0 ; i<getTotalMemories() ; i++) prefsLoadMemory(i, false);

    // Done with memories
    prefs.end();
  }

  return(true);
}

bool diskInit(bool force)
{
  if(!force)
  {
    prefs.begin("storage", true, STORAGE_PARTITION);
    force = prefs.getUChar("Version", 0) != VER_STORAGE;
    prefs.end();
  }

  if(force)
  {
    LittleFS.end();
    LittleFS.format();
  }

  bool mounted = LittleFS.begin(false, "/littlefs", 10, "littlefs");

  if(!mounted)
  {
    if(!LittleFS.format())
    {
      return(false);
    }

    mounted = LittleFS.begin(false, "/littlefs", 10, "littlefs");
    if(!mounted)
    {
      return(false);
    }
  }

  prefs.begin("storage", false, STORAGE_PARTITION);
  prefs.putUChar("Version", VER_STORAGE);
  prefs.end();

  return(true);
}

bool nvsErase()
{
  return(nvs_flash_erase() == ESP_OK &&
         nvs_flash_init() == ESP_OK &&
         nvs_flash_erase_partition(STORAGE_PARTITION) == ESP_OK &&
         nvs_flash_init_partition(STORAGE_PARTITION) == ESP_OK);
}
