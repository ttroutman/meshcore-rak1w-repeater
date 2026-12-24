#pragma once
#include <ctime>

// Date conversion for MeshCore's GpsGuard. Keep all host calculations in UTC.
struct DateTime {
  std::tm fields{};
  DateTime(int year, int month, int day, int hour, int minute, int second) {
    fields.tm_year = year - 1900;
    fields.tm_mon = month - 1;
    fields.tm_mday = day;
    fields.tm_hour = hour;
    fields.tm_min = minute;
    fields.tm_sec = second;
  }
  DateTime(const char* date, const char* time) {
    strptime(date, "%b %e %Y", &fields);
    strptime(time, "%H:%M:%S", &fields);
  }
  uint32_t unixtime() { return timegm(&fields); }
};
