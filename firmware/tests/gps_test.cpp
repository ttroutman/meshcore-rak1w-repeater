// Run the RAK12500 driver and location provider through periodic acquisitions.
// The clock and I2C replies are simulated. No USB device is used.
#include <Arduino.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

// The provider also constructs a serial receiver on boards using I2C.
enum { INPUT, OUTPUT, LOW = 0, HIGH = 1 };
void digitalWrite(int, int) {}
void pinMode(int, int) {}
int digitalRead(int) { return LOW; }
void yield() {}
struct HardwareSerial : Stream {
  void setPins(int, int) {}
  void begin(uint32_t) {}
  void end() {}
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

  GPS::timeout = true;
  delay(periodMs);
  poll(report(utc()));
#ifndef PATCHED
  check(clock.writes == 2 && clock.getCurrentTime() == first.timestamp + 1,
        "reproduced 30-minute rollback on I2C timeout before patch 0005");
#else
  check(clock.writes == 1 && gps.getLastFix().acquiredAt == first.acquiredAt && gps.isActive(),
        "a timeout cannot turn the cached fix into a fresh one");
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
#endif
}
