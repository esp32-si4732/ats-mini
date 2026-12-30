#include "Common.h"
#include "Menu.h"
#include "Patches.h"
#include "Utils.h"
#include "TimeSignals.h"
#include "TimeDecoder.h"
#include "TimeDecoderCodes.h"
#include "TimeDecoderPower.h"
#include "TimeKernel.h"
#include "Storage.h"

#include <atomic>
#include <esp_heap_caps.h>
#include <esp_timer.h>

static constexpr uint32_t READ_MS = 40;         // the chip's ring holds 400 ms
static constexpr int64_t STILL_US = 3000000;    // without a new block: the chip has stopped
static constexpr int FAILS_MOST = 3;            // reads in a row
static constexpr int64_t TICK_US = 8000;        // of decoding in one tick
static constexpr int64_t REPORT_US = 100000;
static constexpr uint32_t BLOCKS = 512;         // waiting for the decoders, 8 s, a power of two

static constexpr int64_t PLAN_US = 120000000;   // without a time: the other plan is tried
static constexpr int64_t PLAN_HEARD_US = 360000000; // the same while a station of the plan is heard
static constexpr int64_t HEARD_US = 30000000;   // a station counts as heard for so long

static constexpr int DECODERS = 4;              // stations of a plan
static const TimeStationId firstStation[TIME_PLANS] = {TIME_MSF, TIME_WWVB};
static_assert(TIME_STATIONS == TIME_PLANS * DECODERS, "each station belongs to one plan");

struct TimeMemory
{
  // The running plan's
  union
  {
    TimeDecoder west[DECODERS];
    TimeDecoderPower east[DECODERS];
  };
  TimeBlock read[TimeRing::MOST];
  TimeBlock blocks[BLOCKS];
};

static TimeMemory *memory = nullptr;            // PSRAM, while the chip is in use
static TimeReport reports[TIME_STATIONS];
static bool kept[TIME_STATIONS];                // the report is from before the plan was loaded
static int64_t outagesOver[TIME_STATIONS];       // itemsUtc of an outage that has ended
static int64_t unixZeros[TIME_STATIONS];        // Unix time of esp_timer's zero by the station, us, 0: not known
static double marks[TIME_STATIONS];             // the last second marks by the program's clock
static int64_t markTimes[TIME_STATIONS];        // the same as esp_timer times, 0: none
static bool chipTaken = false;

// The plan that last gave a time, and the running one.
uint8_t timePlanIdx = TIME_PLAN_WEST;
static TimeKernelPlan plan = TIME_PLAN_WEST, nextPlan = TIME_PLAN_WEST;
static enum { PLAN_LOADING, PLAN_RUNNING, PLAN_LEAVING } planStage;
static int64_t timeGivenAt = 0;                 // or when the plan was loaded
static int64_t heardAt = 0;                     // when a station of the plan was heard last, 0: not yet

// The reader task puts blocks, the main task takes them.
static std::atomic<bool> readerRun{false}, readerDone{true}, loaded{false};
static const char *loadError = nullptr;         // of the reader task, once it is done
static std::atomic<uint32_t> blocksPut{0}, blocksTaken{0};
static uint8_t stationTaken = 0;                // decoders that have the block at blocksTaken
static portMUX_TYPE clockLock = portMUX_INITIALIZER_UNLOCKED;
static int64_t programStart = 0, lastBlockAt = 0;   // esp_timer times; 0: not known yet
static int64_t reportedAt = 0;

static bool chipExchange(const uint8_t *command, size_t size, uint8_t *reply, size_t length)
{
  // Loading ends early when it is not wanted any more.
  return readerRun.load() && rx.rawExchange(command, size, reply, length);
}

static void chipWait(uint32_t ms) { delay(ms); }
static int64_t chipNow() { return esp_timer_get_time(); }

static const TimeBus chipBus = {chipExchange, chipWait, chipNow};

// The program's clock against the radio's. A read that was held up makes the
// program's start look later than it was, so earlier values count for more.
static void takePosition(double seconds, int64_t at)
{
  const int64_t start = at - int64_t(seconds * 1e6);
  portENTER_CRITICAL(&clockLock);
  if(!programStart) programStart = start;
  const int64_t off = start - programStart;
  programStart += off < 0 ? off / 2 : off / 50;
  portEXIT_CRITICAL(&clockLock);
}

