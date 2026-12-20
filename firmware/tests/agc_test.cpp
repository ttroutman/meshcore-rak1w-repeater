// The suspected trigger, on the bench: the radio chip fails to wake after the periodic gain reset.
// Real code under test: src/Dispatcher.cpp (the order of the main radio loop) and
// src/helpers/radiolib/RadioLibWrappers.cpp (resetAGC, recvRaw, the airtime estimate).
// Stand-ins: the radio chip, the board, the clock, and the repeater's delay formulas (copied from MyMesh.cpp).
#include <helpers/radiolib/RadioLibWrappers.h>
#include <helpers/StaticPoolPacketManager.h>
#include <stdio.h>
#include <string.h>
#include <random>
#include <vector>
#include <algorithm>
using namespace mesh;

struct FakeClock : MillisecondClock { unsigned long now = 5000; unsigned long getMillis() override { return now; } };

static uint32_t lora_us(int len) {   // SF7, 62.5 kHz, CR 4/5, preamble 32: this board's settings
  double tsym = 128.0 / 62500.0 * 1e6, num = 8.0 * len + 16 - 28 + 8 + 20;
  return (uint32_t)((32 + 4.25 + 8 + ceil(num / 28.0) * 5) * tsym);
}

struct FakeChip : PhysicalLayer {
  FakeClock* clock = nullptr;
  bool asleep = false, miss_wake = false;
  void (*isr)(void) = nullptr;
  std::vector<uint8_t> rx;
  std::vector<std::pair<long, uint8_t>> sent;   // when, and the packet's last byte
  long tx_done_at = -1, last_reset_at = -1;
  int n_resets = 0, n_missed = 0, n_reads_asleep = 0, n_tx_asleep = 0;

  // RadioLib 7.8.1, SX126x: every command first waits up to 1 s for the chip's BUSY line, which a sleeping chip
  // holds high. getPacketType() then keeps its initial 0xFF and getTimeOnAir() returns the error code as a time.
  RadioLibTime_t getTimeOnAir(size_t len) override {
    if (asleep) { n_reads_asleep++; clock->now += 1000; return (uint32_t)RADIOLIB_ERR_WRONG_MODEM; }
    return lora_us((int)len);
  }
  int16_t sleep() override { asleep = true; return RADIOLIB_ERR_NONE; }
  // RadioLib's standby() and startReceive() both begin by waking the chip (a NOP that pulls NSS low)
  int16_t standby() override { asleep = false; return RADIOLIB_ERR_NONE; }
  int16_t startReceive() override { asleep = false; return RADIOLIB_ERR_NONE; }
  size_t getPacketLength(bool update = true) override { (void)update; return rx.size(); }
  int16_t readData(uint8_t* data, size_t len) override { memcpy(data, rx.data(), len); rx.clear(); return RADIOLIB_ERR_NONE; }
  int16_t startTransmit(const uint8_t* data, size_t len, uint8_t addr = 0) override {
    (void)addr;
    if (asleep) { n_tx_asleep++; clock->now += 1000; return RADIOLIB_ERR_SPI_CMD_TIMEOUT; }
    sent.push_back({(long)clock->now, data[len - 1]});
    tx_done_at = (long)clock->now + lora_us((int)len) / 1000;
    return RADIOLIB_ERR_NONE;
  }
  int16_t finishTransmit() override { return RADIOLIB_ERR_NONE; }
  void setPacketReceivedAction(void (*func)(void)) override { isr = func; }
  float getRSSI() override { return -90; }
  float getSNR() override { return 5; }
  Module* getMod() override { return nullptr; }
  void poll() { if (tx_done_at >= 0 && (long)clock->now >= tx_done_at) { tx_done_at = -1; isr(); } }   // DIO1: transmit done
  void deliver(const std::vector<uint8_t>& bytes) { rx = bytes; isr(); }                                // DIO1: packet received
};

struct FakeBoard : MainBoard {
  uint16_t getBattMilliVolts() override { return 4000; }
  const char* getManufacturerName() const override { return "test"; }
  void reboot() override { }
  uint8_t getStartupReason() const override { return 0; }
};

struct Wrapper : RadioLibWrapper {
  FakeChip* chip;
  Wrapper(FakeChip& r, MainBoard& b) : RadioLibWrapper(r, b), chip(&r) { }
  bool isReceivingPacket() override { return false; }
  void setParams(float, float, uint8_t, uint8_t) override { }
  float getCurrentRSSI() override { return -110; }
  // sx126xResetAGC() begins with radio->sleep(true); radio->standby(STBY_RC, true); and then calibrates.
  // If the wake-up is missed, each of its remaining commands waits out the 1 s BUSY timeout: about 5 s in all.
  void doResetAGC() override {
    chip->n_resets++; chip->last_reset_at = (long)chip->clock->now;
    chip->sleep();
    if (chip->miss_wake) { chip->miss_wake = false; chip->n_missed++; chip->clock->now += 5000; }
    else chip->asleep = false;
  }
};

