#pragma once
// ================= 主页待机插画动画（MX-5 落日，用户 GIF 素材版）=================
// 底图 = home_wallpaper.h（女生已从画面抹除的干净背景，暗灯态）。
//   NO LINK : 底图 + 第 0 帧剪影 → 静止在第一帧（手垂下、发丝不飘）。
//   READY   : 播放 50 帧 @100ms（抬手撩发、车灯 2.3s 起渐亮），
//             之后循环 25..49 帧（手停在头发上，头发随风飘动）。
// 每帧由 drawWaiting() 整帧重画底图，这里只负责叠加：
//   ① 当前帧 1bit 剪影（边缘像素与底图 100/256 混合，消锯齿台阶）
//   ② 车灯 4bit 覆盖率 × 渐亮
// 50 帧掩码 zlib 一次解压到 PSRAM（186 KB），Flash 只占 13.6 KB。
#include <Arduino.h>
#include <time.h>
#include <miniz.h>
#include "HomeAnimFrames.h"
#include "home_wallpaper.h"

extern int  page;
extern bool inNav;
extern bool sliding;
extern bool onWaitScreen;
extern volatile bool bleConnected;
extern volatile bool bleAuthed;
extern bool destSheetOpen;
extern int  waitSt;
extern bool needFlush;
void drawWaiting(int st);

#define HA_TICK_MS    100UL    // 10fps，与素材帧率一致
#define HA_LAMP_DELAY 2300UL   // 素材第 23 帧起车灯开始亮
#define HA_LAMP_MS    1200UL   // 渐亮时长

static uint8_t  *haBlob = nullptr;      // 解压后的全部剪影帧, PSRAM
static bool      haPlaying = false;
static bool      haWasConn = false;
static uint32_t  haStartMs = 0;
static uint32_t  haLastMs  = 0;

// 逐通道 RGB565 混合（a: 0..256）
static inline uint16_t haBlend565(uint16_t bg, uint16_t fg, uint32_t a) {
  uint32_t inv = 256u - a;
  uint32_t r = ((bg >> 11) & 31) * inv + ((fg >> 11) & 31) * a;
  uint32_t g = ((bg >> 5) & 63) * inv + ((fg >> 5) & 63) * a;
  uint32_t b = (bg & 31) * inv + (fg & 31) * a;
  return (uint16_t)(((r >> 8) << 11) | ((g >> 8) << 5) | (b >> 8));
}

