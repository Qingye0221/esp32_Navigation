// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <Arduino.h>
#include <Wire.h>

#include "BoardStopWatchInit.h"
#include "pin_config.h"

// 提示：本文件仅保留震动马达反馈与全局交互计时。
// 原 KK 表情伴侣模式（AvatarEngine / 手势 / IMU 互动）已移除。

// 声明 MotoNav 全局资源
class SwapCanvas;
extern SwapCanvas *gfx;
extern void flushAsync();
extern void flushSync();
extern bool needFlush;
extern void showPageAnimated(int target, int sx, int sy);

class CompanionMode {
 public:
  static bool vibrationReady;
  static uint32_t vibrationStopsAtMs;
  static uint32_t lastInteractionAtMs;

  // 震动马达控制 (M5IOE1)
  static void setupVibration() {
    if (!StopWatchBoard::ok) return;
    StopWatchBoard::ioe.setPwmFrequency(200);
    vibrationReady = (StopWatchBoard::ioe.setPwmDuty12bit(M5IOE1_PWM_CH1, 0, false, true) == M5IOE1_OK);
  }

  static void stopVibration() {
    if (!vibrationReady) return;
    const uint8_t pwmData[2] = {0, 0x80};
    Wire.beginTransmission(0x4F);
    Wire.write(0x1B);
    Wire.write(pwmData, 2);
    Wire.endTransmission();
    vibrationStopsAtMs = 0;
  }

  static void startVibration(uint8_t strength = 160, uint16_t durationMs = 45) {
    if (!vibrationReady) return;
    const uint16_t duty12 = static_cast<uint16_t>(strength) * 0x0FFF / 0xFF;
    const uint8_t pwmData[2] = {
        static_cast<uint8_t>(duty12 & 0xFF),
        static_cast<uint8_t>(0x80 | ((duty12 >> 8) & 0x0F)),
    };
    Wire.beginTransmission(0x4F);
    Wire.write(0x1B);
    Wire.write(pwmData, 2);
    Wire.endTransmission();
    vibrationStopsAtMs = millis() + durationMs;
  }

  static void updateVibration(uint32_t nowMs) {
    if (vibrationStopsAtMs != 0 && static_cast<int32_t>(nowMs - vibrationStopsAtMs) >= 0) {
      stopVibration();
    }
  }

  static void noteInteraction() {
    lastInteractionAtMs = millis();
  }
};

// 静态成员定义
bool CompanionMode::vibrationReady = false;
uint32_t CompanionMode::vibrationStopsAtMs = 0;
uint32_t CompanionMode::lastInteractionAtMs = 0;