struct Repeater : Dispatcher {
  std::mt19937* rng; float tx_delay_factor = 1.5f; int rx_delay_ms = 600;
  Repeater(Radio& r, MillisecondClock& ms, PacketManager& mgr) : Dispatcher(r, ms, mgr) { }
  uint32_t nextInt(uint32_t _min, uint32_t _max) { uint32_t num = (*rng)(); return (num % (_max - _min)) + _min; }   // src/Utils.cpp
  DispatcherAction onRecvPacket(Packet* packet) override {
    uint32_t t = (_radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) * tx_delay_factor);   // MyMesh::getRetransmitDelay
    uint32_t d = nextInt(0, 5*t + 1);
    uint8_t n = packet->getPathHashCount();
    return ACTION_RETRANSMIT_DELAYED(n + 1, d);        // Mesh::routeRecvPacket
  }
  int calcRxDelay(float, uint32_t) const override { return rx_delay_ms; }   // MyMesh::calcRxDelay gives 0 when rxdelay is 0
  int getAGCResetInterval() const override { return 4000; }                 // agc.reset.interval 4 (seconds)
  uint16_t flags() const { return _err_flags; }
};

static std::vector<uint8_t> frame(uint8_t marker) {
  std::vector<uint8_t> raw(2 + 16 * 2 + 60);
  raw[0] = (PAYLOAD_TYPE_GRP_TXT << 2) | ROUTE_TYPE_FLOOD; raw[1] = 0x40 | 16;   // 16 hops, 2-byte relay IDs
  for (size_t k = 2; k < raw.size(); k++) raw[k] = (uint8_t)(k * 7 + marker);
  raw.back() = marker;
  return raw;
}

struct Result { double p_held = -1, q_held = -1; uint16_t flags = 0; uint32_t errs = 0; int missed = 0, reads_asleep = 0, tx_asleep = 0; };

static Result run(bool miss, int rx_delay_ms, std::mt19937& rng) {
  FakeBoard board; FakeClock clock; FakeChip chip; chip.clock = &clock; Wrapper w(chip, board);
  StaticPoolPacketManager mgr(16);
  Repeater rep(w, clock, mgr); rep.rng = &rng; rep.rx_delay_ms = rx_delay_ms;
  rep.begin();
  auto step = [&](unsigned long ms) { rep.loop(); chip.poll(); clock.now += ms; };
  while (chip.n_resets == 0) step(1);                       // the first gain reset happens at once
  long reset_due = chip.last_reset_at + 4000;
  while ((long)clock.now < reset_due - 300) step(1);
  long p_at = (long)clock.now; chip.deliver(frame(0xA1));   // packet P arrives 300 ms before the next gain reset
  chip.miss_wake = miss;                                    // ...and at that reset the chip does not wake
  while (chip.n_resets < 2) step(1);
  long q_at = chip.last_reset_at + 12000;
  while ((long)clock.now < q_at) step(1);
  q_at = (long)clock.now; chip.deliver(frame(0xB2));        // packet Q arrives later, with the chip healthy
  long stop = p_at + 300L * 60000;
  while ((long)clock.now < stop) {
    step((long)clock.now < q_at + 30000 ? 1 : 1000);
    bool p = false, q = false; for (auto& s : chip.sent) { p |= s.second == 0xA1; q |= s.second == 0xB2; }
    if (p && q && chip.tx_done_at < 0) break;
  }
  Result r;
  for (auto& s : chip.sent) {
    if (s.second == 0xA1 && r.p_held < 0) r.p_held = (s.first - p_at) / 1000.0;
    if (s.second == 0xB2 && r.q_held < 0) r.q_held = (s.first - q_at) / 1000.0;
  }
  r.flags = rep.flags(); r.missed = chip.n_missed; r.reads_asleep = chip.n_reads_asleep; r.tx_asleep = chip.n_tx_asleep;
#ifdef PATCHED
  r.errs = w.getNumAirtimeErrors();
#endif
  return r;
}

static void scenario(const char* label, bool miss, int rx_delay_ms, int trials, std::mt19937& rng) {
  std::vector<double> p, q; uint16_t flags = 0; uint32_t errs = 0; int missed = 0, reads = 0, tx_asleep = 0, lost = 0;
  for (int i = 0; i < trials; i++) {
    Result r = run(miss, rx_delay_ms, rng);
    if (r.p_held < 0 || r.q_held < 0) { lost++; continue; }
    p.push_back(r.p_held); q.push_back(r.q_held); flags |= r.flags; errs += r.errs; missed += r.missed; reads += r.reads_asleep; tx_asleep += r.tx_asleep;
  }
  std::sort(p.begin(), p.end()); std::sort(q.begin(), q.end());
  double sum = 0; int over30 = 0; for (double h : p) { sum += h; if (h > 1800) over30++; }
  printf("  %-44s P held %7.1f s on average, longest %8.1f s (%5.1f min), over 30 min in %4.1f%%; Q held at most %4.1f s; "
         "wake-ups missed %d, airtime reads from a sleeping chip %d, sends tried on a sleeping chip %d, flags %u",
         label, p.empty() ? 0 : sum / p.size(), p.empty() ? 0 : p.back(), p.empty() ? 0 : p.back() / 60, p.empty() ? 0 : 100.0 * over30 / p.size(),
         q.empty() ? 0 : q.back(), missed, reads, tx_asleep, flags);
#ifdef PATCHED
  printf(", bad estimates counted %u", errs);
#endif
  printf(lost ? ", NOT SENT within 300 min: %d\n" : "\n", lost);
}

int main() {
  std::mt19937 rng(20261220);
  scenario("wake-up works, rxdelay on:", false, 600, 300, rng);
  scenario("wake-up missed, rxdelay on:", true, 600, 2000, rng);
  scenario("wake-up missed, rxdelay 0:", true, 0, 300, rng);
  return 0;
}
