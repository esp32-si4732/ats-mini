#include <SI4735.h>

#define TUNE_TIMEOUT_MS 300 // Maximum wait for tune completion.
#define TUNE_POLL_INTERVAL_MS 10 // Interval between tune/seek completion checks.

class SI4735_fixed: public SI4735
{
  private:
    uint8_t nextStationNameSegment = 0;
    uint16_t radioTextSegments = 0;
    uint8_t radioTextVersion = 0;
    void (*endLoan)() = nullptr;

    void reclaim() { if(endLoan) endLoan(); }

    void resetRadioText(uint8_t flag = 0, uint8_t version = 0)
    {
      clearRdsBuffer2A();
      clearRdsBuffer2B();
      lastTextFlagAB = flag;
      radioTextVersion = version;
      radioTextSegments = 0;
    }

    char *completeRadioText(char *text, uint8_t address, uint8_t segmentSize)
    {
      radioTextSegments |= uint16_t(1) << address;
      for(uint8_t segment=0 ; segment<16 ; segment++)
      {
        if(!(radioTextSegments & (uint16_t(1) << segment))) return(NULL);
        for(uint8_t i=0 ; i<segmentSize ; i++)
        {
          if(text[segment * segmentSize + i]=='\r')
          {
            radioTextSegments = 0;
            return(text);
          }
        }
      }

      // A full-length message need not contain a terminator.
      radioTextSegments = 0;
      return(text);
    }

    // Assemble a replacement separately from the text already on screen.
    char *decodeRadioText(uint8_t version)
    {
      if(!getNumRdsFifoUsed() || getRdsGroupType()!=2 || getRdsVersionCode()!=version) return(NULL);

      uint8_t flag = getRdsFlagAB();
      if(lastTextFlagAB!=flag || radioTextVersion!=version)
        resetRadioText(flag, version);

      char *text = version? rds_buffer2B : rds_buffer2A;
      uint8_t segmentSize = version? 2 : 4;
      uint8_t address = currentRdsStatus.resp.BLOCKBL & 0x0F;
      if(version) getNext2Block(&text[address * segmentSize]);
      else getNext4Block(&text[address * segmentSize]);
      text[16 * segmentSize] = '\0';
      return completeRadioText(text, address, segmentSize);
    }

  public:
    // While the chip is lent, only rawExchange() may reach it. A change of the
    // reception first calls `end`, which has to give the chip back with
    // lend(nullptr) and to select the band. Signal quality and frequency stay
    // as they were read last. Volume and mute are left for that band selection.
    void lend(void (*end)()) { endLoan = end; }

    void getCurrentReceivedSignalQuality() { if(!endLoan) SI4735::getCurrentReceivedSignalQuality(); }
    uint16_t getFrequency() { return endLoan ? currentWorkFrequency : SI4735::getFrequency(); }
    void setVolume(uint8_t level) { if(!endLoan) SI4735::setVolume(level); }
    void setAudioMute(bool off) { if(!endLoan) SI4735::setAudioMute(off); }

    void setFmBandwidth(uint8_t value) { reclaim(); SI4735::setFmBandwidth(value); }
    void setBandwidth(uint8_t filter, uint8_t lineFilter) { reclaim(); SI4735::setBandwidth(filter, lineFilter); }
    void setSSBAudioBandwidth(uint8_t value) { reclaim(); SI4735::setSSBAudioBandwidth(value); }
    void setSSBSidebandCutoffFilter(uint8_t value) { reclaim(); SI4735::setSSBSidebandCutoffFilter(value); }
    void setSSBAutomaticVolumeControl(uint8_t value) { reclaim(); SI4735::setSSBAutomaticVolumeControl(value); }
    void setAvcAmMaxGain(uint8_t gain) { reclaim(); SI4735::setAvcAmMaxGain(gain); }
    void setAutomaticGainControl(uint8_t disable, uint8_t index) { reclaim(); SI4735::setAutomaticGainControl(disable, index); }
    void setAmSoftMuteMaxAttenuation(uint8_t value) { reclaim(); SI4735::setAmSoftMuteMaxAttenuation(value); }
    void setFMDeEmphasis(uint8_t value) { reclaim(); SI4735::setFMDeEmphasis(value); }
    void setSeekFmSpacing(uint16_t spacing) { reclaim(); SI4735::setSeekFmSpacing(spacing); }
    void setSeekAmSpacing(uint16_t spacing) { reclaim(); SI4735::setSeekAmSpacing(spacing); }

