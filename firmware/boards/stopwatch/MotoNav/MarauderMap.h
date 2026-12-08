#pragma once
#include <Arduino.h>
#include <math.h>

// ============================================================================
// 哈利波特「活点地图 (Marauder's Map)」视觉引擎与动态魔法脚印系统
// 设计原则：
// 1. 零每帧动态内存分配，静态/一次性初始化查表（PSRAM 16KB 纹理 + 256B 光照表）
// 2. 低饱和古老羊皮纸与深褐/暗红墨水体系，避免纯白与纯黑
// 3. 夜间启用「魔杖发光 (Lumos)」径向照明：照亮地图中心，边缘平滑沉入暗褐
// ============================================================================

namespace MarauderMap {

// ---- 调色板常量 (RGB565) - 暖麦黄古老羊皮纸 + 焦茶褐墨水（去粉红，对齐参考图）----
static constexpr uint16_t C_PARCHMENT   = 0xDDCE; // #D8B979 经典暖麦黄羊皮纸底色
static constexpr uint16_t C_PARCH_LIGHT = 0xE651; // #E2C78E 亮羊皮纸
static constexpr uint16_t C_SHADOW      = 0xAC49; // #AD874E 陈旧麦黄纸影/边缘磨损色
static constexpr uint16_t C_INK_DARK    = 0x3922; // #382416 深邃焦茶褐墨水（主轮廓、新鲜脚印）
static constexpr uint16_t C_INK_MID     = 0x6A65; // #6E4E2E 棕褐墨水（手绘淡墨边、排线、水波）
static constexpr uint16_t C_INK_LIGHT   = 0xAC4A; // #A88856 浅褐陈旧墨痕
static constexpr uint16_t C_ACCENT      = 0x7964; // #7A2E22 古典暗红蜡封/导航路线
static constexpr uint16_t C_GOLD        = 0xB467; // #B48C3C 暖金魔法强调
static constexpr uint16_t C_WATER_BASE  = 0xBDB0; // #BCA682 融入羊皮纸的旧纸浅灰褐水系
static constexpr uint16_t C_PARK_BASE   = 0xCDEC; // #CCB870 旧纸暖橄榄麦黄绿地
static constexpr uint16_t C_ROAD_FILL   = 0xE630; // #E0C484 略亮于底纸的羊皮纸通道芯
static constexpr uint16_t C_BLDG_FILL   = 0xCE0C; // #CEBA72 建筑平面图暖羊皮纸底
static constexpr uint16_t C_HALO_DAY    = 0xEEB3; // #EAD59C 日间文字暖米黄描边

// ---- 夜间「魔杖发光」专属配色 ----
static constexpr uint16_t C_NIGHT_CENTER = 0xBD4B; // 魔杖照明中心暖羊皮纸基准
static constexpr uint16_t C_NIGHT_EDGE   = 0x1061; // 魔杖光圈外缘深邃暗褐
static constexpr uint16_t C_NIGHT_HALO   = 0x20C1; // 夜间文字深褐描边
static constexpr uint16_t C_NIGHT_TEXT   = 0xE651; // 夜间羊皮纸暖亮字
static constexpr uint16_t C_NIGHT_ACCENT = 0xA9E4; // 夜间提亮暗红路线
static constexpr uint16_t C_NIGHT_GLOW   = 0xEE72; // 魔杖中心暖微光

// ---- 1. 预生成 128x128 可无缝平铺羊皮纸纹理 (16KB) + 64x64 手绘笔触抖动表 (4KB) ----
static int8_t *parchmentTex = nullptr;
static int8_t parchmentFallback[128 * 128]; // PSRAM 不可用时兜底
static int8_t warpLut[64 * 64];            // 平滑手绘坐标微扰 (-40..+40)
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
  parchmentTex = (int8_t *)ps_malloc(128 * 128);
  if (!parchmentTex) parchmentTex = parchmentFallback;

