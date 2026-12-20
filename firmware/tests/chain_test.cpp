// The whole chain on the bench: the real radio wrapper and the real dispatcher, with the repeater's own
// delay formula (copied from examples/simple_repeater/MyMesh.cpp and src/Mesh.cpp) in between.
// One airtime reading fails, at the moment a received flood packet is being scheduled for retransmit.
#include <helpers/radiolib/RadioLibWrappers.h>
#include <helpers/StaticPoolPacketManager.h>
#include <stdio.h>
#include <string.h>
#include <random>
#include <vector>
#include <algorithm>
using namespace mesh;

static uint32_t lora_us(int len) {   // SF7, 62.5 kHz, CR 4/5, preamble 32: this board's settings
  double tsym = 128.0 / 62500.0 * 1e6, num = 8.0 * len + 16 - 28 + 8 + 20;
  return (uint32_t)((32 + 4.25 + 8 + ceil(num / 28.0) * 5) * tsym);
}
struct FakePhy : PhysicalLayer {
  bool fail = false;
  RadioLibTime_t getTimeOnAir(size_t len) override { return fail ? (uint32_t)RADIOLIB_ERR_WRONG_MODEM : lora_us((int)len); }
  Module* getMod() override { return nullptr; }
};
struct FakeBoard : MainBoard {
  uint16_t getBattMilliVolts() override { return 4000; }
  const char* getManufacturerName() const override { return "test"; }
  void reboot() override { }
  uint8_t getStartupReason() const override { return 0; }
};
struct Wrapper : RadioLibWrapper {
  Wrapper(PhysicalLayer& r, MainBoard& b) : RadioLibWrapper(r, b) { }
  bool isReceivingPacket() override { return false; }
  void setParams(float, float, uint8_t, uint8_t) override { }
  float getCurrentRSSI() override { return -100; }
};
struct FakeClock : MillisecondClock { unsigned long now = 5000; unsigned long getMillis() override { return now; } };

// the dispatcher's radio: packets in and out are faked, airtime questions go to the real wrapper
struct BenchRadio : Radio {
  Wrapper* w; FakeClock* clock; std::vector<uint8_t> pending; long sent_at = -1;
  int recvRaw(uint8_t* b, int) override { if (pending.empty()) return 0; int n = (int)pending.size(); memcpy(b, pending.data(), n); pending.clear(); return n; }
  uint32_t getEstAirtimeFor(int len) override { return w->getEstAirtimeFor(len); }
#ifdef PATCHED
  uint32_t getNumAirtimeErrors() const override { return w->getNumAirtimeErrors(); }
#endif
  float packetScore(float, int) override { return 1.0f; }
  bool startSendRaw(const uint8_t*, int) override { sent_at = (long)clock->now; return true; }
  bool isSendComplete() override { return true; }
  void onSendFinished() override { }
  bool isInRecvMode() const override { return true; }
};
struct Repeater : Dispatcher {
  FakePhy* phy; std::mt19937* rng; float tx_delay_factor = 1.5f; bool fail_this_one = true;
  Repeater(Radio& r, MillisecondClock& ms, PacketManager& mgr) : Dispatcher(r, ms, mgr) { }
  uint32_t nextInt(uint32_t _min, uint32_t _max) { uint32_t num = (*rng)(); return (num % (_max - _min)) + _min; }   // src/Utils.cpp
  DispatcherAction onRecvPacket(Packet* packet) override {
    phy->fail = fail_this_one;                         // the one bad reading
    uint32_t t = (_radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) * tx_delay_factor);   // MyMesh::getRetransmitDelay
    uint32_t d = nextInt(0, 5*t + 1);
    phy->fail = false;
    uint8_t n = packet->getPathHashCount();
    return ACTION_RETRANSMIT_DELAYED(n + 1, d);        // Mesh::routeRecvPacket
  }
  int calcRxDelay(float, uint32_t) const override { return 0; }
  uint16_t flags() const { return _err_flags; }
};

static void scenario(float factor, bool fail, int trials) {
  std::mt19937 rng(12345);
  std::vector<double> held; uint16_t all_flags = 0; uint32_t errs = 0;
  for (int i = 0; i < trials; i++) {
    FakeBoard board; FakePhy phy; Wrapper w(phy, board); FakeClock clock;
    BenchRadio radio; radio.w = &w; radio.clock = &clock;
    StaticPoolPacketManager mgr(8);
    Repeater rep(radio, clock, mgr); rep.phy = &phy; rep.rng = &rng; rep.tx_delay_factor = factor; rep.fail_this_one = fail;
    rep.begin();
    w.getEstAirtimeFor(255);                           // an earlier send has already asked about a full-size packet
    uint8_t raw[2 + 16 * 2 + 60]; raw[0] = (PAYLOAD_TYPE_GRP_TXT << 2) | ROUTE_TYPE_FLOOD; raw[1] = 0x40 | 16;   // 16 hops, 2-byte relay IDs
    for (size_t k = 2; k < sizeof(raw); k++) raw[k] = (uint8_t)k;
    radio.pending.assign(raw, raw + sizeof(raw));
    unsigned long t0 = clock.now;
    while (radio.sent_at < 0 && clock.now - t0 < 18000000UL) { rep.loop(); clock.now += (clock.now - t0 < 20000) ? 10 : 1000; }
    held.push_back(radio.sent_at < 0 ? -1 : (radio.sent_at - (long)t0) / 1000.0);
    all_flags |= rep.flags();
#ifdef PATCHED
    errs += w.getNumAirtimeErrors();
#endif
  }
  std::sort(held.begin(), held.end());
  double sum = 0; int over30 = 0; for (double h : held) { sum += h; if (h > 1800) over30++; }
  printf("  txdelay %.1f, %s: held %7.1f s on average, longest %8.1f s (%5.1f min), over 30 min in %4.1f%% of %d runs, flags %u",
         factor, fail ? "one bad reading " : "no bad reading  ", sum / trials, held.back(), held.back() / 60, 100.0 * over30 / trials, trials, all_flags);
#ifdef PATCHED
  printf(", bad readings counted %u", errs);
#endif
  printf("\n");
}

int main() {
  scenario(1.5f, false, 2000);
  for (float f : {1.5f, 1.1f, 0.5f}) scenario(f, true, 2000);
  return 0;
}