// 壁纸解压到 PSRAM：Flash 只存 zlib 后的 ~56KB，而不是 434KB 原始 RGB565。
static uint16_t *haWall = nullptr;
static inline uint16_t *homeWallpaperBits() {
  if (haWall) return haWall;
  haWall = (uint16_t *)heap_caps_malloc(HA_WALL_RAW_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!haWall) return nullptr;
  tinfl_decompressor *inf = (tinfl_decompressor *)malloc(sizeof(tinfl_decompressor));
  if (!inf) { heap_caps_free(haWall); haWall = nullptr; return nullptr; }
  tinfl_init(inf);
  size_t inB = sizeof(HA_WALL_ZDATA), outB = HA_WALL_RAW_BYTES;
  tinfl_status res = tinfl_decompress(inf, HA_WALL_ZDATA, &inB,
      (uint8_t *)haWall, (uint8_t *)haWall, &outB,
      TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
  free(inf);
  if (res != TINFL_STATUS_DONE || outB != HA_WALL_RAW_BYTES) {
    heap_caps_free(haWall); haWall = nullptr; return nullptr;
  }
  return haWall;
}

static bool homeAnimEnsure() {
  if (haBlob) return true;
  haBlob = (uint8_t *)heap_caps_malloc(HA_BLOB_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!haBlob) return false;
  tinfl_decompressor *inf = (tinfl_decompressor *)malloc(sizeof(tinfl_decompressor));
  if (!inf) return false;
  tinfl_init(inf);
  size_t inB = sizeof(HA_ZDATA), outB = HA_BLOB_SIZE;
  tinfl_status res = tinfl_decompress(inf, HA_ZDATA, &inB, haBlob, haBlob, &outB,
      TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
  free(inf);
  if (outB != HA_BLOB_SIZE) {          // 解压失败：静态显示，不影响主界面
    heap_caps_free(haBlob);
    haBlob = nullptr;
    return false;
  }
  return true;
}

// 1bit 剪影叠加：纯色填充，边缘像素做半透明混合消除锯齿台阶
static void haDrawMask(const uint8_t *m) {
  uint16_t *fb = gfx->getFramebuffer();
  if (!fb) return;
  const uint16_t col = HA_GIRL_COLOR;
  for (int y = 0; y < HA_GIRL_H; y++) {
    const uint8_t *r  = m + (size_t)y * HA_GIRL_STRIDE;
    const uint8_t *ru = (y > 0) ? r - HA_GIRL_STRIDE : nullptr;
    const uint8_t *rd = (y + 1 < HA_GIRL_H) ? r + HA_GIRL_STRIDE : nullptr;
    uint16_t *dst = fb + (size_t)(HA_GIRL_Y + y) * LCD_WIDTH + HA_GIRL_X;
    for (int x = 0; x < HA_GIRL_W; x++) {
      if (!(r[x >> 3] >> (7 - (x & 7)) & 1)) continue;
      bool solid = (x > 0) && (x < HA_GIRL_W - 1) && ru && rd &&
                   (r[(x - 1) >> 3] >> (7 - ((x - 1) & 7)) & 1) &&
                   (r[(x + 1) >> 3] >> (7 - ((x + 1) & 7)) & 1) &&
                   (ru[x >> 3] >> (7 - (x & 7)) & 1) &&
                   (rd[x >> 3] >> (7 - (x & 7)) & 1);
      dst[x] = solid ? col : haBlend565(dst[x], col, 100);
    }
  }
}

// 车灯：4bit 覆盖率 × 渐亮，目标色取素材亮态真实像素
static void haHeadlights(float lamp) {
  if (lamp <= 0.01f) return;
  uint16_t *fb = gfx->getFramebuffer();
  if (!fb) return;
  const uint32_t L = (uint32_t)(lamp * 256.0f);
  for (int y = 0; y < HA_LAMP_H; y++) {
    const uint8_t *ar = HA_LAMP_ALPHA + (size_t)y * HA_LAMP_STRIDE;
    const uint16_t *tr = HA_LAMP_TGT + (size_t)y * HA_LAMP_W;
    uint16_t *dst = fb + (size_t)(HA_LAMP_Y + y) * LCD_WIDTH + HA_LAMP_X;
    for (int x = 0; x < HA_LAMP_W; x++) {
      uint8_t cv = (x & 1) ? (ar[x >> 1] & 0x0F) : (ar[x >> 1] >> 4);
      if (!cv) continue;
      dst[x] = haBlend565(dst[x], tr[x], (uint32_t)cv * L / 15u);
    }
  }
}

// 由 drawWaiting() 在「画完底图之后、画 HUD 之前」调用
static void homeAnimOverlay() {
  if (inNav || page != 0 || destSheetOpen) return;
  if (!homeAnimEnsure()) return;

  int idx = 0;
  uint32_t t = 0;
  if (haPlaying) {
    t = millis() - haStartMs;
    uint32_t fi = t / HA_FRAME_MS;
    if (fi >= HA_FRAMES) fi = HA_LOOP_FROM + (fi - HA_FRAMES) % (HA_FRAMES - HA_LOOP_FROM);
    idx = (int)fi;
  }
  haDrawMask(haBlob + (size_t)idx * HA_FRAME_BYTES);

  if (haPlaying) {
    uint32_t lt = (t > HA_LAMP_DELAY) ? (t - HA_LAMP_DELAY) : 0;
    haHeadlights(min(1.0f, (float)lt / (float)HA_LAMP_MS));
  }
}

// 主页周期重绘是否已由动画接管
static inline bool homeAnimIsPlaying() { return haPlaying; }

// 由主循环调用；blocked = 来电/配对/到达特效/红绿灯/数据中断等覆盖层是否正在显示
static void homeAnimTick(bool blocked) {
  bool conn = bleConnected && bleAuthed;
  if (conn && !haWasConn) haStartMs = millis();   // 每次连上手机从头播放
  haWasConn = conn;

  bool run = conn && !blocked && page == 0 && !inNav && !sliding &&
             onWaitScreen && !destSheetOpen;
  if (run != haPlaying) {
    haPlaying = run;
    haLastMs = 0;
    if (!run) {
      // 断连后回到「静止第一帧」；只在没有覆盖层时主动重画，
      // 来电/配对/红绿灯等浮层由各自状态机负责，这里不插手。
      if (!blocked && page == 0 && !inNav && !sliding) drawWaiting(waitSt);
      return;
    }
    needFlush = true;
  }
  // 时钟含秒：静止态（NO LINK）也每秒重绘一次，让 HH:MM:SS 走秒；
  // 动画仍停在第 0 帧（homeAnimOverlay 内 haPlaying=false → idx=0），保持“静止第一帧”语义。
  static uint32_t haClockSec = 0xFFFFFFFF;
  if (!run) {
    if (!blocked && page == 0 && !inNav && !sliding && onWaitScreen && !destSheetOpen && !routePickerOpen) {
      time_t nowSec = time(NULL);
      struct tm *tmv = localtime(&nowSec);
      uint32_t ss = tmv ? (uint32_t)tmv->tm_sec : 0;
      if (ss != haClockSec) {
        haClockSec = ss;
        drawWaiting(waitSt);
        needFlush = true;
      }
    }
    return;
  }
  uint32_t now = millis();
  if (now - haLastMs >= HA_TICK_MS) {
    haLastMs = now;
    haClockSec = 0xFFFFFFFF;                      // 回到静止态时强制重绘一次
    drawWaiting(waitSt);                          // 整帧重画（内部会调 homeAnimOverlay）
    needFlush = true;
  }
}
