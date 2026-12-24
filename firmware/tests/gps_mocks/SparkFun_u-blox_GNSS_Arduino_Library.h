#pragma once

// Use the installed SparkFun packet layout without its Arduino transport.
#define SPARKFUN_UBLOX_ARDUINO_LIBRARY_H
#include <u-blox_structs.h>

struct TwoWire {};
inline TwoWire Wire;
enum {
  WB_IO2, WB_IO4, WB_IO5, COM_TYPE_UBX, VAL_CFG_SUBSEC_IOPORT,
  SFE_UBLOX_GNSS_ID_GPS, SFE_UBLOX_GNSS_ID_GALILEO, SFE_UBLOX_GNSS_ID_GLONASS,
  SFE_UBLOX_GNSS_ID_SBAS, SFE_UBLOX_GNSS_ID_BEIDOU, SFE_UBLOX_GNSS_ID_IMES, SFE_UBLOX_GNSS_ID_QZSS
};

struct SFE_UBLOX_GNSS {
  static inline UBX_NAV_PVT_data_t next{};
  static inline bool timeout = false;
  UBX_NAV_PVT_t packet{};
  UBX_NAV_PVT_t* packetUBXNAVPVT = &packet;

  bool begin(TwoWire&) { return true; }
  void setI2COutput(int) {}
  void enableGNSS(bool, int) {}
  void setMeasurementRate(int) {}
  void setI2CpollingWait(int) {}
  void saveConfigSelective(int) {}
  void flushPVT() { packet.moduleQueried = {}; }
  bool getPVT(uint16_t) {
    if (timeout) return false;   // SparkFun retains the old data on timeout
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