static void readerTask(void *)
{
  loadError = timeKernelStart(chipBus, plan);
  if(!loadError)
  {
    portENTER_CRITICAL(&clockLock);
    lastBlockAt = esp_timer_get_time();
    portEXIT_CRITICAL(&clockLock);
    loaded = true;
    // Loading may take turns with the main task, reading may not wait.
    vTaskPrioritySet(nullptr, 10);
  }
  TimeCounter counter;
  TimeRing ring;
  int fails = 0;
  // Ends by itself when the chip does not answer and after too long a pause.
  while(readerRun.load() && !loadError && fails < FAILS_MOST && !counter.lost())
  {
    const int count = ring.read(chipBus, counter, memory->read);
    const uint32_t put = blocksPut.load(std::memory_order_relaxed);
    const uint32_t room = BLOCKS - (put - blocksTaken.load(std::memory_order_acquire));
    if(count > 0)
    {
      // Blocks without room are lost, as the decoders allow.
      const uint32_t kept = min(uint32_t(count), room);
      for(uint32_t i = 0; i < kept; i++) memory->blocks[(put + i) % BLOCKS] = memory->read[i];
      blocksPut.store(put + kept, std::memory_order_release);
      portENTER_CRITICAL(&clockLock);
      lastBlockAt = esp_timer_get_time();
      portEXIT_CRITICAL(&clockLock);
    }
    double seconds;
    int64_t at;
    if(count >= 0 && counter.position(seconds, at)) takePosition(seconds, at);
    fails = count >= 0 ? 0 : fails + 1;
    vTaskDelay(pdMS_TO_TICKS(count > 0 ? READ_MS : 10));
  }
  readerDone = true;
  vTaskDelete(nullptr);
}

// The running plan's decoder of a station
template<class F> static auto withDecoder(int i, F use)
{
  return plan == TIME_PLAN_EAST ? use(memory->east[i]) : use(memory->west[i]);
}

// Starts the task that loads the plan's program and reads its results.
static bool startReader()
{
  for(int i = 0; i < DECODERS; i++)
  {
    const TimeStationId station = TimeStationId(firstStation[plan] + i);
    withDecoder(i, [&](auto &decoder) { decoder.begin(station, timeKernelBlockSeconds()); });
    kept[station] = reports[station].valid || reports[station].itemsUtc;
    marks[station] = -1;
    markTimes[station] = 0;
  }
  blocksPut = blocksTaken = 0;
  stationTaken = 0;
  programStart = 0;
  planStage = PLAN_LOADING;
  loaded = false;
  readerRun = true;
  readerDone = false;
  if(xTaskCreatePinnedToCore(readerTask, "time", 4096, nullptr, 1, nullptr, 1) == pdPASS) return true;
  readerDone = true;
  loadError = "Not enough memory";
  return false;
}

static void planLoaded(int64_t now)
{
  planStage = PLAN_RUNNING;
  timeGivenAt = now;
  heardAt = 0;
}