    bool pollTuneStatus(bool cancel = false)
    {
      bool complete = !cancel && (getInterruptStatus().raw & 0x01);
      getStatus(complete || cancel, cancel);
      currentWorkFrequency = (uint16_t(currentStatus.resp.READFREQH) << 8) | currentStatus.resp.READFREQL;
      return complete;
    }

    // CTS acknowledges the command; STC marks completion. The deadline bounds
    // the STC wait, not the library's internal CTS/error loops.
    bool setFrequencyConfirmed(uint16_t freq)
    {
      // Keep the library's 30 ms delay; early GET_INT_STATUS can disrupt
      // automatic antenna capacitor tuning.
      setFrequency(freq);
      return waitFrequencyConfirmed(freq);
    }

    bool waitFrequencyConfirmed(uint16_t freq)
    {
      uint32_t started = millis();
      do
      {
        if(pollTuneStatus()) return currentWorkFrequency == freq;
        delay(TUNE_POLL_INTERVAL_MS);
      } while(millis() - started < TUNE_TIMEOUT_MS);
      return false;
    }

    // AM/SSB only. Update cached command bytes without tuning or I2C traffic.
    // Returns true if a new tune is needed to apply the changed setting.
    bool configureAntennaCapacitor(bool automatic)
    {
      uint8_t value = automatic ? 0 : 1;
      bool changed = currentFrequencyParams.arg.ANTCAPH != 0 ||
                     currentFrequencyParams.arg.ANTCAPL != value;
      currentFrequencyParams.arg.ANTCAPH = 0;
      currentFrequencyParams.arg.ANTCAPL = value;
      return changed;
    }

    void RdsInit(void)
    {
      SI4735::RdsInit();
      nextStationNameSegment = 0;
      resetRadioText();
    }

    void setRdsConfig(uint8_t RDSEN, uint8_t BLETHA, uint8_t BLETHB, uint8_t BLETHC, uint8_t BLETHD)
    {
      reclaim();
      // The base method calls its own non-virtual RdsInit().
      SI4735::setRdsConfig(RDSEN, BLETHA, BLETHB, BLETHC, BLETHD);
      nextStationNameSegment = 0;
      resetRadioText();
    }

    // PU2CLR 2.1.8 leaves the five reserved command bits uninitialized.
    void getRdsStatus(uint8_t INTACK = 0, uint8_t MTFIFO = 0, uint8_t STATUSONLY = 0)
    {
      si47x_rds_command command = {};
      static uint16_t lastFreq;
      if(currentTune!=FM_TUNE_FREQ) return;

      if(lastFreq!=currentWorkFrequency)
      {
        lastFreq = currentWorkFrequency;
        RdsInit();
      }

      waitToSend();

      command.arg.INTACK = INTACK;
      command.arg.MTFIFO = MTFIFO;
      command.arg.STATUSONLY = STATUSONLY;

      Wire.beginTransmission(deviceAddress);
      Wire.write(FM_RDS_STATUS);
      Wire.write(command.raw);
      Wire.endTransmission();

      do
      {
        waitToSend();
        Wire.requestFrom(deviceAddress, 13);
        for(uint8_t i=0 ; i<13 ; i++)
          currentRdsStatus.raw[i] = Wire.read();
      } while(currentRdsStatus.resp.ERR);
      delayMicroseconds(550);
    }

    // Clear stale SSB sideband bits before the first FM tune
    void setFM(uint16_t fromFreq, uint16_t toFreq, uint16_t initialFreq, uint16_t step)
    {
      currentFrequencyParams.arg.USBLSB = 0;
      SI4735::setFM(fromFreq, toFreq, initialFreq, step);
    }

