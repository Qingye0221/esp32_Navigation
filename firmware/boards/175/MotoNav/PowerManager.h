#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "IdlePowerOff.h"

// 顶部小圆点：绿 = 蓝牙已连接，灰 = 未连接
// ================= v6.8 电池（AXP2101 电源芯片，和触摸屏共用 I2C，地址 0x34）=================
#define PMU_ADDR 0x34
bool pmuOK = false;
int batPct = -1;                       // -1 = 没接电池
bool batChg = false, usbIn = false;
int batMv = 0;
unsigned long batAt = 0, batSentAt = 0;
String pendingBat = "";

int pmuRead(uint8_t reg) {
  Wire.beginTransmission(PMU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom((uint8_t)PMU_ADDR, (uint8_t)1) != 1) return -1;
  return Wire.read();
}
void pmuSetBit(uint8_t reg, uint8_t bit) {
  int v = pmuRead(reg);
  if (v < 0 || (v & (1 << bit))) return;
  Wire.beginTransmission(PMU_ADDR);
  Wire.write(reg);
  Wire.write((uint8_t)(v | (1 << bit)));
  Wire.endTransmission();
}

// 开机时调一次：微雪 1.75 的 AXP2101（0x34），与验证过的 175C 固件一致。
// 打开电量计、电池检测、电池电压测量；并配置电源键长按关机。
void batInit() {
  pmuOK = pmuRead(0x00) >= 0;
  if (!pmuOK) { Serial.println("AXP2101 not found"); return; }
  pmuSetBit(0x18, 3);   // 电量计（0xA4 电量百分比依赖此位）
  pmuSetBit(0x68, 0);   // 电池检测
  pmuSetBit(0x30, 0);   // 电池电压测量
  // 电源键（PWRON）长按关机：REG 0x22 bit1=1 使能 PWRON>OFFLEVEL 作为关机源，
  // bit0=0 选择“关机”而非“重启”。该位复位默认来自 EFUSE，可能未使能，必须显式打开。
  int pwroffEn = pmuRead(0x22);
  if (pwroffEn >= 0) {
    Wire.beginTransmission(PMU_ADDR);
    Wire.write(0x22);
    Wire.write((uint8_t)((pwroffEn | 0x02) & ~0x01));
    Wire.endTransmission();
  }
  // 长按关机时间：REG 0x27 bits3:2=OFFLEVEL（00=4s 01=6s 10=8s 11=10s），
  // 硬件 4s 兜底；bits5:4=IRQLEVEL（00=1s 01=1.5s 10=2s 11=2.5s），设 2s 触发 PKEY 长按中断，
  // 由固件在 2s 时立即执行软件关机，手感更利落。
  int keyCtrl = pmuRead(0x27);
  if (keyCtrl >= 0) {
    Wire.beginTransmission(PMU_ADDR);
    Wire.write(0x27);
    Wire.write((uint8_t)((keyCtrl & ~0x3C) | 0x20));
    Wire.endTransmission();
  }
  // 使能 PKEY 长按中断 + 正/负边沿中断（负边沿用来识别松手，避免开机按住的那次误关机）
  pmuSetBit(0x41, 2);
  pmuSetBit(0x41, 1);
  pmuSetBit(0x41, 0);
  // 清掉开机按键遗留的中断标志
  Wire.beginTransmission(PMU_ADDR);
  Wire.write(0x49);
  Wire.write((uint8_t)0x06);
  Wire.endTransmission();
  Serial.printf("AXP2101 PMIC=1 chipId=0x%02X PWROFF_EN=0x%02X KEYCTRL=0x%02X CFG=0x%02X\n",
                pmuRead(0x03), pmuRead(0x22), pmuRead(0x27), pmuRead(0x10));
}

// 微雪 1.75：AXP2101 状态寄存器 bit5 = VBUS 外部供电。
// Unknown/stale power readings keep the device awake, rather than guessing battery.
void idlePowerPollSupply(bool force = false) {
  const uint32_t now = millis();
  if (!force && idlePowerSupply.sampled &&
      (uint32_t)(now - idlePowerSupply.checkedAt) < 500) return;
  const bool wasBattery = idlePowerSupplyAllowsOff(&idlePowerSupply, now);
  // If read fails or pmu is not OK, status is -1 (unknown) so we stay awake safely.
  int status = -1;
  int st1 = pmuOK ? pmuRead(0x00) : -1;
  if (st1 >= 0) {
    status = (st1 & (1 << 5)) ? 0x20 : 0x00; // Bit 5 represents VBUS/external power
  }
  idlePowerSupplyUpdate(&idlePowerSupply, now, status);
  // Unplugging / recovering a valid battery-only reading starts a full interval.
  if (!wasBattery && idlePowerSupplyAllowsOff(&idlePowerSupply, now))
    idlePowerOffReset(&idlePowerOffTimer, now);
}