const char *timeSignalsStart()
{
  timeSignalsStop();
  memset(reports, 0, sizeof(reports));
  memset(unixZeros, 0, sizeof(unixZeros));
  memset(outagesOver, 0, sizeof(outagesOver));
  for(TimeReport &r : reports)
  {
    r.second = -1;
    memset(r.code, 255, sizeof(r.code));
  }
  memory = static_cast<TimeMemory *>(heap_caps_malloc(sizeof(TimeMemory), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if(!memory) return "Not enough memory";

  // The program's output must not play.
  muteOn(MUTE_FORCE, true, true);
  chipTaken = true;
  reportedAt = 0;
  plan = timePlanIdx < TIME_PLANS ? TimeKernelPlan(timePlanIdx) : TIME_PLAN_WEST;
  if(!startReader()) return loadError;
  while(!loaded.load() && !readerDone.load()) delay(5);
  if(!loaded.load()) return loadError;
  planLoaded(esp_timer_get_time());
  return nullptr;
}

void timeSignalsStop()
{
  readerRun = false;
  while(!readerDone.load()) delay(1);
  free(memory);
  memory = nullptr;
  if(!chipTaken) return;
  chipTaken = false;
  // Power the chip up for the band and mode, as at boot.
  rx.restart(RESET_PIN, MW_BAND_TYPE);
  rx.setVolume(volume);
  patchesForget();
  selectBand(bandIdx, false);
}

// The time that a plan's stations gave stays, and nothing more is received of
// them until a program is loaded: the other plan's, or the same one anew.
static void leavePlan(TimeKernelPlan next)
{
  nextPlan = next;
  for(int i = 0; i < DECODERS; i++)
  {
    TimeReport &r = reports[firstStation[plan] + i];
    r.heard = false;
    r.second = -1;
    memset(r.code, 255, sizeof(r.code));
  }
  readerRun = false;
  planStage = PLAN_LEAVING;
}

// Goes on to the other plan when no station has given its time for long, and
// starts anew when the reader has ended by itself. True while a plan is running.
static bool planTick(int64_t now)
{
  if(planStage == PLAN_LEAVING && readerDone.load())
  {
    plan = nextPlan;
    startReader();
  }
  // A plan that could not be loaded gets its time too, and then the other one is tried.
  if(planStage == PLAN_LOADING && (loaded.load() || readerDone.load())) planLoaded(now);
  if(planStage != PLAN_RUNNING) return false;
  const bool heard = heardAt && now - heardAt < HEARD_US;
  if(readerDone.load() && !loadError) leavePlan(plan);
  else if(now - timeGivenAt > (heard ? PLAN_HEARD_US : PLAN_US)) leavePlan(plan == TIME_PLAN_EAST ? TIME_PLAN_WEST : TIME_PLAN_EAST);
  return planStage == PLAN_RUNNING && !readerDone.load();
}

static void takeReports(int64_t now)
{
  portENTER_CRITICAL(&clockLock);
  const int64_t start = programStart, last = lastBlockAt;
  portEXIT_CRITICAL(&clockLock);
  if(!start) return;
  const bool still = now - last > STILL_US;
  bool given = false;
  for(int i = 0; i < DECODERS; i++)
  {
    const TimeStationId station = TimeStationId(firstStation[plan] + i);
    const double late = timeKernelLate(station);
    TimeReport &r = reports[station];
    // A mark keeps its time: the two clocks drift apart.
    const double mark = withDecoder(i, [](auto &decoder) { return decoder.mark(); });
    const bool moved = mark != marks[station];
    if(moved)
    {
      marks[station] = mark;
      markTimes[station] = mark < 0 ? 0 : start + int64_t((mark + late) * 1e6);
    }
    const TimeReport &fresh = withDecoder(i, [&](auto &decoder) -> const TimeReport & { return decoder.report((now - start) * 1e-6 - late); });
    if(kept[station] && !fresh.valid)
    {
      r.heard = fresh.heard;
      r.snr = fresh.snr;
      r.second = fresh.second;
      memcpy(r.code, fresh.code, sizeof(r.code));
    }
    else
    {
      kept[station] = false;
      const TimeReport before = r;
      r = fresh;
      if(before.outageStart && !fresh.itemsUtc)
      {
        // JJY's time comes in long before its next announcement.
        r.outageStart = before.outageStart;
        r.outageDays = before.outageDays;
        r.outageDaytime = before.outageDaytime;
        r.itemsUtc = before.itemsUtc;
      }
      else if(r.outageStart && r.itemsUtc == outagesOver[station])
      {
        r.outageStart = r.outageDays = 0;
        r.outageDaytime = false;
      }
      r.markUs = markTimes[station];
    }
    if(still)
    {
      r.heard = false;
      r.second = -1;
    }
    if(r.heard) heardAt = now;
    // The time of a station that sends no code any more has no new marks.
    given |= moved && fresh.valid;
  }
  if(given)
  {
    timeGivenAt = now;
    if(timePlanIdx != plan)
    {
      timePlanIdx = plan;
      prefsRequestSave(SAVE_SETTINGS);
    }
  }
}

// Times end an hour after their last mark, and what was sent with them when it
// is over.
static void endOld(int64_t now)
{
  for(int i = 0; i < TIME_STATIONS; i++)
  {
    TimeReport &r = reports[i];
    if(r.valid && r.markUs)
    {
      unixZeros[i] = r.utc * 1000000 - r.markUs;
      r.valid = now - r.markUs <= TIME_AGE_MOST * 1000000;
    }
    if(!unixZeros[i]) continue;
    const int64_t announced = r.outageStart ? r.itemsUtc : 0;
    timeItemsEnd(TimeStationId(i), r, (unixZeros[i] + now) / 1000000);
    if(announced && !r.outageStart) outagesOver[i] = announced;
  }
}

// The blocks that wait for the decoders.
static void takeBlocks(int64_t began)
{
  uint32_t taken = blocksTaken.load(std::memory_order_relaxed);
  while(taken != blocksPut.load(std::memory_order_acquire) && esp_timer_get_time() - began < TICK_US)
  {
    const TimeBlock &block = memory->blocks[taken % BLOCKS];
    const TimeStationId station = TimeStationId(firstStation[plan] + stationTaken);
    TimeSample sums[TimeDecoder::SUMS_MOST];
    if(timeKernelSums(station, block, sums)) withDecoder(stationTaken, [&](auto &decoder) { decoder.block(block.number, sums); });
    if(++stationTaken < DECODERS) continue;
    stationTaken = 0;
    blocksTaken.store(++taken, std::memory_order_release);
  }
}

void timeSignalsTick()
{
  if(!memory) return;
  const int64_t began = esp_timer_get_time();
  const bool runs = planTick(began);
  if(runs) takeBlocks(began);
  if(began - reportedAt < REPORT_US) return;
  reportedAt = began;
  if(runs) takeReports(began);
  endOld(began);
}

const TimeReport &timeSignalsReport(TimeStationId station) { return reports[station]; }

bool timeSignalsSetClock(TimeStationId station)
{
  const TimeReport &r = reports[station];
  if(!r.valid || !r.markUs) return false;
  const int64_t now = r.utc * 1000000 + esp_timer_get_time() - r.markUs;
  clockSetEpoch(now / 1000000, now % 1000000, true);
  return true;
}