    // Clear stale SSB sideband bits before the first AM tune
    void setAM(uint16_t fromFreq, uint16_t toFreq, uint16_t initialFreq, uint16_t step)
    {
      currentFrequencyParams.arg.USBLSB = 0;
      SI4735::setAM(fromFreq, toFreq, initialFreq, step);
    }

    // AM patch loading without SSB-specific properties. A null content
    // pointer restores stock AM when setAM() would otherwise skip power-up.
    bool loadAMPatch(const uint8_t *content, size_t size)
    {
      if(content)
      {
        if(!size || size % 8) return false;
        queryLibraryId();
        setPowerUp(ctsIntEnable, 0, 1, currentClockType, AM_CURRENT_MODE, currentAudioMode);
        radioPowerUp();
        delay(50);
        if(!transferPatch(content, size)) return false;
        delay(25);
      }
      else
      {
        powerDown();
        setPowerUp(ctsIntEnable, 0, 0, currentClockType, AM_CURRENT_MODE, currentAudioMode);
        radioPowerUp();
      }
      setAvcAmMaxGain(currentAvcAmMaxGain);
      setVolume(volume);
      currentSsbStatus = 0;
      currentFrequencyParams.arg.USBLSB = 0;
      lastMode = AM_CURRENT_MODE;
      return true;
    }

    // Borrow the four big-endian blocks and packed error byte from the last FIFO read.
    // Valid until the next getRdsStatus() call.
    const uint8_t *getRdsRawGroup() const { return currentRdsStatus.raw + 4; }

    // Fixing SI4735::getRdsPI() bug where it only returns BLOCKAL
    uint16_t getRdsPI(void)
    {
      if(getNumRdsFifoUsed())
        return (currentRdsStatus.resp.BLOCKAH << 8) + currentRdsStatus.resp.BLOCKAL;
      else
        return 0x0000;
    }

    // Fixing SI4735::getRdsProgramType() bug where it only returns three lower bits
    uint8_t getRdsProgramTypeX(void)
    {
      uint16_t blockB = (currentRdsStatus.resp.BLOCKBH << 8) + currentRdsStatus.resp.BLOCKBL;
      return (blockB >> 5) & 0x1F;
    }

    // Group 0 bit 4 is TA, not the RadioText A/B flag.
    char *getRdsText0A(void)
    {
      if(!getNumRdsFifoUsed() || getRdsGroupType()!=0) return(NULL);

      uint8_t address = currentRdsStatus.resp.BLOCKBL & 0x03;
      // Segment zero starts a new cycle; gaps invalidate the current one.
      if(address==0) nextStationNameSegment = 0;
      if(address!=nextStationNameSegment)
      {
        // Repeating the last segment unchanged does not break the sequence.
        if(address + 1==nextStationNameSegment &&
           uint8_t(rds_buffer0A[address * 2])==currentRdsStatus.resp.BLOCKDH &&
           uint8_t(rds_buffer0A[address * 2 + 1])==currentRdsStatus.resp.BLOCKDL)
          return(NULL);

        nextStationNameSegment = 0;
        return(NULL);
      }

      getNext2Block(&rds_buffer0A[address * 2]);
      rds_buffer0A[8] = '\0';
      if(++nextStationNameSegment!=4) return(NULL);

      // Keep the displayed name until a complete ordered cycle arrives.
      nextStationNameSegment = 0;
      return(rds_buffer0A);
    }

    inline char *getRdsStationName(void) { return getRdsText0A(); }

    inline char *getRdsText2A(void) { return decodeRadioText(0); }
    inline char *getRdsText2B(void) { return decodeRadioText(1); }

    // Only one kind of text is available
    inline char *getRdsProgramInformation(void)
    {
      return decodeRadioText(getRdsVersionCode());
    }

    // Only one kind of text is available
    inline char *getRdsStationInformation(void)
    {
      return decodeRadioText(getRdsVersionCode());
    }

