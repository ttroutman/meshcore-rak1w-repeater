#pragma once

// Use the installed SparkFun packet layout without its Arduino transport.
#define SPARKFUN_UBLOX_ARDUINO_LIBRARY_H
#include <u-blox_structs.h>

struct TwoWire {
  static inline bool absent = false;   // set by the simulated receiver while it sleeps
  static inline unsigned probes = 0;
  void beginTransmission(uint8_t) {}
  uint8_t endTransmission() { ++probes; return absent ? 2 : 0; }   // 2: address not acknowledged
};
inline TwoWire Wire;
enum {
  WB_IO2, WB_IO4, WB_IO5, COM_TYPE_UBX, VAL_CFG_SUBSEC_IOPORT,
  SFE_UBLOX_GNSS_ID_GPS, SFE_UBLOX_GNSS_ID_GALILEO, SFE_UBLOX_GNSS_ID_GLONASS,
  SFE_UBLOX_GNSS_ID_SBAS, SFE_UBLOX_GNSS_ID_BEIDOU, SFE_UBLOX_GNSS_ID_IMES, SFE_UBLOX_GNSS_ID_QZSS
};
const uint32_t VAL_RXM_PMREQ_WAKEUPSOURCE_UARTRX = 0x00000008;

struct SFE_UBLOX_GNSS {
  static inline UBX_NAV_PVT_data_t next{};
  static inline bool timeout = false;
  // Software backup: nothing on I2C, not even an acknowledge, until a byte arrives on the
  // receiver's serial input. `timeout` is an awake receiver whose reply comes too late.
  static inline bool& asleep = TwoWire::absent;
  static inline bool ignoreSleep = false;   // a receiver that does not take the command
  static inline unsigned sleepCommands = 0, polls = 0;
  static inline uint32_t sleepDuration = 1, sleepSources = 0;
  UBX_NAV_PVT_t packet{};
  UBX_NAV_PVT_t* packetUBXNAVPVT = &packet;

  bool begin(TwoWire&) { return !asleep; }
  bool powerOffWithInterrupt(uint32_t duration, uint32_t sources, bool, uint16_t) {
    ++sleepCommands;
    sleepDuration = duration;
    sleepSources = sources;
    if (!ignoreSleep) asleep = true;
    return false;
  }
  void setI2COutput(int) {}
  void enableGNSS(bool, int) {}
  void setMeasurementRate(int) {}
  void setI2CpollingWait(int) {}
  void saveConfigSelective(int) {}
  void flushPVT() { packet.moduleQueried = {}; }
  bool getPVT(uint16_t) {
    ++polls;
    if (timeout || asleep) return false;   // SparkFun retains the old data on timeout
    packet.data = next;
    packet.moduleQueried.moduleQueried1.all = UINT32_MAX;
    packet.moduleQueried.moduleQueried2.all = UINT32_MAX;
    return true;
  }

  // The driver before patch 0005 used individual getters. A failed refresh
  // leaves the previous fix flag and UTC fields readable.
  bool getGnssFixOk(uint16_t wait) {
    auto& bits = packet.moduleQueried.moduleQueried1.bits;
    if (!bits.gnssFixOK) getPVT(wait);
    bits.gnssFixOK = bits.all = 0;
    return packet.data.flags.bits.gnssFixOK;
  }
  long getLatitude(int) { return packet.data.lat; }
  long getLongitude(int) { return packet.data.lon; }
  long getAltitude(int) { return packet.data.height; }
  long getSIV(int) { return packet.data.numSV; }
  long getYear(int) { return packet.data.year; }
  long getMonth(int) { return packet.data.month; }
  long getDay(int) { return packet.data.day; }
  long getHour(int) { return packet.data.hour; }
  long getMinute(int) { return packet.data.min; }
  long getSecond(int) { return packet.data.sec; }
};
