#pragma once

// 微雪 1.75 板没有 Epson RX8130 硬件 RTC。
// 这里只保留固件逻辑需要的纯时间函数（UTC 转换 / 时区），
// 硬件读写一律返回 false，避免触碰不存在的 I2C 设备。

#include <Arduino.h>
#include <time.h>
#include <sys/time.h>

// 当地时区设置 (POSIX 规范，如东八区 offsetSec=28800 对应 UTC-8)
static inline void applyTimezone(long offsetSec) {
  int hours = offsetSec / 3600;
  int mins = abs(offsetSec % 3600) / 60;
  char tzStr[32];
  if (mins > 0) {
    snprintf(tzStr, sizeof(tzStr), "UTC%+d:%02d", -hours, mins);
  } else {
    snprintf(tzStr, sizeof(tzStr), "UTC%+d", -hours);
  }
  setenv("TZ", tzStr, 1);
  tzset();
}

class RtcRX8130 {
public:
  // 纯 UTC 纪元秒转换 (无时区污染)
  static time_t timegmUtc(const struct tm *t) {
    if (!t) return 0;
    int year = t->tm_year + 1900;
    int mon = t->tm_mon;
    int mday = t->tm_mday;
    int hour = t->tm_hour;
    int min = t->tm_min;
    int sec = t->tm_sec;
    static const int daysBeforeMonth[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    int y = year - 1970;
    int leapYears = (year - 1969) / 4 - (year - 1901) / 100 + (year - 1601) / 400;
    long days = y * 365 + leapYears + daysBeforeMonth[mon] + (mday - 1);
    if (mon > 1 && ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0))) {
      days++;
    }
    return (time_t)(days * 86400L + hour * 3600L + min * 60L + sec);
  }

  // 175 板无硬件 RTC：这些同步函数安全返回 false
  static bool available;
  static bool syncToSystemTime() { return false; }
  static bool syncFromSystemTime() { return false; }
};

inline bool RtcRX8130::available = false;
