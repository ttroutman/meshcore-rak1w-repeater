// Run the RAK12500 driver and location provider through periodic acquisitions.
// The clock, the I2C replies and the receiver's sleep are simulated. No USB device is used.
#include <Arduino.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <SparkFun_u-blox_GNSS_Arduino_Library.h>   // the simulated receiver

// The provider also constructs a serial receiver on boards using I2C.
enum { INPUT, OUTPUT, LOW = 0, HIGH = 1 };
void digitalWrite(int, int) {}
void pinMode(int, int) {}
int digitalRead(int) { return LOW; }
void yield() {}
struct HardwareSerial : Stream {
  unsigned bytes = 0, lose = 0;
  void setPins(int, int) {}
  void begin(uint32_t) {}
  void end() {}
  size_t write(uint8_t) override {   // the receiver's serial input: any byte wakes it
    ++bytes;
    if (lose) --lose;
    else SFE_UBLOX_GNSS::asleep = false;
    return 1;
  }
} Serial1;

#include <helpers/sensors/RakLocationProvider.h>
void LocationProvider::sendSentence(const char*) {}

struct Clock : mesh::RTCClock {
  uint32_t base = 1715770351;  // default cold boot time
  unsigned writes = 0;
  uint32_t getCurrentTime() override { return base + millis() / 1000; }
  void setCurrentTime(uint32_t utc) override {
    ++writes;
    base = utc - millis() / 1000;
  }
};

