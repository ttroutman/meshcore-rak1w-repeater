// Host test of the retransmit-delay limit, built around the real src/Dispatcher.cpp.
// A fake radio hands the dispatcher one received packet; the test "mesh" asks for it to be
// retransmitted after a chosen delay; a fake clock is advanced until the radio is asked to send.
#include <Dispatcher.h>
#include <helpers/StaticPoolPacketManager.h>
#include <stdio.h>
#include <string.h>
#include <vector>
using namespace mesh;

struct FakeClock : MillisecondClock {
  unsigned long now = 5000;
  unsigned long getMillis() override { return now; }
};

struct FakeRadio : Radio {
  FakeClock* clock;
  std::vector<uint8_t> pending;
  long sent_at = -1;
  uint32_t airtime_errs = 0;
  int recvRaw(uint8_t* bytes, int sz) override {
    if (pending.empty()) return 0;
    int n = (int)pending.size(); memcpy(bytes, pending.data(), n); pending.clear(); return n;
  }
  uint32_t getEstAirtimeFor(int) override { return 300; }
#ifdef PATCHED
  uint32_t getNumAirtimeErrors() const override { return airtime_errs; }
#endif
  float packetScore(float, int) override { return 1.0f; }
  bool startSendRaw(const uint8_t*, int) override { sent_at = (long)clock->now; return true; }
  bool isSendComplete() override { return true; }
  void onSendFinished() override { }
  bool isInRecvMode() const override { return true; }
};

struct TestMesh : Dispatcher {
  uint32_t want_delay = 0;
  TestMesh(Radio& r, MillisecondClock& ms, PacketManager& mgr) : Dispatcher(r, ms, mgr) { }
  DispatcherAction onRecvPacket(Packet* pkt) override { return ACTION_RETRANSMIT_DELAYED(2, want_delay); }
  int calcRxDelay(float, uint32_t) const override { return 0; }
  uint16_t flags() const { return _err_flags; }
};

// returns how long after reception the packet was sent (ms), or -1 if not within 'limit_ms'
static long run(uint32_t delay_ms, unsigned long limit_ms, uint16_t* flags_out, uint32_t airtime_errs = 0) {
  FakeClock clock; FakeRadio radio; radio.clock = &clock; radio.airtime_errs = airtime_errs;
  StaticPoolPacketManager mgr(8);
  TestMesh mesh(radio, clock, mgr);
  mesh.begin();
  mesh.want_delay = delay_ms;
  const uint8_t raw[] = { (PAYLOAD_TYPE_GRP_TXT << 2) | ROUTE_TYPE_FLOOD, 0x00, 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20 };
  radio.pending.assign(raw, raw + sizeof(raw));
  unsigned long t0 = clock.now;
  while (radio.sent_at < 0 && clock.now - t0 <= limit_ms) { mesh.loop(); clock.now += 10; }
  *flags_out = mesh.flags();
  return radio.sent_at < 0 ? -1 : radio.sent_at - (long)t0;
}

int main() {
  int failed = 0;
  struct { const char* what; uint32_t delay; long expect; bool capped; } cases[] = {
    { "normal backoff, 0.9 s",              900,       900,   false },
    { "normal backoff, 5 s",                5000,      5000,  false },
    { "exactly at the limit, 60 s",         60000,     60000, false },
    { "just over the limit",                60010,     60000, true  },
    { "the Dec 19 hold, 173 min",           10380000,  60000, true  },
    { "the RAK's Dec 18 hold, 254 min",     15240000,  60000, true  },
    { "largest value the field holds",      0xFFFFFF,  60000, true  },
  };
  for (auto& c : cases) {
    uint16_t flags = 0;
    long got = run(c.delay, 17000000UL, &flags);
#ifdef PATCHED
    bool flag_set = (flags & ERR_EVENT_TX_DELAY_CAPPED) != 0;
    bool ok = got >= c.expect && got <= c.expect + 20 && flag_set == c.capped;
    printf("%-34s asked %8u ms -> sent after %8ld ms, capped flag %d   %s\n", c.what, c.delay, got, flag_set, ok ? "ok" : "FAIL");
    if (!ok) failed++;
#else
    printf("%-34s asked %8u ms -> sent after %8ld ms (%.1f min)\n", c.what, c.delay, got, got / 60000.0);
#endif
  }
#ifdef PATCHED
  uint16_t flags = 0;
  run(900, 5000, &flags, 0);
  bool clean = flags == 0;
  run(900, 5000, &flags, 3);
  bool raised = (flags & ERR_EVENT_BAD_AIRTIME) != 0 && (flags & ERR_EVENT_TX_DELAY_CAPPED) == 0;
  printf("%-34s no errors -> flags clear %d; radio reports 3 bad estimates -> airtime flag %d   %s\n",
         "airtime flag follows the radio", clean, raised, (clean && raised) ? "ok" : "FAIL");
  if (!(clean && raised)) failed++;
  printf(failed ? "\n%d FAILED\n" : "\nall passed\n", failed);
#endif
  return failed;
}