// 电池图标与内嵌电量：主体 52x24，右侧凸头 4x10，电量数字 setTextSize(2) 居中嵌在电池内部（更清晰饱满）
void drawBattery(int x0, int y0, bool backing = false) {
  if (batPct < 0) return;                                  // 没接电池不画
  const int BW = 52, BH = 24, capW = 4, capH = 10;
  const int totalW = BW + capW;

  if (backing) {                                           // 小地图上垫一块黑底，贴合电池主体与凸头，右侧不超限
    gfx->fillRoundRect(x0 - 2, y0 - 2, BW + 4, BH + 4, 5, C_BLACK);
    gfx->fillRoundRect(x0 + BW, y0 + (BH - capH) / 2 - 1, capW + 1, capH + 2, 2, C_BLACK);
  }

  // 罪恶都市柔和绿色系：正常电量使用罪恶都市公园绿 0x760D，充电使用青绿水面色 0x4E3B，低电量柔和暖橙 0xFD80，告别刺眼强光
  const uint16_t C_VICE_PARK_GREEN = 0x760D;
  const uint16_t C_VICE_WATER_AQUA = 0x4E3B;
  uint16_t c = batChg ? C_VICE_WATER_AQUA : batPct > 50 ? C_VICE_PARK_GREEN : batPct >= 20 ? 0xFD80 : 0xF9C6;
  if (!batChg && batPct < 10 && (millis() / 600) % 2) c = 0x4208;   // 快没电：闪烁

  // 1. 电池主体外框与正极凸头
  gfx->drawRoundRect(x0, y0, BW, BH, 4, c);
  gfx->drawRoundRect(x0 + 1, y0 + 1, BW - 2, BH - 2, 3, c);
  gfx->fillRoundRect(x0 + BW, y0 + (BH - capH) / 2, capW + 1, capH, 2, c);

  // 2. 内部底色（纯黑）
  gfx->fillRect(x0 + 2, y0 + 2, BW - 4, BH - 4, C_BLACK);

  // 3. 电量条填充
  int innerW = BW - 4; // 48
  int innerH = BH - 4; // 20
  int fw = innerW * constrain(batPct, 0, 100) / 100;
  if (fw > 0) {
    gfx->fillRect(x0 + 2, y0 + 2, fw, innerH, c);
  }

  // 4. 内嵌电量文字及充电标识（极简扁平抗锯齿字体）
  String pctStr = String(constrain(batPct, 0, 100));
  int fillEdge = x0 + 2 + fw;
  const SmoothFont &bf = SF16;
  int textW = smoothMeasureWidth(bf, pctStr.c_str(), false);
  int midY = y0 + BH / 2;

  auto drawBatDigits = [&](int startX) {
    int penX = startX;
    for (int i = 0; i < (int)pctStr.length(); i++) {
      char chStr[2] = {pctStr[i], '\0'};
      int cw = smoothMeasureWidth(bf, chStr, false);
      bool inFill = (penX + cw / 2 <= fillEdge);
      if (!inFill && penX < fillEdge + 6) {
        smoothDrawTextOutlined(bf, chStr, penX, midY, C_WHITE, C_BLACK, 0, 1, 1);
      } else {
        smoothDrawText(bf, chStr, penX, midY, inFill ? C_BLACK : C_WHITE, 0, 1, false);
      }
      penX += cw;
    }
  };

  if (batChg) {
    // 充电中：小闪电图标 + 数字
    int totalContentW = 9 + textW;
    int startX = x0 + 2 + (innerW - totalContentW) / 2;
    int boltX = startX + 3;
    int boltY = y0 + BH / 2;

    gfx->fillTriangle(boltX + 1, boltY - 6, boltX - 4, boltY, boltX, boltY, C_BLACK);
    gfx->fillTriangle(boltX - 1, boltY + 6, boltX + 4, boltY, boltX, boltY, C_BLACK);
    gfx->drawLine(boltX - 1, boltY - 3, boltX - 2, boltY + 3, C_WHITE);

    drawBatDigits(startX + 10);
  } else {
    // 未充电：电量数字完全居中
    int tx = x0 + 2 + (innerW - textW) / 2;
    drawBatDigits(tx);
  }
}

void drawStatus() {
  // 无地图导航界面已移除顶部电量图标，留出空间放大显示时速
}

// ===== 待机自适应动态调频（DFS 节能控制）=====
extern bool callOn;
extern bool pairOn;
extern volatile bool pairReq;
extern bool fxOn;
extern bool mapZoomActive;
extern unsigned long lastRxMs;
static uint32_t lastHighPerfRequiredAt = 0;

void updateCpuPerformance(bool inNavState, bool cruiseState, bool touchActive, bool slidingActive, int curPage) {
  const uint32_t now = millis();
  
  // 必须保持 240MHz 全性能的场景：
  // 1. 正在导航或巡航中 (inNav || cruiseOn)
  // 2. 正在小地图缩放操作 (mapZoomActive)
  // 3. 用户正在交互（触控中、滑动切页中、拖拽中）
  // 4. 来电通知、配对画面、到达特效进行中
  // 5. 处于倾角仪界面 (page == 3，需要高频陀螺仪与物理计算)
  // 6. 最近 2.5 秒内收到过新的 BLE 数据包
  bool needHighPerf = inNavState || cruiseState || touchActive || slidingActive ||
                      callOn || pairOn || pairReq || fxOn || (curPage == 3) ||
                      mapZoomActive;

  if (!needHighPerf && (uint32_t)(now - lastRxMs) < 2500) {
    needHighPerf = true;
  }

  if (needHighPerf) {
    lastHighPerfRequiredAt = now;
    if (getCpuFrequencyMhz() < 240) {
      setCpuFrequencyMhz(240);
    }
  } else {
    // 待机状态：无操作超过 2 秒，降频至 80MHz 节能运行（CPU 功耗直降 65%）
    if ((uint32_t)(now - lastHighPerfRequiredAt) >= 2000) {
      if (getCpuFrequencyMhz() > 80) {
        setCpuFrequencyMhz(80);
      }
    }
  }
}


