#pragma once
#include <Arduino.h>
#include <math.h>
#include "MarauderAssets.h"

// ============================================================================
// 哈利波特「活点地图 (Marauder's Map)」视觉引擎与动态魔法脚印系统
// 设计灵感与核心机制对齐 docs/The-Marauders-Map：
// 1. 真实羊皮纸照片纹理 (128x128 无缝平铺) + 正片叠底 (multiply) 融合地图墨水
// 2. 4 帧踩踏展开脚印动画 (脚跟->脚掌) + multiply 渗纸 + 云雾消散 + 静止保留末两枚脚印
// 3. 进入主题时从空白羊皮纸如魔雾散开般显现 (900ms)
// 4. 夜间「魔杖发光 (Lumos)」径向照明：照亮地图中心，边缘平滑沉入暗褐
// ============================================================================

namespace MarauderMap {

// ---- 调色板常量 (RGB565) ----
static constexpr uint16_t C_PARCHMENT   = 0xCC2C; // 真实羊皮纸代表中调
static constexpr uint16_t C_PARCH_LIGHT = 0xDEEE; // 亮羊皮纸
static constexpr uint16_t C_SHADOW      = 0x9B67; // 纸张阴影/旧边
static constexpr uint16_t C_INK_DARK    = 0x3922; // #382416 深邃焦茶褐墨水
static constexpr uint16_t C_INK_MID     = 0x6A65; // #6E4E2E 棕褐墨水
static constexpr uint16_t C_INK_LIGHT   = 0xAC4A; // #A88856 浅褐陈旧墨痕
static constexpr uint16_t C_ACCENT      = 0x7964; // #7A2E22 古典暗红蜡封/导航路线
static constexpr uint16_t C_GOLD        = 0xB467; // #B48C3C 暖金魔法强调
static constexpr uint16_t C_WATER_BASE  = 0xB46A; // 水浸染湿羊皮纸茶褐底色
static constexpr uint16_t C_PARK_BASE   = 0xD5AA; // 纯暖麦褐纸色（无绿）
static constexpr uint16_t C_ROAD_FILL   = 0xDEEE; // 矢量回退亮羊皮纸路芯
static constexpr uint16_t C_BLDG_FILL   = 0xCE0C; // 建筑平面图基准
static constexpr uint16_t C_HALO_DAY    = 0xEEB3; // 日间文字暖米黄描边

// ---- 夜间「魔杖发光」专属配色 ----
static constexpr uint16_t C_NIGHT_CENTER = 0xBD4B; // 魔杖照明中心暖羊皮纸基准
static constexpr uint16_t C_NIGHT_EDGE   = 0x1061; // 魔杖光圈外缘深邃暗褐
static constexpr uint16_t C_NIGHT_HALO   = 0x20C1; // 夜间文字深褐描边
static constexpr uint16_t C_NIGHT_TEXT   = 0xE651; // 夜间羊皮纸暖亮字
static constexpr uint16_t C_NIGHT_ACCENT = 0xA9E4; // 夜间提亮暗红路线
static constexpr uint16_t C_NIGHT_GLOW   = 0xEE72; // 魔杖中心暖微光

// ---- 1. 真实羊皮纸内部 SRAM 纹理 (64x64 = 8KB) + 脚印 SRAM (1.15KB) + 径向光照查表 ----
// 驻留内部高速 SRAM，彻底消除每帧 17 万像素的 PSRAM/Flash 随机读 Cache 抖动！
static uint16_t paperSram[64 * 64];
static uint8_t cloudSram[64 * 64];
static uint8_t footSram[2][4][24][6];
static uint8_t wandLightLut[256];          // 夜间魔杖径向衰减系数 (0..255)
static uint8_t dayVignetteLut[256];        // 日间边缘旧纸阴影系数 (0..255)
static bool texReady = false;

static inline uint32_t hash2d(int x, int y) {
  uint32_t h = (uint32_t)(x * 374761393 + y * 668265263);
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}

static void init() {
  if (texReady) return;
  // 从 128x128 真实羊皮纸降采样 2x2 到 64x64 高速 SRAM
  for (int y = 0; y < 64; y++) {
    int sy = y << 1;
    for (int x = 0; x < 64; x++) {
      int sx = x << 1;
      uint8_t idx = pgm_read_byte(&MARAUDER_PARCHMENT_IDX[(sy << 7) | sx]);
      paperSram[(y << 6) | x] = pgm_read_word(&MARAUDER_PARCHMENT_PAL[idx]);
      cloudSram[(y << 6) | x] = pgm_read_byte(&MARAUDER_CLOUD_TEX[(y << 6) | x]);
    }
  }
  // 拷贝 4 帧脚印掩模到 SRAM
  for (int lr = 0; lr < 2; lr++) {
    for (int fr = 0; fr < 4; fr++) {
      for (int r = 0; r < 24; r++) {
        for (int c = 0; c < 6; c++) {
          footSram[lr][fr][r][c] = pgm_read_byte(&MARAUDER_FOOT_FRAMES[lr][fr][r][c]);
        }
      }
    }
  }

  for (int i = 0; i < 256; i++) {
    float r = sqrtf((float)(i << 8));
    // 夜间魔杖发光：中心 68px 内明亮(255)，68..228px 平滑三次方衰减至 36
    if (r <= 68.0f) {
      wandLightLut[i] = 255;
    } else if (r >= 228.0f) {
      wandLightLut[i] = 36;
    } else {
      float t = (r - 68.0f) / (228.0f - 68.0f);
      float s = t * t * (3.0f - 2.0f * t);
      wandLightLut[i] = (uint8_t)lroundf(255.0f - s * (255.0f - 36.0f));
    }

    // 日间旧纸边缘：165px 内保持原色(255)，165..233px 平滑向纸张阴影过渡至 196
    if (r <= 165.0f) {
      dayVignetteLut[i] = 255;
    } else if (r >= 233.0f) {
      dayVignetteLut[i] = 196;
    } else {
      float t = (r - 165.0f) / (233.0f - 165.0f);
      dayVignetteLut[i] = (uint8_t)lroundf(255.0f - t * t * (255.0f - 196.0f));
    }
  }
  texReady = true;
}

// 查取真实无缝羊皮纸像素（内部 SRAM 零延迟读取）
static inline uint16_t samplePaper(int32_t wu, int32_t wv) {
  return paperSram[(((wv >> 1) & 63) << 6) | ((wu >> 1) & 63)];
}

// 查取云雾值 (0..255，内部 SRAM 零延迟读取)
static inline uint8_t sampleCloud(int32_t wu, int32_t wv) {
  return cloudSram[((wv & 63) << 6) | (wu & 63)];
}

// 核心正片叠底 (multiply)：将真实羊皮纸 RGB565 与灰度系数 g (0..256) 相乘
// g=256 保持 100% 原始羊皮纸亮色；g=130 呈现浓郁的焦茶褐渗墨线
static inline uint16_t multiply565(uint16_t paper, uint32_t g) {
  if (g >= 255u) return paper;
  uint32_t r  = (((paper >> 11) & 31u) * g) >> 8;
  uint32_t gr = (((paper >> 5) & 63u) * g) >> 8;
  uint32_t b  = ((paper & 31u) * g) >> 8;
  return (uint16_t)((r << 11) | (gr << 5) | b);
}

// 快速 RGB565 安全混合 (t: 0..255, 0=a, 255=b) —— 无减法下溢串色
static inline uint16_t mix565(uint16_t a, uint16_t b, uint32_t t) {
  if (t == 0) return a;
  if (t >= 255) return b;
  uint32_t t5 = (t + 4) >> 3;
  uint32_t sa = ((uint32_t)a | ((uint32_t)a << 16)) & 0x07E0F81Fu;
  uint32_t sb = ((uint32_t)b | ((uint32_t)b << 16)) & 0x07E0F81Fu;
  uint32_t m  = ((sa * (32u - t5) + sb * t5) >> 5) & 0x07E0F81Fu;
  return (uint16_t)(m | (m >> 16));
}

// 单像素夜间魔杖光罩 / 日间旧纸压暗
static inline uint16_t applyLightAtPixel(uint16_t col, int px, int py, int lightCx, int lightCy, bool night, uint8_t breath) {
  int dx = px - lightCx, dy = py - lightCy;
  int idx = (dx * dx + dy * dy) >> 8;
  if (!night) {
    // 日间模式屏幕中心 r < 165px (idx < 106) 零查表直接返回
    if (idx < 106) return col;
    if (idx > 255) idx = 255;
    uint8_t k = dayVignetteLut[idx];
    return (k >= 254) ? col : mix565(C_SHADOW, col, k);
  }
  if (idx > 255) idx = 255;
  int k = (int)wandLightLut[idx];
  if (idx < 12) {
    int glow = ((12 - idx) * breath) >> 4;
    col = mix565(col, C_NIGHT_GLOW, (uint32_t)glow);
  }
  return mix565(C_NIGHT_EDGE, col, (uint32_t)k);
}

// ---- 2. 云雾魔法显现转场 & 墨水路线显现状态 ----
static unsigned long themeEnterAt = 0;
static bool pendingReveal = false;
static unsigned long routeRevealAt = 0;
static constexpr uint32_t THEME_OPEN_MS   = 1500;
static constexpr uint32_t ROUTE_REVEAL_MS = 1400;

static inline void onEnterTheme(uint32_t nowMs) {
  (void)nowMs;
  pendingReveal = true;
  themeEnterAt = 0;
}

static inline void beginRevealIfPending(uint32_t nowMs) {
  if (pendingReveal) {
    pendingReveal = false;
    themeEnterAt = nowMs ? nowMs : 1;
  }
}

static inline void triggerRouteReveal(uint32_t nowMs) {
  routeRevealAt = nowMs;
}

static inline float routeRevealFrac(uint32_t nowMs) {
  if (!routeRevealAt) return 1.0f;
  uint32_t el = nowMs - routeRevealAt;
  if (el >= ROUTE_REVEAL_MS) return 1.0f;
  float t = (float)el / (float)ROUTE_REVEAL_MS;
  return 1.0f - (1.0f - t) * (1.0f - t);
}

// ---- 3. 4 帧踩踏脚印引擎 + 云雾消散 + 静止保留最后两枚 ----
static constexpr int MAX_PRINTS = 20;
static constexpr uint32_t PRINT_FRAME_MS = 110;  // 0..440ms 依次播放 4 帧踩踏动画
static constexpr uint32_t PRINT_HOLD_MS  = 2400;
static constexpr uint32_t PRINT_LIFE_MS  = 5600;

struct Footprint {
  float wx, wy;
  float hdgRad;
  uint32_t birthMs;
  uint8_t isLeft;
  bool pinned;  // 静止时保留最后两枚脚印 (.footprint.last)
  bool active;
};

static Footprint prints[MAX_PRINTS];
static int printHead = 0;
static bool fpInited = false;
static int fpLastFrame = -1;
static float fpLastX = 0.0f, fpLastY = 0.0f;
static float fpAccumDist = 0.0f;
static float fpSmoothedHdg = 0.0f;
static uint8_t fpNextLeft = 1;
static uint32_t lastMoveMs = 0;

static inline void resetFootprints() {
  for (int i = 0; i < MAX_PRINTS; i++) {
    prints[i].active = false;
    prints[i].pinned = false;
  }
  fpAccumDist = 0.0f;
  fpInited = false;
  lastMoveMs = 0;
}

static inline float wrapRad(float a) {
  while (a > (float)M_PI) a -= 2.0f * (float)M_PI;
  while (a < -(float)M_PI) a += 2.0f * (float)M_PI;
  return a;
}

static void updateFootprints(float cx, float cy, float viewHdgDeg, float posKmh,
                             float sc, int posFrame, bool gpsWeak,
                             uint32_t nowMs, uint32_t posAt) {
  // 清理非 pinned 的过期脚印
  for (int i = 0; i < MAX_PRINTS; i++) {
    if (prints[i].active && !prints[i].pinned && (nowMs - prints[i].birthMs) >= PRINT_LIFE_MS) {
      prints[i].active = false;
    }
  }

  if (posAt == 0) return;

  if (!fpInited || posFrame != fpLastFrame) {
    if (posFrame != fpLastFrame) resetFootprints();
    fpLastFrame = posFrame;
    fpLastX = cx;
    fpLastY = cy;
    fpSmoothedHdg = viewHdgDeg * (float)M_PI / 180.0f;
    fpAccumDist = 0.0f;
    fpInited = true;
    return;
  }

  float dx = cx - fpLastX;
  float dy = cy - fpLastY;
  float step = sqrtf(dx * dx + dy * dy);
  fpLastX = cx;
  fpLastY = cy;

  if (step > 150.0f) {
    resetFootprints();
    fpLastFrame = posFrame;
    fpLastX = cx;
    fpLastY = cy;
    fpSmoothedHdg = viewHdgDeg * (float)M_PI / 180.0f;
    fpInited = true;
    return;
  }

  bool stationary = (posKmh < 1.5f || (nowMs - posAt) > 3000);
  if (stationary) {
    // 静止时保留最近落下的 2 枚脚印（复刻 .footprint.last），其余正常淡出
    if (lastMoveMs && (nowMs - lastMoveMs) >= 600) {
      for (int k = 1; k <= 2; k++) {
        int idx = (printHead - k + MAX_PRINTS) % MAX_PRINTS;
        if (prints[idx].active) prints[idx].pinned = true;
      }
    }
    return;
  }

  // 重新开始移动：解除之前 pinned 的脚印，刷新它们的 birthMs 让其自然淡出
  for (int i = 0; i < MAX_PRINTS; i++) {
    if (prints[i].active && prints[i].pinned) {
      prints[i].pinned = false;
      prints[i].birthMs = (nowMs > PRINT_HOLD_MS) ? (nowMs - PRINT_HOLD_MS) : 0;
    }
  }
  if (step > 0.05f) lastMoveMs = nowMs;

  float effSc = sc < 0.12f ? 0.12f : sc;
  float strideM = 17.5f / effSc;
  if (posKmh > 35.0f) strideM *= 1.15f;
  if (strideM < 1.8f) strideM = 1.8f;
  if (strideM > 38.0f) strideM = 38.0f;

  fpAccumDist += step;
  if (fpAccumDist < strideM) return;

  float targetHdg = viewHdgDeg * (float)M_PI / 180.0f;
  float gain = gpsWeak ? 0.22f : 0.48f;
  if (step > 0.25f) {
    float moveHdg = atan2f(dx, dy);
    float diff = wrapRad(moveHdg - fpSmoothedHdg);
    fpSmoothedHdg = wrapRad(fpSmoothedHdg + diff * gain);
  } else {
    float diff = wrapRad(targetHdg - fpSmoothedHdg);
    fpSmoothedHdg = wrapRad(fpSmoothedHdg + diff * (gain * 0.5f));
  }

  int spawned = 0;
  float latDistM = 4.2f / effSc;
  if (latDistM < 0.55f) latDistM = 0.55f;
  if (latDistM > 8.5f) latDistM = 8.5f;

  while (fpAccumDist >= strideM && spawned < 2) {
    fpAccumDist -= strideM;
    float side = fpNextLeft ? -latDistM : latDistM;
    float fx = cx + cosf(fpSmoothedHdg) * side;
    float fy = cy - sinf(fpSmoothedHdg) * side;

    Footprint &fp = prints[printHead];
    fp.wx = fx;
    fp.wy = fy;
    fp.hdgRad = fpSmoothedHdg;
    fp.birthMs = nowMs;
    fp.isLeft = fpNextLeft;
    fp.pinned = false;
    fp.active = true;

    printHead = (printHead + 1) % MAX_PRINTS;
    fpNextLeft ^= 1;
    spawned++;
  }
  if (fpAccumDist >= strideM) fpAccumDist = fmodf(fpAccumDist, strideM);
}

static inline bool hasActiveFootprints() {
  for (int i = 0; i < MAX_PRINTS; i++) {
    if (prints[i].active && !prints[i].pinned) return true;
  }
  return false;
}

// 读取 12x24 脚印帧某像素的 4-bit Alpha (内部 SRAM 零 Flash 读取)
static inline uint8_t readFootMask(int lr, int frameIdx, int ix, int iy) {
  uint8_t b = footSram[lr][frameIdx][iy][ix >> 1];
  return (ix & 1) ? (b & 0x0F) : (b >> 4);
}

// 将单个旋转脚印以 multiply 渗纸融合（支持 4 帧踩踏 + 云雾消散 + Q16 定点增量）
static void stampFootprintFb(uint16_t *fb, int W, int H, float sx, float sy,
                             float relAngleRad, bool isLeft, int frameIdx,
                             uint8_t opacity255, uint8_t cloudFade, float scalePx,
                             bool night, int lightCx, int lightCy) {
  if (opacity255 < 6 || scalePx < 0.35f) return;
  if (frameIdx < 0) frameIdx = 0; else if (frameIdx > 3) frameIdx = 3;

  float halfW = 6.0f * scalePx;
  float halfH = 12.0f * scalePx;
  int rad = (int)ceilf(sqrtf(halfW * halfW + halfH * halfH)) + 1;
  int x0 = (int)floorf(sx) - rad, x1 = (int)ceilf(sx) + rad;
  int y0 = (int)floorf(sy) - rad, y1 = (int)ceilf(sy) + rad;
  if (x1 < 0 || x0 >= W || y1 < 0 || y0 >= H) return;
  if (x0 < 0) x0 = 0; if (x1 >= W) x1 = W - 1;
  if (y0 < 0) y0 = 0; if (y1 >= H) y1 = H - 1;

  float cs = cosf(relAngleRad), sn = sinf(relAngleRad);
  float invSc = 1.0f / scalePx;
  int32_t dLxdX = (int32_t)lroundf(cs * invSc * 65536.0f);
  int32_t dLydX = (int32_t)lroundf(-sn * invSc * 65536.0f);
  int32_t dLxdY = (int32_t)lroundf(sn * invSc * 65536.0f);
  int32_t dLydY = (int32_t)lroundf(cs * invSc * 65536.0f);

  float rx0 = (x0 + 0.5f) - sx;
  float ry0 = (y0 + 0.5f) - sy;
  int32_t rowLx = (int32_t)lroundf(((rx0 * cs + ry0 * sn) * invSc + 6.0f) * 65536.0f);
  int32_t rowLy = (int32_t)lroundf(((-rx0 * sn + ry0 * cs) * invSc + 12.0f) * 65536.0f);

  const int lr = isLeft ? 0 : 1;
  const int R2_LIM = 228 * 228;
  const int C = W / 2;

  for (int py = y0; py <= y1; py++, rowLx += dLxdY, rowLy += dLydY) {
    int dyc = py - C;
    uint16_t *row = fb + py * W;
    int32_t lx = rowLx, ly = rowLy;
    for (int px = x0; px <= x1; px++, lx += dLxdX, ly += dLydX) {
      int dxc = px - C;
      if (dxc * dxc + dyc * dyc > R2_LIM) continue;
      int ix = lx >> 16, iy = ly >> 16;
      if ((unsigned)ix >= 12u || (unsigned)iy >= 24u) continue;
      uint8_t mask = readFootMask(lr, frameIdx, ix, iy);
      if (!mask) continue;

      uint32_t a = ((uint32_t)mask * (uint32_t)opacity255) / 15u;
      if (cloudFade > 0) {
        // 淡出时叠加云雾门限消散（内部 SRAM 零 Flash 读取）
        uint8_t cv = cloudSram[((iy & 63) << 6) | ((ix + (lr * 23)) & 63)];
        int rem = (int)a - ((int)cloudFade * (255 - (int)cv >> 1)) / 180;
        if (rem <= 4) continue;
        a = (uint32_t)rem;
      }
      if (night) {
        int ldx = px - lightCx, ldy = py - lightCy;
        int lidx = (ldx * ldx + ldy * ldy) >> 8;
        if (lidx > 255) lidx = 255;
        a = (a * wandLightLut[lidx]) >> 8;
      }
      if (a > 4) {
        // 正片叠底渗纸融合：让羊皮纸纤维从脚印墨水里自然透出
        uint16_t target = night ? mix565(row[px], C_NIGHT_TEXT, 185) : multiply565(row[px], 56);
        row[px] = mix565(row[px], target, a);
      }
    }
  }
}

template<class ProjectFn>
static void drawFootprintsProjected(uint16_t *fb, int W, int H, float viewHdgDeg,
                                    float mapPy, bool night, uint32_t nowMs, ProjectFn project) {
  if (!fb) return;
  float viewHdgRad = viewHdgDeg * (float)M_PI / 180.0f;
  int lightCx = W / 2, lightCy = (int)lroundf(mapPy);

  for (int i = 0; i < MAX_PRINTS; i++) {
    const Footprint &fp = prints[i];
    if (!fp.active) continue;
    uint32_t age = nowMs - fp.birthMs;
    if (!fp.pinned && age >= PRINT_LIFE_MS) continue;

    // 4 帧踩踏序列 (0:脚跟轻触 -> 1:脚跟踩实 -> 2:前掌滚落 -> 3:完整鞋底)
    int frameIdx = fp.pinned ? 3 : (int)(age / PRINT_FRAME_MS);
    if (frameIdx > 3) frameIdx = 3;

    uint8_t opacity = 192; // 复刻参考图 opacity: 0.72 柔和墨水渗纸
    uint8_t cloudFade = 0;
    if (!fp.pinned && age > PRINT_HOLD_MS) {
      float t = (float)(age - PRINT_HOLD_MS) / (float)(PRINT_LIFE_MS - PRINT_HOLD_MS);
      opacity = (uint8_t)lroundf((1.0f - t) * 192.0f);
      cloudFade = (uint8_t)lroundf(t * 220.0f);
    }

    float sx = 0.0f, sy = 0.0f, scaleMul = 1.0f;
    if (!project(fp.wx, fp.wy, sx, sy, scaleMul)) continue;
    if (sx < -28 || sx > W + 28 || sy < -28 || sy > H + 28) continue;

    float relAngle = wrapRad(fp.hdgRad - viewHdgRad);
    stampFootprintFb(fb, W, H, sx, sy, relAngle, fp.isLeft != 0, frameIdx,
                     opacity, cloudFade, 1.02f * scaleMul, night, lightCx, lightCy);
  }
}

// 行进中仅保留极小克制的暗红菱形方向标；静止且无活跃脚印时显示驻足双脚
static void drawCurrentWalker(uint16_t *fb, int W, int H, float cx, float cy, bool night, uint32_t nowMs) {
  if (!fb) return;
  bool anyVisible = false;
  for (int i = 0; i < MAX_PRINTS; i++) {
    if (prints[i].active) { anyVisible = true; break; }
  }
  bool moving = lastMoveMs && ((nowMs - lastMoveMs) < 1500);
  if (!moving && !anyVisible) {
    int lightCx = (int)lroundf(cx), lightCy = (int)lroundf(cy);
    stampFootprintFb(fb, W, H, cx - 6.0f, cy - 2.0f, -0.08f, true,  3, 185, 0, 1.0f, night, lightCx, lightCy);
    stampFootprintFb(fb, W, H, cx + 6.0f, cy + 3.0f,  0.08f, false, 3, 185, 0, 1.0f, night, lightCx, lightCy);
  }

  uint16_t pinCol = night ? C_NIGHT_ACCENT : C_ACCENT;
  uint16_t rimCol = night ? C_NIGHT_GLOW : C_HALO_DAY;
  int px = (int)lroundf(cx), py = (int)lroundf(cy);
  for (int dy = -5; dy <= 5; dy++) {
    int hw = 5 - abs(dy);
    int y = py + dy;
    if ((unsigned)y >= (unsigned)H) continue;
    for (int dx = -hw; dx <= hw; dx++) {
      int x = px + dx;
      if ((unsigned)x >= (unsigned)W) continue;
      bool edge = (abs(dx) == hw || abs(dy) == 5);
      fb[y * W + x] = edge ? rimCol : pinCol;
    }
  }
}

// ---- 4. 古典印章、手绘罗盘与云雾显现转场 ----
template<class Graphics>
static void drawDestSeal(Graphics *g, float px, float py, bool outside, float hdgToDest, bool night) {
  uint16_t waxCol  = night ? C_NIGHT_ACCENT : C_ACCENT;
  uint16_t ringCol = night ? C_NIGHT_GLOW   : C_INK_DARK;
  uint16_t goldCol = night ? 0xE670         : C_GOLD;
  int ix = (int)lroundf(px), iy = (int)lroundf(py);
  if (outside) {
    g->fillCircle(ix, iy, 10, ringCol);
    g->fillCircle(ix, iy, 8, waxCol);
    g->drawCircle(ix, iy, 5, goldCol);
    float ax = px + cosf(hdgToDest) * 14.0f;
    float ay = py + sinf(hdgToDest) * 14.0f;
    float bx = px + cosf(hdgToDest + 0.55f) * 8.0f;
    float by = py + sinf(hdgToDest + 0.55f) * 8.0f;
    float cx2 = px + cosf(hdgToDest - 0.55f) * 8.0f;
    float cy2 = py + sinf(hdgToDest - 0.55f) * 8.0f;
    g->fillTriangle((int)ax, (int)ay, (int)bx, (int)by, (int)cx2, (int)cy2, waxCol);
  } else {
    g->fillCircle(ix, iy, 13, ringCol);
    g->fillCircle(ix, iy, 11, waxCol);
    g->drawCircle(ix, iy, 8, goldCol);
    g->drawLine(ix - 5, iy, ix + 5, iy, goldCol);
    g->drawLine(ix, iy - 5, ix, iy + 5, goldCol);
    g->fillCircle(ix, iy, 2, ringCol);
  }
}

template<class Graphics>
static void drawCompassNorth(Graphics *g, int cxScreen, float hdgDeg, bool night) {
  float a = hdgDeg * (float)M_PI / 180.0f;
  float nx = cxScreen - sinf(a) * 194.0f;
  float ny = cxScreen - cosf(a) * 194.0f;
  float ux = -sinf(a), uy = -cosf(a);
  float rx = -uy, ry = ux;
  int x0 = (int)lroundf(nx + ux * 13.0f), y0 = (int)lroundf(ny + uy * 13.0f);
  int x1 = (int)lroundf(nx - ux * 13.0f), y1 = (int)lroundf(ny - uy * 13.0f);
  int xl = (int)lroundf(nx - rx * 6.0f),  yl = (int)lroundf(ny - ry * 6.0f);
  int xr = (int)lroundf(nx + rx * 6.0f),  yr = (int)lroundf(ny + ry * 6.0f);

  uint16_t rim = night ? C_NIGHT_GLOW : C_HALO_DAY;
  g->fillCircle((int)lroundf(nx), (int)lroundf(ny), 14, night ? C_NIGHT_EDGE : C_PARCH_LIGHT);
  g->drawCircle((int)lroundf(nx), (int)lroundf(ny), 14, night ? C_GOLD : C_INK_DARK);
  g->fillTriangle(x0, y0, xl, yl, xr, yr, night ? C_NIGHT_ACCENT : C_ACCENT);
  g->fillTriangle(x1, y1, xl, yl, xr, yr, night ? C_INK_MID : C_INK_DARK);
  g->drawTriangle(x0, y0, xl, yl, xr, yr, rim);
  g->fillCircle((int)lroundf(nx), (int)lroundf(ny), 2, night ? C_NIGHT_GLOW : C_GOLD);
}

// 魔雾散开显现转场 (1500ms, 2x2 块处理)：墨水从真实空白羊皮纸中如魔雾散开般浮现
static void drawScrollTransition(uint16_t *fb, int W, int H, bool night, uint32_t nowMs) {
  if (!fb || !themeEnterAt) return;
  uint32_t el = nowMs - themeEnterAt;
  if (el >= THEME_OPEN_MS) { themeEnterAt = 0; return; }
  float p = (float)el / (float)THEME_OPEN_MS;
  float ease = p * p * (3.0f - 2.0f * p);
  int thresh = (int)lroundf(260.0f - ease * 300.0f); // 260 -> -40：首帧全空白，末帧全清晰
  const int C = W / 2;
  const int R2_LIM = 232 * 232;
  for (int y = 0; y < H - 1; y += 2) {
    int dy = y - C;
    uint16_t *row0 = fb + y * W;
    uint16_t *row1 = row0 + W;
    for (int x = 0; x < W - 1; x += 2) {
      int dx = x - C;
      if (dx * dx + dy * dy > R2_LIM) continue;
      uint8_t cld = sampleCloud(x >> 2, y >> 2);
      int diff = (int)cld + thresh - 128;
      if (diff <= 0) continue;
      uint32_t fogA = (uint32_t)min(255, diff * 3);
      uint16_t blank = night ? applyLightAtPixel(samplePaper(x, y), x, y, C, C, true, 10) : samplePaper(x, y);
      if (fogA >= 254u) {
        row0[x] = row0[x + 1] = row1[x] = row1[x + 1] = blank;
      } else {
        row0[x]     = mix565(row0[x], blank, fogA);
        row0[x + 1] = mix565(row0[x + 1], blank, fogA);
        row1[x]     = mix565(row1[x], blank, fogA);
        row1[x + 1] = mix565(row1[x + 1], blank, fogA);
      }
    }
  }
}

} // namespace MarauderMap
