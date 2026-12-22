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

// 径向粗线（圆头）：刻度 / 指针共用
static void kingRadial(float angDeg, float r1, float r2, float w, uint16_t c) {
  float a = angDeg * PI / 180.0f;
  float ca = cosf(a), sa = sinf(a);
  float x1 = CX + ca * r1, y1 = CX + sa * r1;
  float x2 = CX + ca * r2, y2 = CX + sa * r2;
  float dx = x2 - x1, dy = y2 - y1;
  float len = sqrtf(dx * dx + dy * dy);
  if (len < 1) return;
  float px = -dy / len * w * 0.5f, py = dx / len * w * 0.5f;
  gfx->fillTriangle((int)(x1 + px), (int)(y1 + py), (int)(x1 - px), (int)(y1 - py),
                    (int)(x2 + px), (int)(y2 + py), c);
  gfx->fillTriangle((int)(x1 - px), (int)(y1 - py), (int)(x2 + px), (int)(y2 + py),
                    (int)(x2 - px), (int)(y2 - py), c);
  gfx->fillCircle((int)(x1 + 0.5f), (int)(y1 + 0.5f), (int)(w * 0.5f), c);
  gfx->fillCircle((int)(x2 + 0.5f), (int)(y2 + 0.5f), (int)(w * 0.5f), c);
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
  for (int v = 0; v <= 200; v += 10) {
    bool major = (v % 40) == 0;
    kingRadial(kingAngle(v), 213.0f - (major ? 22.0f : 12.0f), 213.0f,
               major ? 5.0f : 2.5f, kingTickColor(v, major));
  }
  // 刻度数字
  for (int v = 0; v <= 200; v += 40) {
    float a = kingAngle(v) * PI / 180.0f;
    int nx = (int)lroundf(CX + cosf(a) * 170.0f);
    int ny = (int)lroundf(CX + sinf(a) * 170.0f) - 18;
    uint16_t c = (v == 0) ? KING_GRAY_DARK : kingTickColor(v, true);
    printCentered(String(v), nx, ny, 4, c);
  }

  // 指针（圆头粗针，尖不进表情区）：无数据时不画，绝不伪造速度
  if (sp >= 0) kingRadial(kingAngle(sp), 148.0f, 208.0f, 13.0f, KING_ORANGE);

  // 中央驾驶员表情（230x230，中心上移）
  uint16_t *drv = kingDrvGet(kingStateFor(sp));
  if (drv) {
    uint16_t *fb = gfx->getFramebuffer();
    if (fb) {
      const int x0 = CX - KING_DRV_W / 2, y0 = CX - 115;
      for (int y = 0; y < KING_DRV_H; y++)
        memcpy(fb + (size_t)(y0 + y) * LCD_WIDTH + x0, drv + (size_t)y * KING_DRV_W, KING_DRV_W * 2);
    }
  }

  // 底部读数圆：速度数字 + km/h
  gfx->fillCircle(CX, 402, 56, 0xFFFF);
  gfx->drawCircle(CX, 402, 55, KING_RING_GRAY);
  gfx->drawCircle(CX, 402, 56, KING_RING_GRAY);
  if (sp >= 0) printCentered(String(sp), CX, 364, 4, KING_TEXT_DARK);
  else printCentered("--", CX, 364, 4, KING_GRAY_MID);
  printCentered("km/h", CX, 410, 2, KING_NUM_GRAY);
  if (sp < 0) printCentered("NO DATA", CX, 26, 2, KING_GRAY_MID);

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
