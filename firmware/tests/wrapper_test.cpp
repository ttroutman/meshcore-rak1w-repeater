// Host test of the airtime guard, built around the real src/helpers/radiolib/RadioLibWrappers.cpp.
// A fake radio object stands in for RadioLib's SX1262 and answers getTimeOnAir() as scripted.
#include <helpers/radiolib/RadioLibWrappers.h>
#include <stdio.h>

// LoRa airtime in microseconds (Semtech SX126x formula), used as the "real" answer.
static uint32_t lora_us(int len, int sf, double bw_khz, int cr, int preamble) {
  double tsym = (double)(1 << sf) / (bw_khz * 1000.0) * 1e6;
  int ldro = tsym > 16000.0 ? 1 : 0;
  double num = 8.0 * len + 16 - 4.0 * sf + 8 + 20;
  if (num < 0) num = 0;
  double nsym = preamble + (sf >= 7 ? 4.25 : 6.25) + 8 + ceil(num / (4.0 * (sf - 2 * ldro))) * cr;
  return (uint32_t)(nsym * tsym);
}

struct FakePhy : PhysicalLayer {
  int sf = 7; double bw = 62.5; int cr = 5; int preamble = 32;
  int fail_mode = 0;   // 0 = answer normally, 1 = error code as a time (RadioLib 7.8.1), 2 = zero (fixed RadioLib)
  RadioLibTime_t getTimeOnAir(size_t len) override {
    if (fail_mode == 1) return (uint32_t)RADIOLIB_ERR_WRONG_MODEM;   // the board's 'unsigned long' is 32 bits
    if (fail_mode == 2) return 0;
    return lora_us((int)len, sf, bw, cr, preamble);
  }
  Module* getMod() override { return nullptr; }
};

struct FakeBoard : mesh::MainBoard {
  uint16_t getBattMilliVolts() override { return 4000; }
  const char* getManufacturerName() const override { return "test"; }
  void reboot() override { }
  uint8_t getStartupReason() const override { return 0; }
};

struct TestWrapper : RadioLibWrapper {
  TestWrapper(PhysicalLayer& r, mesh::MainBoard& b) : RadioLibWrapper(r, b) { }
  bool isReceivingPacket() override { return false; }
  void setParams(float, float, uint8_t, uint8_t) override { }
  float getCurrentRSSI() override { return -100; }
};

static int failed = 0;
static void check(const char* what, bool ok) { printf("  %-78s %s\n", what, ok ? "ok" : "FAIL"); if (!ok) failed++; }

int main() {
  FakeBoard board;
  {
    printf("the value RadioLib 7.8.1 returns for a failed read: %lu us = %lu ms (%.1f min)\n",
           (unsigned long)(uint32_t)RADIOLIB_ERR_WRONG_MODEM, (unsigned long)((uint32_t)RADIOLIB_ERR_WRONG_MODEM / 1000),
           (double)((uint32_t)RADIOLIB_ERR_WRONG_MODEM / 1000) / 60000.0);
    FakePhy phy; TestWrapper w(phy, board);
    uint32_t real100 = lora_us(100, 7, 62.5, 5, 32) / 1000, real255 = lora_us(255, 7, 62.5, 5, 32) / 1000;
    printf("this board's settings (SF7, 62.5 kHz): real airtime %u ms for 100 bytes, %u ms for 255 bytes\n", real100, real255);
    check("good estimates pass through unchanged", w.getEstAirtimeFor(100) == real100 && w.getEstAirtimeFor(255) == real255);
    check("and are not counted", w.getNumAirtimeErrors() == 0);
    phy.fail_mode = 1;
    uint32_t got = w.getEstAirtimeFor(100);
    printf("  error code as a time, 100-byte packet -> estimate %u ms\n", got);
    check("error code as a time is replaced by the last good estimate (255 bytes)", got == real255);
    check("and counted once", w.getNumAirtimeErrors() == 1);
    phy.fail_mode = 2;
    check("zero (what the fixed RadioLib returns) is replaced the same way", w.getEstAirtimeFor(100) == real255 && w.getNumAirtimeErrors() == 2);
    phy.fail_mode = 0;
    check("the next good estimate is used again", w.getEstAirtimeFor(100) == real100 && w.getNumAirtimeErrors() == 2);
    w.resetStats();
    check("'clear stats' resets the count", w.getNumAirtimeErrors() == 0);
  }
  {
    FakePhy phy; TestWrapper w(phy, board);
    phy.fail_mode = 1;
    check("a bad estimate before any good one gives the 10 s default", w.getEstAirtimeFor(100) == 10000 && w.getNumAirtimeErrors() == 1);
  }
  {
    struct Edge : FakePhy { RadioLibTime_t v = 0; RadioLibTime_t getTimeOnAir(size_t) override { return v; } } phy;
    TestWrapper w(phy, board);
    phy.v = 600000000UL; uint32_t a = w.getEstAirtimeFor(255);
    phy.v = 600001000UL; uint32_t b = w.getEstAirtimeFor(255);
    check("exactly 10 minutes is accepted, anything above is replaced", a == 600000 && b == 600000 && w.getNumAirtimeErrors() == 1);
  }
  {
    FakePhy phy; TestWrapper w(phy, board);
    w.getEstAirtimeFor(255);
    phy.sf = 9; uint32_t slow = lora_us(255, 9, 62.5, 5, 16) / 1000; phy.preamble = 16;
    w.getEstAirtimeFor(255);
    phy.fail_mode = 1;
    check("after the radio settings change, the fallback follows the newer estimate", w.getEstAirtimeFor(100) == slow);
  }
  // The fallback must never be shorter than the real airtime, whatever was asked about before.
  int combos = 0, worst_short_permille = 0; long checks = 0;
  const int sfs[] = {5, 7, 8, 9, 10, 11, 12}; const double bws[] = {31.25, 62.5, 125, 250, 500}; const int crs[] = {5, 6, 7, 8};
  for (int sf : sfs) for (double bw : bws) for (int cr : crs) {
    combos++;
    int preamble = sf <= 8 ? 32 : 16;
    for (int known = 2; known <= 255; known++) {
      FakePhy phy; phy.sf = sf; phy.bw = bw; phy.cr = cr; phy.preamble = preamble;
      TestWrapper w(phy, board);
      w.getEstAirtimeFor(known);                 // the only good estimate so far
      phy.fail_mode = 1;
      for (int ask = 2; ask <= 255; ask++) {
        uint32_t real = lora_us(ask, sf, bw, cr, preamble) / 1000;
        uint32_t got = w.getEstAirtimeFor(ask);
        checks++;
        if (got < real) { int p = (int)((real - got) * 1000 / real); if (p > worst_short_permille) worst_short_permille = p; }
      }
    }
  }
  printf("  fallback vs real airtime: %ld cases over %d radio settings, worst shortfall %.1f%%\n", checks, combos, worst_short_permille / 10.0);
  check("the fallback is never shorter than the real airtime", worst_short_permille == 0);
  printf(failed ? "\n%d FAILED\n" : "\nall passed\n", failed);
  return failed;
}
