#pragma once
#include <Arduino.h>
#include <miniz.h>
#include "KingDriverArt.h"

// 公路之王速度表页（源自 Pan-wh/esp32-car-dashboard 驾驶员表盘设计）：
// 外圈 0-200km/h 刻度环 + 圆头指针 + 中央驾驶员三态表情 + 底部数字读数。
// 数据源：手机 BLE 下发的 speedKmh（GlobalConfig.h），无数据时显示 "--" 绝不伪造速度。
// 表情阈值与原仓库一致：>120 超速(shout)，>90 激烈(frown)，其余平静(calm)。

#define KING_RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define KING_GRAY_DARK  KING_RGB(58, 58, 64)     // 数字/大刻度（低速区）
#define KING_GRAY_MID   KING_RGB(74, 74, 80)     // 小刻度（低速区）
#define KING_ORANGE     KING_RGB(255, 149, 0)    // 80-130 区间 / 指针
#define KING_RED        KING_RGB(255, 59, 48)    // 130 以上区间
#define KING_NUM_GRAY   KING_RGB(120, 120, 126)  // km/h 标签
#define KING_RING_GRAY  KING_RGB(210, 210, 214)  // 底部读数圆描边
#define KING_TEXT_DARK  KING_RGB(26, 26, 30)     // 速度数字

static uint16_t *kingDrvCache[3] = { nullptr, nullptr, nullptr };
static const uint8_t *const KING_DRV_Z[3] = { KING_DRV_CALM_ZDATA, KING_DRV_FROWN_ZDATA, KING_DRV_SHOUT_ZDATA };
static const size_t KING_DRV_ZSIZE[3] = { KING_DRV_CALM_ZLEN, KING_DRV_FROWN_ZLEN, KING_DRV_SHOUT_ZLEN };

// 页面重画标记（GlobalConfig 风格：主循环/换页共用）
bool kingDirty = true;
// 上次画出的速度与表情状态（用于变化检测）
static int kingShownSpeed = -999;
static int kingShownState = -1;