  // 双尺度周期平滑值噪声：8x8 大块茶渍泛黄 + 16x16 中尺度陈旧水斑（彻底去除高频机械条纹）
  int8_t coarse1[8][8];
  int8_t coarse2[16][16];
  for (int gy = 0; gy < 8; gy++) {
    for (int gx = 0; gx < 8; gx++) {
      coarse1[gy][gx] = (int8_t)((int)(hash2d(gx + 11, gy + 29) & 31) - 16);
    }
  }
  for (int gy = 0; gy < 16; gy++) {
    for (int gx = 0; gx < 16; gx++) {
      coarse2[gy][gx] = (int8_t)((int)(hash2d(gx + 73, gy + 101) & 15) - 8);
    }
  }

  for (int y = 0; y < 128; y++) {
    int g1y0 = (y >> 4) & 7, g1y1 = (g1y0 + 1) & 7, t1y = y & 15;
    int g2y0 = (y >> 3) & 15, g2y1 = (g2y0 + 1) & 15, t2y = y & 7;
    for (int x = 0; x < 128; x++) {
      int g1x0 = (x >> 4) & 7, g1x1 = (g1x0 + 1) & 7, t1x = x & 15;
      int top1 = coarse1[g1y0][g1x0] * (16 - t1x) + coarse1[g1y0][g1x1] * t1x;
      int bot1 = coarse1[g1y1][g1x0] * (16 - t1x) + coarse1[g1y1][g1x1] * t1x;
      int n1 = (top1 * (16 - t1y) + bot1 * t1y) >> 8;

      int g2x0 = (x >> 3) & 15, g2x1 = (g2x0 + 1) & 15, t2x = x & 7;
      int top2 = coarse2[g2y0][g2x0] * (8 - t2x) + coarse2[g2y0][g2x1] * t2x;
      int bot2 = coarse2[g2y1][g2x0] * (8 - t2x) + coarse2[g2y1][g2x1] * t2x;
      int n2 = (top2 * (8 - t2y) + bot2 * t2y) >> 6;

      // 极稀疏柔和纸斑（无条纹）
      uint32_t hSpot = hash2d((x >> 1) + 97, (y >> 1) + 53);
      int spot = ((hSpot & 255) == 0) ? -6 : (((hSpot & 255) == 1) ? 4 : 0);

      int val = n1 + n2 + spot;
      if (val < -22) val = -22;
      if (val > 22) val = 22;
      parchmentTex[(y << 7) | x] = (int8_t)val;
    }
  }

  // 生成 64x64 平滑手绘坐标微扰表（8x8 周期网格双线性插值，值域 -40..+40）
  int8_t wGrid[8][8];
  for (int gy = 0; gy < 8; gy++) {
    for (int gx = 0; gx < 8; gx++) {
      wGrid[gy][gx] = (int8_t)((int)(hash2d(gx + 211, gy + 307) % 81) - 40);
    }
  }
  for (int y = 0; y < 64; y++) {
    int gy0 = (y >> 3) & 7, gy1 = (gy0 + 1) & 7, ty = y & 7;
    for (int x = 0; x < 64; x++) {
      int gx0 = (x >> 3) & 7, gx1 = (gx0 + 1) & 7, tx = x & 7;
      int top = wGrid[gy0][gx0] * (8 - tx) + wGrid[gy0][gx1] * tx;
      int bot = wGrid[gy1][gx0] * (8 - tx) + wGrid[gy1][gx1] * tx;
      warpLut[(y << 6) | x] = (int8_t)((top * (8 - ty) + bot * ty) >> 6);
    }
  }