    // Implementing the empty SI4735::setFmStereoOff() placeholder by
    // moving every blend threshold beyond reach, which pins the audio to mono
    void setFmStereoOff()
    {
      reclaim();
      setFmBlendRssiStereoThreshold(127);
      setFmBLendRssiMonoThreshold(127);
      setFmBlendSnrStereoThreshold(127);
      setFmBLendSnrMonoThreshold(127);
      setFmBlendMultiPathStereoThreshold(0);
      setFmBlendMultiPathMonoThreshold(0);
    }

    // Implementing the empty SI4735::setFmStereoOn() placeholder by restoring
    // the blend thresholds the chip starts up with, see AN332
    void setFmStereoOn()
    {
      reclaim();
      setFmBlendRssiStereoThreshold(49);
      setFmBLendRssiMonoThreshold(30);
      setFmBlendSnrStereoThreshold(27);
      setFmBLendSnrMonoThreshold(14);
      setFmBlendMultiPathStereoThreshold(20);
      setFmBlendMultiPathMonoThreshold(60);
    }

    // Decode UTC time directly from the RDS data blocks.
    // SI4735::getRdsDateTime() converts it to the broadcaster's local time,
    // which cannot be converted back reliably from clock-face times alone.
    bool getRdsUTCEpoch(uint32_t *epoch)
    {
      if(!epoch || getRdsGroupType() != 4 || getRdsVersionCode()) return(false);

      uint16_t blockB = (currentRdsStatus.resp.BLOCKBH << 8) | currentRdsStatus.resp.BLOCKBL;
      uint16_t blockC = (currentRdsStatus.resp.BLOCKCH << 8) | currentRdsStatus.resp.BLOCKCL;
      uint16_t blockD = (currentRdsStatus.resp.BLOCKDH << 8) | currentRdsStatus.resp.BLOCKDL;
      uint32_t mjd = ((uint32_t)(blockB & 0x0003) << 15) | (blockC >> 1);
      uint8_t hour = ((blockC & 0x0001) << 4) | (blockD >> 12);
      uint8_t minute = (blockD >> 6) & 0x003F;

      if(hour > 23 || minute > 59)
        return(false);

      const uint32_t unixEpochMJD = 40587;
      uint32_t seconds = (hour * 60 + minute) * 60;

      // Preserve the time of day when the transmitted date cannot be
      // represented by the 32-bit epoch used by NTPClient.
      if(mjd < unixEpochMJD || mjd - unixEpochMJD > (UINT32_MAX - seconds) / 86400)
        *epoch = seconds;
      else
        *epoch = (mjd - unixEpochMJD) * 86400 + seconds;

      return(true);
    }

  // PU2CLR 2.1.8 chooses AM seek capacitance from the starting frequency.
  // Preserve the configured tuning capacitor instead; keep FM unchanged.
  void seekStation(uint8_t up_down, uint8_t wrap)
  {
    if(currentTune != AM_TUNE_FREQ)
    {
      SI4735::seekStation(up_down, wrap);
      return;
    }

    si47x_seek seek = {};
    seek.arg.SEEKUP = up_down;
    seek.arg.WRAP = wrap;

    waitToSend();
    Wire.beginTransmission(deviceAddress);
    Wire.write(AM_SEEK_START);
    Wire.write(seek.raw);
    Wire.write(uint8_t(0)); // Reserved ARG2
    Wire.write(uint8_t(0)); // Reserved ARG3
    Wire.write(currentFrequencyParams.arg.ANTCAPH);
    Wire.write(currentFrequencyParams.arg.ANTCAPL);
    Wire.endTransmission();
    delay(MAX_DELAY_AFTER_SET_FREQUENCY << 2);
  }

  void seekStationProgress(void (*showFunc)(uint16_t f), bool (*stopSeeking)(), uint8_t up_down)
  {
    if(currentSsbStatus) return;
    uint32_t started = millis();
    seekStation(up_down, 0);

    uint16_t previousFreq = UINT16_MAX;
    for(;;)
    {
      bool cancel = (stopSeeking && stopSeeking()) || (uint32_t)(millis() - started) >= maxSeekTime;
      bool complete = pollTuneStatus(cancel);
      if(showFunc && (currentWorkFrequency != previousFreq || complete || cancel))
        showFunc(currentWorkFrequency);
      previousFreq = currentWorkFrequency;
      if(complete || cancel) return;
      delay(TUNE_POLL_INTERVAL_MS);
    }
  }