static void check(bool ok, const char* what) {
  printf("%s   %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) exit(1);
}

static UBX_NAV_PVT_data_t report(time_t utc) {
  const auto t = *gmtime(&utc);
  UBX_NAV_PVT_data_t p{};
  p.year = t.tm_year + 1900;
  p.month = t.tm_mon + 1;
  p.day = t.tm_mday;
  p.hour = t.tm_hour;
  p.min = t.tm_min;
  p.sec = t.tm_sec;
  p.flags.bits.gnssFixOK = 1;
  p.valid.bits.validTime = p.valid.bits.validDate = p.valid.bits.fullyResolved = 1;
  p.fixType = 3;
  p.lat = 123456780;
  p.lon = -234567890;
  p.height = 40000;
  p.numSV = 7;
  return p;
}

int main() {
  using GPS = SFE_UBLOX_GNSS;
  Clock clock;
  RakI2cGpsDriver driver;
  RakLocationProvider gps(driver, &clock);
  constexpr unsigned periodMs = 1800 * 1000;
  const uint32_t start = GpsGuard::minEpoch() + 2 * 86400;
  auto utc = [&]() { return start + millis() / 1000; };
  auto poll = [&](UBX_NAV_PVT_data_t p) {
    GPS::next = p;
    gps.loop();
    delay(1000);
  };
  check(gps.detect(0), "I2C receiver detected");
  gps.setGpsPeriod(periodMs / 1000);
  gps.setGpsOn(true);
  GPS::timeout = true;
  poll(report(utc()));
  check(clock.writes == 0 && !gps.getLastFix().valid, "no data at startup leaves clock and position alone");
  GPS::timeout = false;
#ifdef PATCHED
  auto invalid = [&](auto spoil) {
    for (int i = 0; i < 3; ++i) {
      auto p = report(utc());
      spoil(p);
      poll(p);
    }
  };
  invalid([](auto& p) { p.valid.bits.validTime = 0; });
  invalid([](auto& p) { p.valid.bits.validDate = 0; });
  invalid([](auto& p) { p.valid.bits.fullyResolved = 0; });
  invalid([](auto& p) { p.flags.bits.gnssFixOK = 0; });
  invalid([](auto& p) { p.month = 13; });
  check(clock.writes == 0 && !gps.getLastFix().valid, "invalid fixes, unresolved UTC and bad dates cannot sync");
  const auto frozen = report(utc());
  for (int i = 0; i < 4; ++i) poll(frozen);
  check(clock.writes == 0, "identical reports cannot establish advancing GPS time");
#endif
  for (int i = 0; i < 5 && gps.isActive(); ++i) poll(report(utc()));
  const auto first = gps.getLastFix();
  check(first.valid && first.latitude == 12345678 && first.longitude == -23456789 &&
        clock.writes == 1 && clock.getCurrentTime() == utc() && !gps.isActive(),
        "first good fix updates position and clock, then pauses acquisition");
  auto idle = [&](unsigned seconds) {
    for (unsigned i = 0; i < seconds; ++i) {
      gps.loop();
      delay(1000);
    }
  };
  auto diagHas = [&](const char* text) {
    char d[152]{};
    gps.formatDiagnostics(d, sizeof(d));
    return strstr(d, text) != nullptr;
  };
  auto diagCount = [&](const char* name) {
    char d[152]{};
    gps.formatDiagnostics(d, sizeof(d));
    const char* at = strstr(d, name);
    return at ? strtoul(at + strlen(name), nullptr, 10) : 0UL;
  };
  idle(15);
#ifndef PATCHED
  check(GPS::sleepCommands == 0, "reproduced: before patch 0006 the receiver is never told to sleep");
#else
  check(GPS::sleepCommands == 1 && GPS::asleep && GPS::sleepDuration == 0 &&
        GPS::sleepSources == VAL_RXM_PMREQ_WAKEUPSOURCE_UARTRX && diagHas(" asleep:2 slept:1 sleepfail:0 rewake:0"),
        "after the fix the receiver is put to sleep without a time limit, woken only by its serial input");
  const unsigned polls = GPS::polls, bytes = Serial1.bytes, probes = TwoWire::probes;
  idle(600);
  check(GPS::polls == polls && Serial1.bytes == bytes && TwoWire::probes == probes + 1 && GPS::asleep,
        "a sleeping receiver gets no polls and no wake byte, only an address check every ten minutes");
#endif

  GPS::timeout = true;
  delay(periodMs);
  poll(report(utc()));
#ifndef PATCHED
  check(clock.writes == 2 && clock.getCurrentTime() == first.timestamp + 1,
        "reproduced 30-minute rollback on I2C timeout before patch 0005");
#else
  check(clock.writes == 1 && gps.getLastFix().acquiredAt == first.acquiredAt && gps.isActive(),
        "a timeout cannot turn the cached fix into a fresh one");
  check(Serial1.bytes == bytes + 1 && !GPS::asleep && GPS::polls == polls,
        "the next search wakes the receiver with one serial byte and waits before asking it");
  delay(GPS_PERIODIC_ACQUISITION_TIMEOUT_MS);
  poll(report(utc()));
  check(!gps.isActive() && gps.getFixStats().consecutiveMisses == 1 && clock.getCurrentTime() == utc(),
        "expired acquisition records a miss while the clock keeps running");
  delay(periodMs);
  GPS::timeout = false;
  for (int i = 0; i < 4; ++i) poll(report(utc() - 1800));
  check(clock.writes == 1 && clock.getCurrentTime() == utc(),
        "advancing timestamps 30 minutes behind the RTC cannot roll it back");
  for (int i = 0; i < 5 && gps.isActive(); ++i) poll(report(utc()));
  check(clock.writes == 2 && clock.getCurrentTime() == utc() && !gps.isActive() &&
        gps.getFixStats().consecutiveMisses == 0, "fresh data restores periodic sync after a miss");
  delay(periodMs);
  poll(report(utc()));
  check(clock.writes == 2 && gps.isActive(), "a new acquisition needs two fresh reports");
  for (int i = 0; i < 4; ++i) poll(report(utc()));
  check(clock.writes == 3 && clock.getCurrentTime() == utc(), "next periodic sync also succeeds");

  // Four hours between local adverts. Even if every poll fails, the next
  // advert must reflect elapsed wall time, not a replay of the last fix.
  const auto saved = gps.getLastFix();
  GPS::timeout = true;
  for (int i = 0; i < 4 * 3600; ++i) {
    gps.loop();
    delay(1000);
  }
  check(clock.writes == 3 && clock.getCurrentTime() == utc() &&
        gps.getLastFix().acquiredAt == saved.acquiredAt && gps.getFixStats().consecutiveMisses > 1,
        "four hours of failed reads leave the clock advancing and the last fix unchanged");
  char diag[152]{};
  gps.formatDiagnostics(diag, sizeof(diag));
  check(strstr(diag, "sync:3 ") && strstr(diag, "rejected:") && !strstr(diag, "rejected:0 ") &&
        strstr(diag, "timeout:") && !strstr(diag, "timeout:0 ") && strstr(diag, "rtc:"),
        "diagnostics report the clock writes, stale UTC rejects and timeouts");

  // The rest covers patch 0006: sleep between fixes, and a limit on the first search.
  GPS::timeout = false;
  auto fix = [&]() {
    const unsigned before = clock.writes;
    for (int i = 0; i < 400 && clock.writes == before; ++i) poll(report(utc()));
    return clock.writes == before + 1;
  };
  auto search = [&]() {   // run to the start of the next search
    for (int i = 0; i < 2 * 86400 && !gps.isActive(); ++i) idle(1);
    return gps.isActive();
  };
  check(search() && fix() && !gps.isActive(), "a fix again after the failed reads");
  idle(10);
  check(GPS::asleep, "asleep again");

  Serial1.lose = 1;
  unsigned sent = Serial1.bytes;
  const unsigned long rewakes = diagCount(" rewake:");
  check(search() && GPS::asleep, "a lost wake byte leaves the receiver asleep");
  check(fix() && Serial1.bytes == sent + 2 && diagCount(" rewake:") == rewakes + 1,
        "the wake byte is repeated until the receiver answers");

  GPS::ignoreSleep = true;
  unsigned commands = GPS::sleepCommands;
  const unsigned long fails = diagCount(" sleepfail:");
  idle(60);
  check(GPS::sleepCommands == commands + 3 && !GPS::asleep && diagHas(" asleep:0 ") &&
        diagCount(" sleepfail:") == fails + 3,
        "a receiver that keeps answering is asked three times, then reported as awake");
  GPS::ignoreSleep = false;
  check(search() && fix(), "it still gives fixes");
  idle(15);
  check(GPS::asleep && diagHas(" asleep:2 "), "and sleeps once it takes the command");

  GPS::asleep = false;   // something other than the firmware woke it
  commands = GPS::sleepCommands;
  idle(660);
  check(GPS::sleepCommands == commands + 1 && GPS::asleep && diagCount(" sleepfail:") == fails + 4 &&
        diagHas(" asleep:2 "), "a receiver that woke by itself is back asleep within ten minutes");

  check(search() && fix(), "next fix");
  GPS::timeout = true;   // awake, but its replies come too late: that is not sleep
  GPS::ignoreSleep = true;
  idle(30);
  check(!GPS::asleep && diagHas(" asleep:0 "), "late replies are not mistaken for sleep");
  GPS::timeout = GPS::ignoreSleep = false;

  commands = GPS::sleepCommands;
  check(search(), "next search");
  gps.setGpsOn(false);
  idle(10);
  sent = Serial1.bytes;
  const unsigned asked = GPS::polls;
  idle(3 * 3600);
  check(GPS::sleepCommands == commands + 1 && GPS::asleep && !gps.isActive() && Serial1.bytes == sent && GPS::polls == asked,
        "gps off puts the receiver to sleep and keeps it there");
  gps.setGpsOn(true);
  check(Serial1.bytes == sent + 1 && !GPS::asleep && fix(), "gps on wakes it for a fix");
  commands = GPS::sleepCommands;
  gps.setGpsOn(false);
  gps.setGpsOn(true);
  idle(10);
  check(GPS::sleepCommands == commands && !GPS::asleep, "off and on again at once sends no sleep command");

  // A restart that finds the receiver asleep, at a place without reception.
  GPS::asleep = true;
  GPS::timeout = false;
  const unsigned before = GPS::sleepCommands;
  Clock clock2;
  RakI2cGpsDriver driver2;
  RakLocationProvider gps2(driver2, &clock2);
  auto run2 = [&](unsigned seconds, bool sky) {
    for (unsigned i = 0; i < seconds; ++i) {
      auto p = report(utc());
      p.flags.bits.gnssFixOK = sky;
      GPS::next = p;
      gps2.loop();
      delay(1000);
    }
  };
  check(gps2.autoDetect() && !GPS::asleep, "a restart wakes a sleeping receiver to detect it");
  check(gps2.getFirstFixTimeout() == 3600, "the first search is limited to an hour by default");
  gps2.setFirstFixTimeout(900);
  gps2.setGpsPeriod(86400);
  gps2.setGpsOn(true);
  run2(10, false);
  check(GPS::sleepCommands == before && gps2.isActive(), "the start sequence does not put it to sleep");
  run2(880, false);
  check(gps2.isActive() && gps2.getFixStats().consecutiveMisses == 0, "the first search runs up to its limit");
  run2(20, false);
  check(!gps2.isActive() && gps2.getFixStats().consecutiveMisses == 1 && GPS::asleep && clock2.writes == 0,
        "at the limit the search ends as a miss and the receiver sleeps");
  run2(3500, false);
  check(!gps2.isActive(), "no search during the next hour");
  run2(100, false);
  check(gps2.isActive() && !GPS::asleep, "an hour after the miss it searches again, not a day later");
  run2(60, true);
  check(clock2.writes == 1 && !gps2.isActive() && gps2.getLastFix().valid, "the fix sets the clock");
  run2(86000, true);
  check(!gps2.isActive() && GPS::asleep && clock2.writes == 1, "after a fix the receiver sleeps for the whole period");
  run2(500, false);
  check(gps2.isActive() && gps2.getFixStats().consecutiveMisses == 0, "the daily search starts");
  run2(300, false);
  check(!gps2.isActive() && gps2.getFixStats().consecutiveMisses == 1, "a later search ends after five minutes");
  run2(4000, true);
  check(clock2.writes == 1 && !gps2.isActive(), "and is not repeated within the hour: the clock is already set");
  run2(86400, true);
  check(clock2.writes == 2, "the next daily search sets the clock again");
#endif
}