  // 生成径向光照查表：idx = min(255, (dx*dx + dy*dy) >> 8)
  // 屏幕半径 233 -> r^2 = 54289 -> idx = 212
  for (int i = 0; i < 256; i++) {
    float r = sqrtf((float)(i << 8));
    // 夜间魔杖发光：中心 68px 内明亮(255)，68..225px 平滑三次方衰减至 36
    if (r <= 68.0f) {
      wandLightLut[i] = 255;
    } else if (r >= 228.0f) {
      wandLightLut[i] = 36;
    } else {
      float t = (r - 68.0f) / (228.0f - 68.0f);
      float s = t * t * (3.0f - 2.0f * t);
      wandLightLut[i] = (uint8_t)lroundf(255.0f - s * (255.0f - 36.0f));
    }

    // 日间旧纸边缘：165px 内保持原色(255)，165..233px 平滑向纸张阴影过渡至 188
    if (r <= 165.0f) {
      dayVignetteLut[i] = 255;
    } else if (r >= 233.0f) {
      dayVignetteLut[i] = 188;
    } else {
      float t = (r - 165.0f) / (233.0f - 165.0f);
      dayVignetteLut[i] = (uint8_t)lroundf(255.0f - t * t * (255.0f - 188.0f));
    }
  }

  texReady = true;
}

// 快速 RGB565 亮度微调（delta 约 -22..+22，保持暖麦黄色相不向粉红偏移）
static inline uint16_t applyDelta565(uint16_t c, int8_t delta) {
  int r = (c >> 11) & 31;
  int g = (c >> 5) & 63;
  int b = c & 31;
  int d5 = delta >> 2;
  int d6 = delta >> 1;
  int db = (delta * 3) >> 4;
  r = r + d5; if (r < 0) r = 0; else if (r > 31) r = 31;
  g = g + d6; if (g < 0) g = 0; else if (g > 63) g = 63;
  b = b + db; if (b < 0) b = 0; else if (b > 31) b = 31;
  return (uint16_t)((r << 11) | (g << 5) | b);
}

// 快速 RGB565 安全混合 (t: 0..255, 0=a, 255=b) —— 绝无无符号减法下溢串色！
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
  if (idx > 255) idx = 255;
  if (night) {
    int k = (int)wandLightLut[idx];
    // 中心 56px 内附加微弱暖金呼吸微光
    if (idx < 12) {
      int glow = ((12 - idx) * breath) >> 4; // 0..~24
      col = mix565(col, C_NIGHT_GLOW, (uint32_t)glow);
    }
    return mix565(C_NIGHT_EDGE, col, (uint32_t)k);
  } else {
    uint8_t k = dayVignetteLut[idx];
    if (k >= 254) return col;
    return mix565(C_SHADOW, col, k);
  }
}

// ---- 2. 主题切换卷轴展开动画 & 墨水路线显现动画状态 ----
static unsigned long themeEnterAt = 0;
static unsigned long routeRevealAt = 0;
static constexpr uint32_t THEME_OPEN_MS = 320;
static constexpr uint32_t ROUTE_REVEAL_MS = 1400;

static inline void onEnterTheme(uint32_t nowMs) {
  themeEnterAt = nowMs;
}

static inline void triggerRouteReveal(uint32_t nowMs) {
  routeRevealAt = nowMs;
}

static inline float routeRevealFrac(uint32_t nowMs) {
  if (!routeRevealAt) return 1.0f;
  uint32_t el = nowMs - routeRevealAt;
  if (el >= ROUTE_REVEAL_MS) return 1.0f;
  float t = (float)el / (float)ROUTE_REVEAL_MS;
  // 先快后缓的墨水流动曲线
  return 1.0f - (1.0f - t) * (1.0f - t);
}

// ---- 3. 动态魔法脚印系统 (核心特色) ----
static constexpr int MAX_PRINTS = 32;
static constexpr uint32_t PRINT_FADE_IN_MS  = 350;
static constexpr uint32_t PRINT_HOLD_MS     = 3800;
static constexpr uint32_t PRINT_LIFE_MS     = 7800;