    // The first byte of every response is STATUS. Use the buffer only on success.
    bool readReadyResponse(uint8_t *response, size_t length)
    {
      if(!response || !length) return false;
      uint32_t started = millis();
      do
      {
        if(Wire.requestFrom(deviceAddress, length) != length) return false;
        for(size_t i = 0; i < length; i++) response[i] = Wire.read();
        if(response[0] & 0x80) return !(response[0] & 0x40); // CTS, ERR
      } while(millis() - started < 20);
      return false;
    }

    bool waitForCTS()
    {
      uint8_t status;
      return readReadyResponse(&status, 1);
    }

    bool loadSSBPatch(const uint8_t *content, size_t size, uint8_t bandwidth)
    {
      if(!content || !size || size % 8) return false;
      queryLibraryId();
      patchPowerUp();
      delay(50);

      if(!transferPatch(content, size)) return false;

      // AUDIOBW - SSB audio bandwidth in kHz (0=1.2 default, 1=2.2, 2=3, 3=4, 4=0.5, 5=1).
      // SBCUTFLT - sideband cutoff filter for the band-pass and low-pass filters (0 or 1).
      // AVC_DIVIDER - 0 for SSB mode, 3 for SYNC mode.
      // AVCEN - automatic volume control (0=disabled, 1=enabled by default).
      // SMUTESEL - soft mute based on RSSI or SNR (0 or 1).
      // DSP_AFCDIS - 0 for SYNC mode with AFC enabled, 1 for SSB mode with AFC disabled.
      setSSBConfig(bandwidth, 1, 0, 0, 0, 1);
      delay(25);
      return true;
    }

    // Send a command and read `length` bytes, status first. The chip must have
    // ended the command before. False when it is not ready within
    // RAW_CTS_TIMEOUT_US or the bus fails.
    bool rawExchange(const uint8_t *command, size_t size, uint8_t *response, size_t length)
    {
      Wire.beginTransmission(deviceAddress);
      size_t queued = Wire.write(command, size);
      if(Wire.endTransmission() || queued != size) return false;
      uint32_t started = micros();
      do
      {
        if(Wire.requestFrom(deviceAddress, length) != length) continue;
        for(size_t i = 0; i < length; i++) response[i] = Wire.read();
        if(response[0] & 0x80) return true;
      } while(micros() - started < RAW_CTS_TIMEOUT_US);
      return false;
    }

    // Reset and power up the chip as at boot, and forget its mode, so that the
    // next band selection sets it up again.
    void restart(uint8_t resetPin, uint8_t function)
    {
      setup(resetPin, function);
      lastMode = 0xFF;
      currentSsbStatus = 0;
    }

  private:
    static constexpr uint32_t RAW_CTS_TIMEOUT_US = 300000;

    bool transferPatch(const uint8_t *content, size_t size)
    {
      const uint32_t cpuMHz = getCpuFrequencyMhz();
      const uint32_t busHz = Wire.getClock();
      if(!busHz || !setCpuFrequencyMhz(240)) return false;

      bool loaded = Wire.setClock(1000000) && writePatchRecords(content, size);
      bool busRestored = Wire.setClock(busHz);
      bool cpuRestored = setCpuFrequencyMhz(cpuMHz);
      return loaded && busRestored && cpuRestored;
    }

    bool writePatchRecords(const uint8_t *content, size_t size)
    {
      if(!waitForCTS()) return false;
      for(size_t offset = 0; offset < size; offset += 8)
      {
        Wire.beginTransmission(deviceAddress);
        size_t queued = Wire.write(content + offset, 8);
        if(Wire.endTransmission() || queued != 8) return false;
        // Let the patch command run before the first status read.
        delayMicroseconds(30);
        if(!waitForCTS()) return false;
      }
      return true;
    }
};