// 解压指定表情到 PSRAM（首次绘制时调用一次，之后常驻）
static uint16_t *kingDrvGet(int st) {
  if (st < 0 || st > 2) return nullptr;
  if (kingDrvCache[st]) return kingDrvCache[st];
  uint16_t *p = (uint16_t *)heap_caps_malloc(KING_DRV_RAW_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) return nullptr;
  tinfl_decompressor *inf = (tinfl_decompressor *)malloc(sizeof(tinfl_decompressor));
  bool ok = false;
  if (inf) {
    tinfl_init(inf);
    size_t inB = KING_DRV_ZSIZE[st], outB = KING_DRV_RAW_BYTES;
    tinfl_status res = tinfl_decompress(inf, KING_DRV_Z[st], &inB,
        (uint8_t *)p, (uint8_t *)p, &outB,
        TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    free(inf);
    ok = (res == TINFL_STATUS_DONE && outB == KING_DRV_RAW_BYTES);
  }
  if (!ok) { heap_caps_free(p); return nullptr; }
  kingDrvCache[st] = p;
  return p;
}

// 表情状态：0=平静 1=激烈 2=超速
static inline int kingStateFor(int sp) {
  if (sp > 120) return 2;
  if (sp > 90) return 1;
  return 0;
}

static inline uint16_t kingTickColor(int v, bool major) {
  if (v < 70) return major ? KING_GRAY_DARK : KING_GRAY_MID;
  if (v < 130) return KING_ORANGE;
  return KING_RED;
}

// RGB565 定点混合：t=0..256
static inline uint16_t kingMix(uint16_t bg, uint16_t fg, uint32_t t) {
  uint32_t inv = 256u - t;
  uint32_t r = (((bg >> 11) & 31u) * inv + ((fg >> 11) & 31u) * t) >> 8;
  uint32_t g = (((bg >> 5) & 63u) * inv + ((fg >> 5) & 63u) * t) >> 8;
  uint32_t b = ((bg & 31u) * inv + ((fg & 31u) * t)) >> 8;
  return (uint16_t)((r << 11) | (g << 5) | b);
}

// 径向圆头粗线（刻度 / 指针共用）：SDF 距离场亚像素覆盖率抗锯齿，替代原先 fillTriangle 拼线（手绘锯齿感）
static void kingRadial(float angDeg, float r1, float r2, float w, uint16_t c) {
  uint16_t *fb = gfx->getFramebuffer();
  if (!fb) return;
  float a = angDeg * PI / 180.0f;
  float ca = cosf(a), sa = sinf(a);
  float x1 = CX + ca * r1, y1 = CX + sa * r1;
  float x2 = CX + ca * r2, y2 = CX + sa * r2;
  float dx = x2 - x1, dy = y2 - y1;
  float len2 = dx * dx + dy * dy;
  if (len2 < 1e-4f) return;
  float half = w * 0.5f;
  int bx0 = max(0, (int)floorf(fminf(x1, x2) - half - 1.0f));
  int bx1 = min(LCD_WIDTH - 1, (int)ceilf(fmaxf(x1, x2) + half + 1.0f));
  int by0 = max(0, (int)floorf(fminf(y1, y2) - half - 1.0f));
  int by1 = min(LCD_HEIGHT - 1, (int)ceilf(fmaxf(y1, y2) + half + 1.0f));
  for (int y = by0; y <= by1; y++) {
    float py = y + 0.5f;
    for (int x = bx0; x <= bx1; x++) {
      float px = x + 0.5f;
      float t = ((px - x1) * dx + (py - y1) * dy) / len2;
      t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
      float ex = px - (x1 + dx * t), ey = py - (y1 + dy * t);
      float cov = half - sqrtf(ex * ex + ey * ey) + 0.5f;   // 覆盖率（圆头端盖由端点到像素距离自然给出）
      if (cov <= 0.0f) continue;
      uint32_t tt = cov >= 1.0f ? 256u : (uint32_t)(cov * 256.0f);
      uint16_t &p = fb[y * LCD_WIDTH + x];
      p = (tt >= 256u) ? c : kingMix(p, c, tt);
    }
  }
}

static inline float kingAngle(int sp) {
  if (sp < 0) sp = 0;
  if (sp > 200) sp = 200;
  return 135.0f + sp * 270.0f / 200.0f;
}

void drawKingSpeed() {
  gfx->fillScreen(0xFFFF);                       // 纯白表盘
  const int sp = speedKmh;

  // 外圈刻度：0-200，每 10 一格，每 40 大刻度；0 在左下、200 在右下、100 在正上方
  // 整体收缩到表圈可视窗口内（有效可视半径约 195px，不足面板 233）
  for (int v = 0; v <= 200; v += 10) {
    bool major = (v % 40) == 0;
    kingRadial(kingAngle(v), 194.0f - (major ? 20.0f : 11.0f), 194.0f,
               major ? 6.0f : 3.5f, kingTickColor(v, major));
  }
  // 指针（圆头粗针，尖不进表情区）：无数据时不画，绝不伪造速度
  // 先画指针再画数字：速度恰好指向数字附近时，数字压在指针上保持可读
  if (sp >= 0) kingRadial(kingAngle(sp), 128.0f, 188.0f, 12.0f, KING_ORANGE);

  // 刻度数字（r=148，与刻度内端 r=174 保持间距，不再重叠/出屏）
  for (int v = 0; v <= 200; v += 40) {
    float a = kingAngle(v) * PI / 180.0f;
    int nx = (int)lroundf(CX + cosf(a) * 148.0f);
    int ny = (int)lroundf(CX + sinf(a) * 148.0f) - 14;
    uint16_t c = (v == 0) ? KING_GRAY_DARK : kingTickColor(v, true);
    printCentered(String(v), nx, ny, 3, c);
  }

  // 中央驾驶员表情（200x200，上缘 y=117，避开 80/120 数字底缘 ~109；下缘 317，避开读数圆顶 343）
  uint16_t *drv = kingDrvGet(kingStateFor(sp));
  if (drv) {
    uint16_t *fb = gfx->getFramebuffer();
    if (fb) {
      const int x0 = CX - KING_DRV_W / 2, y0 = CX - 116;
      for (int y = 0; y < KING_DRV_H; y++)
        memcpy(fb + (size_t)(y0 + y) * LCD_WIDTH + x0, drv + (size_t)y * KING_DRV_W, KING_DRV_W * 2);
    }
  }

  // 底部读数圆：速度数字 + km/h（整体上收，底边不进出图边）
  gfx->fillCircle(CX, 385, 42, 0xFFFF);
  gfx->drawCircle(CX, 385, 41, KING_RING_GRAY);
  gfx->drawCircle(CX, 385, 42, KING_RING_GRAY);
  if (sp >= 0) {
    printCentered(String(sp), CX, 354, 4, KING_TEXT_DARK);
    printCentered("km/h", CX, 392, 2, KING_NUM_GRAY);
  } else {
    printCentered("--", CX, 354, 4, KING_GRAY_MID);
    printCentered("NO DATA", CX, 392, 2, KING_NUM_GRAY);
  }

  kingShownSpeed = sp;
  kingShownState = kingStateFor(sp);
  kingDirty = false;
  needFlush = true;
}

// 每圈调用：速度或表情状态变化时重画（仅在本页且无来电/配对/滑动时）
void kingTick() {
  if (page != 4 || callOn || pairOn || sliding) return;
  if (kingDirty) { drawKingSpeed(); return; }
  const int sp = speedKmh;
  if (sp != kingShownSpeed || kingStateFor(sp) != kingShownState) {
    static unsigned long lastKingDraw = 0;
    if (millis() - lastKingDraw >= 100) {
      lastKingDraw = millis();
      drawKingSpeed();
    }
  }
}