struct Footprint {
  float wx, wy;
  float hdgRad;
  uint32_t birthMs;
  uint8_t isLeft;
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

static inline void resetFootprints() {
  for (int i = 0; i < MAX_PRINTS; i++) prints[i].active = false;
  fpAccumDist = 0.0f;
  fpInited = false;
}

static inline float wrapRad(float a) {
  while (a > (float)M_PI) a -= 2.0f * (float)M_PI;
  while (a < -(float)M_PI) a += 2.0f * (float)M_PI;
  return a;
}

static void updateFootprints(float cx, float cy, float viewHdgDeg, float posKmh,
                             float sc, int posFrame, bool gpsWeak,
                             uint32_t nowMs, uint32_t posAt) {
  // 清理过期脚印
  for (int i = 0; i < MAX_PRINTS; i++) {
    if (prints[i].active && (nowMs - prints[i].birthMs) >= PRINT_LIFE_MS) {
      prints[i].active = false;
    }
  }

  if (posAt == 0) return;

  if (!fpInited || posFrame != fpLastFrame) {
    if (posFrame != fpLastFrame) {
      for (int i = 0; i < MAX_PRINTS; i++) prints[i].active = false;
    }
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

  // 瞬时重定位跳变 > 150m：重置轨迹，避免拉出假脚印
  if (step > 150.0f) {
    for (int i = 0; i < MAX_PRINTS; i++) prints[i].active = false;
    fpAccumDist = 0.0f;
    fpSmoothedHdg = viewHdgDeg * (float)M_PI / 180.0f;
    return;
  }

  // 静止、信号弱或定位超时：冻结朝向且不生成新脚印
  if (posKmh < 1.5f || gpsWeak || (nowMs - posAt) > 3000) {
    return;
  }

  // 根据缩放与速度映射世界步距，保证屏幕视觉间距稳定在 15~20px 左右
  float effSc = sc < 0.12f ? 0.12f : sc;
  float strideM = 16.5f / effSc;
  if (posKmh > 35.0f) strideM *= 1.15f;
  if (strideM < 1.8f) strideM = 1.8f;
  if (strideM > 38.0f) strideM = 38.0f;

  fpAccumDist += step;
  if (fpAccumDist < strideM) return;

  // 计算平滑航向（位移矢量为主，融合 viewHdg 防抖）
  float targetHdg = viewHdgDeg * (float)M_PI / 180.0f;
  if (step > 0.25f) {
    float moveHdg = atan2f(dx, dy); // 0=正北(Y+), 顺时针为正(X+)
    float diff = wrapRad(moveHdg - fpSmoothedHdg);
    fpSmoothedHdg = wrapRad(fpSmoothedHdg + diff * 0.45f);
  } else {
    float diff = wrapRad(targetHdg - fpSmoothedHdg);
    fpSmoothedHdg = wrapRad(fpSmoothedHdg + diff * 0.25f);
  }

  // 单帧最多生成 2 枚防止突跳堆积
  int spawned = 0;
  float latDistM = 4.0f / effSc;
  if (latDistM < 0.55f) latDistM = 0.55f;
  if (latDistM > 8.5f) latDistM = 8.5f;

  while (fpAccumDist >= strideM && spawned < 2) {
    fpAccumDist -= strideM;
    float side = fpNextLeft ? -latDistM : latDistM;
    // 朝向 hdg 对应的右法向量为 (cos(hdg), -sin(hdg))
    float fx = cx + cosf(fpSmoothedHdg) * side;
    float fy = cy - sinf(fpSmoothedHdg) * side;

    Footprint &fp = prints[printHead];
    fp.wx = fx;
    fp.wy = fy;
    fp.hdgRad = fpSmoothedHdg;
    fp.birthMs = nowMs;
    fp.isLeft = fpNextLeft;
    fp.active = true;

    printHead = (printHead + 1) % MAX_PRINTS;
    fpNextLeft ^= 1;
    spawned++;
  }
  if (fpAccumDist >= strideM) fpAccumDist = fmodf(fpAccumDist, strideM);
}

static inline bool hasActiveFootprints() {
  for (int i = 0; i < MAX_PRINTS; i++) {
    if (prints[i].active) return true;
  }
  return false;
}

// 9x15 左脚鞋底抗锯齿掩模 (0..15 墨水浓度)：前掌略内倾弧 + 脚弓收腰 + 独立鞋跟
static const uint8_t SOLE_MASK_LEFT[15][9] = {
  {0,  0,  4, 12, 15, 11,  3,  0,  0},
  {0,  4, 14, 15, 15, 15, 10,  1,  0},
  {0,  9, 15, 15, 15, 15, 14,  3,  0},
  {1, 12, 15, 15, 15, 15, 14,  4,  0},
  {1, 11, 15, 15, 15, 15, 12,  2,  0},
  {0,  8, 15, 15, 15, 14,  8,  0,  0},
  {0,  3, 12, 15, 14,  9,  2,  0,  0},
  {0,  0,  6, 13, 12,  4,  0,  0,  0},
  {0,  0,  1,  4,  3,  0,  0,  0,  0}, // 脚弓间隙
  {0,  0,  0,  0,  0,  0,  0,  0,  0},
  {0,  0,  5, 13, 13,  7,  0,  0,  0}, // 鞋跟
  {0,  1, 11, 15, 15, 12,  2,  0,  0},
  {0,  2, 13, 15, 15, 13,  3,  0,  0},
  {0,  1,  9, 14, 14, 10,  1,  0,  0},
  {0,  0,  2,  6,  6,  3,  0,  0,  0},
};

// 将单个旋转脚印直接墨水渗入混合到帧缓冲
static void stampFootprintFb(uint16_t *fb, int W, int H, float sx, float sy,
                             float relAngleRad, bool isLeft, uint16_t inkCol,
                             uint8_t alphaMax, float scalePx,
                             bool night, int lightCx, int lightCy) {
  if (alphaMax < 6) return;
  float halfW = 4.5f * scalePx;
  float halfH = 7.5f * scalePx;
  int rad = (int)ceilf(sqrtf(halfW * halfW + halfH * halfH)) + 1;
  int x0 = (int)floorf(sx) - rad, x1 = (int)ceilf(sx) + rad;
  int y0 = (int)floorf(sy) - rad, y1 = (int)ceilf(sy) + rad;
  if (x1 < 0 || x0 >= W || y1 < 0 || y0 >= H) return;
  if (x0 < 0) x0 = 0; if (x1 >= W) x1 = W - 1;
  if (y0 < 0) y0 = 0; if (y1 >= H) y1 = H - 1;

  float cs = cosf(relAngleRad), sn = sinf(relAngleRad);
  float invSc = 1.0f / scalePx;
  const int R2_LIM = 228 * 228;
  const int C = W / 2;

  for (int py = y0; py <= y1; py++) {
    int dyc = py - C;
    uint16_t *row = fb + py * W;
    for (int px = x0; px <= x1; px++) {
      int dxc = px - C;
      if (dxc * dxc + dyc * dyc > R2_LIM) continue;
      float rx = (px + 0.5f) - sx;
      float ry = (py + 0.5f) - sy;
      // 逆旋转到脚印局部坐标（局部 y 向下为脚尖->脚跟，因此脚尖在 -y）
      float lx = (rx * cs + ry * sn) * invSc + 4.5f;
      float ly = (-rx * sn + ry * cs) * invSc + 7.5f;
      int ix = (int)floorf(lx), iy = (int)floorf(ly);
      if ((unsigned)ix >= 9u || (unsigned)iy >= 15u) continue;
      int mx = isLeft ? ix : (8 - ix);
      uint8_t mask = SOLE_MASK_LEFT[iy][mx];
      if (!mask) continue;

      uint32_t a = ((uint32_t)mask * (uint32_t)alphaMax) / 15u;
      if (night) {
        int ldx = px - lightCx, ldy = py - lightCy;
        int lidx = (ldx * ldx + ldy * ldy) >> 8;
        if (lidx > 255) lidx = 255;
        a = (a * wandLightLut[lidx]) >> 8;
      }
      if (a > 4) {
        row[px] = mix565(row[px], inkCol, a);
      }
    }
  }
}

static void drawFootprints(uint16_t *fb, int W, int H, float cx, float cy,
                           float sc, float cs, float sn, float viewHdgDeg,
                           float mapPy, bool night, uint32_t nowMs) {
  if (!fb) return;
  float viewHdgRad = viewHdgDeg * (float)M_PI / 180.0f;
  int lightCx = W / 2, lightCy = (int)lroundf(mapPy);

  for (int i = 0; i < MAX_PRINTS; i++) {
    const Footprint &fp = prints[i];
    if (!fp.active) continue;
    uint32_t age = nowMs - fp.birthMs;
    if (age >= PRINT_LIFE_MS) continue;

    uint8_t alpha = 230;
    uint16_t col = night ? C_NIGHT_TEXT : C_INK_DARK;
    if (age < PRINT_FADE_IN_MS) {
      float t = (float)age / (float)PRINT_FADE_IN_MS;
      alpha = (uint8_t)lroundf(t * 230.0f);
      col = mix565(night ? C_INK_MID : C_INK_LIGHT, col, (uint32_t)(t * 255.0f));
    } else if (age > PRINT_HOLD_MS) {
      float t = (float)(age - PRINT_HOLD_MS) / (float)(PRINT_LIFE_MS - PRINT_HOLD_MS);
      alpha = (uint8_t)lroundf((1.0f - t) * 230.0f);
      col = mix565(col, night ? C_INK_DARK : C_INK_LIGHT, (uint32_t)(t * 210.0f));
    }

    float dx = fp.wx - cx, dy = fp.wy - cy;
    float sx = (W / 2.0f) + sc * (dx * cs - dy * sn);
    float sy = mapPy - sc * (dx * sn + dy * cs);
    if (sx < -24 || sx > W + 24 || sy < -24 || sy > H + 24) continue;

    float relAngle = wrapRad(fp.hdgRad - viewHdgRad);
    stampFootprintFb(fb, W, H, sx, sy, relAngle, fp.isLeft != 0, col, alpha, 1.38f, night, lightCx, lightCy);
  }
}

// 替代现代车标/定位蓝点：绘制当前驻足双脚印记 + 克制暗红落点菱标
static void drawCurrentWalker(uint16_t *fb, int W, int H, float cx, float cy, bool night, uint32_t nowMs) {
  if (!fb) return;
  int lightCx = (int)lroundf(cx), lightCy = (int)lroundf(cy);
  uint16_t footCol = night ? C_NIGHT_TEXT : C_INK_DARK;
  stampFootprintFb(fb, W, H, cx - 6.8f, cy - 2.5f, -0.08f, true,  footCol, 245, 1.42f, night, lightCx, lightCy);
  stampFootprintFb(fb, W, H, cx + 6.8f, cy + 3.0f,  0.08f, false, footCol, 245, 1.42f, night, lightCx, lightCy);

  // 克制的暗红古典定位菱标（指示正前方）
  uint16_t pinCol = night ? C_NIGHT_ACCENT : C_ACCENT;
  uint16_t rimCol = night ? C_NIGHT_GLOW : C_HALO_DAY;
  int px = (int)lroundf(cx), py = (int)lroundf(cy - 17.0f);
  for (int dy = -4; dy <= 4; dy++) {
    int hw = 4 - abs(dy);
    int y = py + dy;
    if ((unsigned)y >= (unsigned)H) continue;
    for (int dx = -hw; dx <= hw; dx++) {
      int x = px + dx;
      if ((unsigned)x >= (unsigned)W) continue;
      bool edge = (abs(dx) == hw || abs(dy) == 4);
      fb[y * W + x] = edge ? rimCol : pinCol;
    }
  }
  (void)nowMs;
}

// ---- 4. 古典印章、手绘罗盘与卷轴展开转场 ----
template<class Graphics>
static void drawDestSeal(Graphics *g, float px, float py, bool outside, float hdgToDest, bool night) {
  uint16_t waxCol  = night ? C_NIGHT_ACCENT : C_ACCENT;
  uint16_t ringCol = night ? C_NIGHT_GLOW   : C_INK_DARK;
  uint16_t goldCol = night ? 0xE670         : C_GOLD;
  int ix = (int)lroundf(px), iy = (int)lroundf(py);
  if (outside) {
    // 屏幕外方向小印章 + 古典箭头尖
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
    // 目的地古典蜡封印章：暗红蜡底 + 暖金星芒 + 深褐轮廓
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
  // 复古罗盘双菱针（北向暗红，南向深褐）
  float ux = -sinf(a), uy = -cosf(a); // 指向屏幕北方
  float rx = -uy, ry = ux;
  int x0 = (int)lroundf(nx + ux * 13.0f), y0 = (int)lroundf(ny + uy * 13.0f);
  int x1 = (int)lroundf(nx - ux * 13.0f), y1 = (int)lroundf(ny - uy * 13.0f);
  int xl = (int)lroundf(nx - rx * 6.0f),  yl = (int)lroundf(ny - ry * 6.0f);
  int xr = (int)lroundf(nx + rx * 6.0f),  yr = (int)lroundf(ny + ry * 6.0f);

  uint16_t rim = night ? C_NIGHT_GLOW : C_HALO_DAY;
  g->fillCircle((int)lroundf(nx), (int)lroundf(ny), 14, night ? C_NIGHT_EDGE : C_PARCHMENT);
  g->drawCircle((int)lroundf(nx), (int)lroundf(ny), 14, night ? C_GOLD : C_INK_DARK);
  g->fillTriangle(x0, y0, xl, yl, xr, yr, night ? C_NIGHT_ACCENT : C_ACCENT);
  g->fillTriangle(x1, y1, xl, yl, xr, yr, night ? C_INK_MID : C_INK_DARK);
  g->drawTriangle(x0, y0, xl, yl, xr, yr, rim);
  g->fillCircle((int)lroundf(nx), (int)lroundf(ny), 2, night ? C_NIGHT_GLOW : C_GOLD);
}

// 卷轴从中央向两侧展开转场（约 320ms）
static void drawScrollTransition(uint16_t *fb, int W, int H, bool night, uint32_t nowMs) {
  if (!fb || !themeEnterAt) return;
  uint32_t el = nowMs - themeEnterAt;
  if (el >= THEME_OPEN_MS) { themeEnterAt = 0; return; }
  float p = (float)el / (float)THEME_OPEN_MS;
  float ease = 1.0f - (1.0f - p) * (1.0f - p);
  int halfOpen = (int)lroundf(ease * (W * 0.5f));
  int lx = W / 2 - halfOpen;
  int rx = W / 2 + halfOpen;
  uint16_t rollCol = night ? C_NIGHT_EDGE : C_SHADOW;
  uint16_t edgeCol = night ? C_GOLD : C_INK_DARK;
  for (int y = 0; y < H; y++) {
    uint16_t *row = fb + y * W;
    for (int x = 0; x < lx; x++) row[x] = mix565(row[x], rollCol, 210);
    for (int x = rx; x < W; x++) row[x] = mix565(row[x], rollCol, 210);
    if (lx > 2 && lx < W - 2) { row[lx] = edgeCol; row[lx - 1] = edgeCol; }
    if (rx > 2 && rx < W - 2) { row[rx] = edgeCol; row[rx + 1] = edgeCol; }
  }
}

} // namespace MarauderMap
