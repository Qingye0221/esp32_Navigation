#pragma once
#include <Arduino.h>
#include <time.h>
#include "UiModern.h"
#include "DestHistory.h"
#include "HomeAnim.h"         // 待机页 READY 动画：女孩撩发 / 车灯渐亮

// 待机主页背景：MX-5 落日插画（暗化已烘焙进像素，不再叠加暗化）
static inline void drawHomeWallpaper() {
  uint16_t *wall = homeWallpaperBits();
  if (wall) gfx->draw16bitRGBBitmap(0, 0, wall, LCD_WIDTH, LCD_HEIGHT);
  else gfx->fillScreen(0x0000);
}

// 绘制中文/多语言与 ASCII 混排文本 (基于 u8g2 unifont 汉字字模库)
static inline int getUTF8Width(const char *s) {
  if (!s) return 0;
  int w = 0;
  while (*s) {
    if ((uint8_t)*s < 0x80) {
      w += 8;
      s++;
    } else if ((uint8_t)*s < 0xE0) {
      w += 16;
      s += 2;
    } else if ((uint8_t)*s < 0xF0) {
      w += 16;
      s += 3;
    } else {
      w += 16;
      s += 4;
    }
  }
  return w;
}

static inline void drawTextUTF8(int x, int y, const char *str, uint16_t color) {
  if (!str || !str[0]) return;
  #if defined(U8G2_FONT_SUPPORT)
  gfx->setFont(u8g2_font_unifont_h_chinese);
  gfx->setUTF8Print(true);
  gfx->setTextSize(1);
  gfx->setTextColor(color);
  gfx->setCursor(x, y);
  gfx->print(str);
  gfx->setFont((const GFXfont*)nullptr);
  #else
  drawAaString((float)x, (float)y, str, 1.6f, 0.9f, 11.0f, color, false);
  #endif
}

static inline void drawTextUTF8Center(int cx, int y, const char *str, uint16_t color) {
  int w = getUTF8Width(str);
  drawTextUTF8(cx - w / 2, y, str, color);
}

static inline void drawTextUTF8Bold(int x, int y, const char *str, uint16_t color) {
  drawTextUTF8(x, y, str, color);
  drawTextUTF8(x + 1, y, str, color);
}

static inline void drawTextUTF8BoldCenter(int cx, int y, const char *str, uint16_t color) {
  int w = getUTF8Width(str);
  drawTextUTF8Bold(cx - w / 2, y, str, color);
}

// UTF-8 安全自动回行绘制（最多 2 行，绝不截断多字节汉字）
static inline void drawTextUTF8Wrap2(int x, int y, int maxW, int lineH, const char *str, uint16_t color) {
  if (!str || !str[0]) return;
  char line1[96], line2[96];
  int i = 0, w1 = 0, l1 = 0;
  while (str[i]) {
    uint8_t c = (uint8_t)str[i];
    int clen = (c < 0x80) ? 1 : (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
    int cw = (c < 0x80) ? 8 : 16;
    if (w1 + cw > maxW && l1 > 0) break;
    if (l1 + clen >= (int)sizeof(line1) - 1) break;
    for (int k = 0; k < clen && str[i]; k++) line1[l1++] = str[i++];
    w1 += cw;
  }
  line1[l1] = '\0';
  drawTextUTF8(x, y, line1, color);

  if (!str[i]) return;
  int w2 = 0, l2 = 0;
  while (str[i]) {
    uint8_t c = (uint8_t)str[i];
    int clen = (c < 0x80) ? 1 : (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
    int cw = (c < 0x80) ? 8 : 16;
    if (w2 + cw > maxW - 12 && l2 > 0) {
      if (l2 + 3 < (int)sizeof(line2) - 1) { line2[l2++] = '.'; line2[l2++] = '.'; line2[l2++] = '.'; }
      break;
    }
    if (l2 + clen >= (int)sizeof(line2) - 1) break;
    for (int k = 0; k < clen && str[i]; k++) line2[l2++] = str[i++];
    w2 += cw;
  }
  line2[l2] = '\0';
  if (l2 > 0) drawTextUTF8(x, y + lineH, line2, color);
}

// 全局变量定义
DestItem destItems[MAX_DEST_ITEMS];
int destItemCount = 0;
bool destSheetOpen = false;
bool destBgSynced = false;
int destScrollOffset = 0;

bool onWaitScreen = false;
bool sliding = false;
int waitSt = 0;

// 页面分配：
// 0 = 导航 / 待机主页
// 1 = 圆屏设置 (SettingsPage)
// 2 = 音乐播放 (MusicPage)
// 3 = 倾角与 G 值仪表 (PageLeanMeter)
// 4 = 伴侣模式 (CompanionMode)
int page = 0;
unsigned long pageAt = 0;
bool leanDirty = false;
bool settingsDirty = false;

void drawLeanMeter();
void leanMeterTap(int x, int y);
void drawSettingsPage();
void settingsPageTap(int x, int y);
void drawMusic();
void musicTap(int x, int y);

// 绘制页面位置指示点 (圆屏底部/顶部现代微光圆点)
void drawPageDots() {
  if (page == 0 && inNav) return;
  // 横向三页：音乐在左(2)，主页居中(0)，设置在右(1)
  const int pageOrder[] = {2, 0, 1};
  for (int i = 0; i < 3; i++) {
    aaDisc(CX + (i - 1) * 18, 436, 3.5f, page == pageOrder[i] ? C_WHITE : 0x31A6);
  }
  // 底部第4点：倾角与G值仪表在下方(3)
  aaDisc(CX, 451, 3.5f, page == 3 ? C_WHITE : 0x31A6);
  // 顶部第5点：伴侣模式在上方(4)
  aaDisc(CX, 10, 3.5f, page == 4 ? C_WHITE : 0x31A6);
}

// 格式化月份缩写
static inline const char* getMonthStr(int m) {
  static const char* const months[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  if (m >= 1 && m <= 12) return months[m - 1];
  return "NOV";
}

// 格式化星期缩写
static inline const char* getWdayStr(int w) {
  static const char* const wdays[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  if (w >= 0 && w <= 6) return wdays[w];
  return "TUE";
}

// 绘制快捷沿途/周边服务矢量图标（放大约 1.35x，清晰易辨）
static void drawQuickPoiIcon(int cx, int cy, int kind, uint16_t col) {
  if (kind == 0) {
    // 加油站：放大油机机身 + 屏幕 + 油管
    gfx->fillRoundRect(cx - 10, cy - 11, 15, 21, 3, col);
    gfx->fillRect(cx - 7, cy - 8, 9, 7, C_BLACK);
    gfx->drawLine(cx + 5, cy - 7, cx + 11, cy - 2, col);
    gfx->drawLine(cx + 6, cy - 7, cx + 12, cy - 2, col);
    gfx->drawLine(cx + 11, cy - 2, cx + 11, cy + 7, col);
    gfx->drawLine(cx + 12, cy - 2, cx + 12, cy + 7, col);
    gfx->drawLine(cx + 8, cy + 7, cx + 11, cy + 7, col);
  } else if (kind == 1) {
    // 服务区：放大屋顶 + P 徽标
    for (int d = 0; d <= 1; d++) {
      gfx->drawLine(cx - 13, cy - 1 + d, cx, cy - 12 + d, col);
      gfx->drawLine(cx, cy - 12 + d, cx + 13, cy - 1 + d, col);
      gfx->drawLine(cx - 9 + d, cy - 1, cx - 9 + d, cy + 10, col);
      gfx->drawLine(cx + 9 - d, cy - 1, cx + 9 - d, cy + 10, col);
    }
    smoothDrawText(SF16, "P", cx, cy + 4, C_WHITE, 1, 1, false);
  } else if (kind == 2) {
    // 维修点：放大交叉扳手
    for (int d = -1; d <= 1; d++) {
      gfx->drawLine(cx - 9 + d, cy - 9, cx + 9 + d, cy + 9, col);
      gfx->drawLine(cx + 9 + d, cy - 9, cx - 9 + d, cy + 9, col);
    }
    aaDisc(cx - 8, cy - 8, 4.0f, col);
    aaDisc(cx + 8, cy + 8, 4.0f, col);
  } else {
    // 洗手间：放大 WC 徽标
    smoothDrawText(SF22, "WC", cx, cy, col, 1, 1, false);
  }
}

// 导航/巡航态轻触屏幕空白处浮现的 9 点方向主题收藏按钮
void drawNavStarButton(unsigned long now) {
  if (!inNav || destSheetOpen || routePickerOpen || callOn || pairOn || arrivedBannerOn) return;
  if (now >= navStarUntil) return;
  const int btnCX = 52, btnCY = CX;
  drawThemedFavIcon(btnCX, btnCY, 30, false);
}

static inline int destMaxScrollPx() {
  const int itemH = 74, itemGap = 6, viewH = 234;
  int totalH = (destItemCount > 0) ? (destItemCount * (itemH + itemGap) - itemGap) : 0;
  return max(0, totalH - viewH);
}

// 绘制地点收藏与沿途快捷服务抽屉浮层（实心高速渲染，外侧顶部居中关闭按钮，严格三行滚动列表）
void drawDestinationsSheet() {
  const int sheetW = 388;
  const int sheetH = 374;
  const int sheetX = CX - sheetW / 2;       // 39
  const int sheetY = 60;                    // 顶部留出 60px 给外侧关闭按钮
  const int itemH = 74;
  const int itemGap = 6;
  const int listTop = sheetY + 92;          // 152
  const int listViewH = 3 * itemH + 2 * itemGap; // 234（严格三行高度）
  const int listBot = listTop + listViewH;  // 386（底部操作提示板块占 386..434 共 48px）

  destInitDefaults();
  int maxScr = destMaxScrollPx();
  destScrollOffset = constrain(destScrollOffset, 0, maxScr);

  // 0. 卡片外侧正上方居中关闭按钮（半径 20，独立浮于卡片上方，放大点击热区）
  const int closeX = CX;
  const int closeY = 30;
  gfx->fillCircle(closeX, closeY, 20, 0x2124);
  gfx->drawCircle(closeX, closeY, 20, 0x8410);
  for (int d = -1; d <= 1; d++) {
    gfx->drawLine(closeX - 7 + d, closeY - 7, closeX + 7 + d, closeY + 7, C_WHITE);
    gfx->drawLine(closeX + 7 + d, closeY - 7, closeX - 7 + d, closeY + 7, C_WHITE);
  }

  // 1. 实心深色圆角底座
  gfx->fillRoundRect(sheetX, sheetY, sheetW, sheetH, 22, 0x0841);

  // 2. 可滚动常用收藏地点列表（严格裁剪在 [listTop, listBot) 三行区域内，绝不延伸到操作提示板块）
  const int itemW = sheetW - 32; // 356 (右侧留出滚动条空间)
  const int itemX = sheetX + 14;

  for (int i = 0; i < destItemCount; i++) {
    int curY = listTop + i * (itemH + itemGap) - destScrollOffset;
    if (curY + itemH <= listTop || curY >= listBot) continue;

    bool fullyInside = (curY >= listTop && curY + itemH <= listBot);
    if (fullyInside) {
      gfx->fillRoundRect(itemX, curY, itemW, itemH, 12, 0x1082);
      gfx->drawRoundRect(itemX, curY, itemW, itemH, 12, 0x31A6);
    } else {
      int cy0 = max(curY, listTop);
      int cy1 = min(curY + itemH, listBot);
      if (cy1 > cy0) {
        gfx->fillRect(itemX, cy0, itemW, cy1 - cy0, 0x1082);
        gfx->drawFastVLine(itemX, cy0, cy1 - cy0, 0x31A6);
        gfx->drawFastVLine(itemX + itemW - 1, cy0, cy1 - cy0, 0x31A6);
        if (curY >= listTop) gfx->drawFastHLine(itemX + 1, curY, itemW - 2, 0x31A6);
        if (curY + itemH <= listBot) gfx->drawFastHLine(itemX + 1, curY + itemH - 1, itemW - 2, 0x31A6);
      }
    }

    // 左侧图标（仅当完整落在可视区内时绘制）
    int iconCY = curY + itemH / 2;
    if (iconCY - 12 >= listTop && iconCY + 12 <= listBot) {
      if (destItems[i].type == 0) {
        drawRockstarStar(itemX + 26, iconCY, 11.0f, 4.6f, 0xFDE0, 0xFDE0, 0.4f);
      } else {
        aaDisc(itemX + 26, iconCY - 4, 7.5f, C_CYAN);
        gfx->fillTriangle(itemX + 19, iconCY - 2,
                          itemX + 33, iconCY - 2,
                          itemX + 26, iconCY + 11, C_CYAN);
        aaDisc(itemX + 26, iconCY - 4, 3.0f, C_BLACK);
      }
    }

    // 标题与地址文字（按行边界严格裁剪在 [listTop, listBot] 内）
    bool hasCommute = (destItems[i].commuteMin > 0);
    int textMaxW = hasCommute ? (itemW - 56 - 76) : (itemW - 56 - 28);

    const char *name = destItems[i].name[0] ? destItems[i].name : (isChineseLang ? "未知地点" : "Unknown Location");
    const char *addr = destItems[i].addr[0] ? destItems[i].addr : (isChineseLang ? "轻触规划路线" : "Tap to route");
    if (curY + 6 >= listTop && curY + 26 <= listBot) {
      drawTextUTF8Bold(itemX + 52, curY + 23, name, C_WHITE);
    }
    if (curY + 28 >= listTop && curY + 62 <= listBot) {
      drawTextUTF8Wrap2(itemX + 52, curY + 42, textMaxW, 18, addr, 0x9CF3);
    }

    // 右侧路况耗时徽章或箭头（仅在可视区内绘制）
    int badgeY = curY + (itemH - 32) / 2;
    if (badgeY >= listTop && badgeY + 32 <= listBot) {
      if (hasCommute) {
        char tcBuf[16];
        snprintf(tcBuf, sizeof(tcBuf), "%dm", destItems[i].commuteMin);
        uint16_t tcCol = (destItems[i].trafficStatus >= 2) ? 0xF9A4 : (destItems[i].trafficStatus == 1) ? 0xFDE0 : 0x05E0;
        uint16_t tcBg  = blend565(0x1082, tcCol, 150);
        gfx->fillRoundRect(itemX + itemW - 70, badgeY, 60, 32, 10, tcBg);
        gfx->drawRoundRect(itemX + itemW - 70, badgeY, 60, 32, 10, tcCol);
        smoothDrawText(SF22, tcBuf, itemX + itemW - 40, iconCY, C_WHITE, 1, 1, false);
      } else {
        smoothDrawText(SF22, ">", itemX + itemW - 18, iconCY, 0x6B4D, 1, 1, false);
      }
    }
  }

  // 右侧纤细滚动条指示器（超出可视高度时显示）
  if (maxScr > 0) {
    int trackX = sheetX + sheetW - 10;
    int trackY = listTop + 4;
    int trackH = listViewH - 8;
    gfx->fillRoundRect(trackX, trackY, 4, trackH, 2, 0x2104);
    int totalH = destItemCount * (itemH + itemGap) - itemGap;
    int thumbH = max(24, trackH * listViewH / max(1, totalH));
    int thumbY = trackY + (trackH - thumbH) * destScrollOffset / maxScr;
    gfx->fillRoundRect(trackX, thumbY, 4, thumbH, 2, 0x9CF3);
  }

  // 3. 顶部不透明遮罩 + 紧凑单行标题栏 + 4 个快捷服务按钮
  gfx->fillRoundRect(sheetX, sheetY, sheetW, listTop - sheetY, 22, 0x0841);
  gfx->fillRect(sheetX, sheetY + 22, sheetW, listTop - sheetY - 22, 0x0841);

  // 紧凑单行标题（仅占 30px 高度）
  if (isChineseLang) {
    drawTextUTF8BoldCenter(CX, sheetY + 23, "收藏与沿途查找", C_WHITE);
  } else {
    smoothDrawText(SF22, "FAVORITES & POI", CX, sheetY + 16, C_WHITE, 1, 1, false);
  }

  // 顶部 4 个沿途/周边快捷服务图标栏
  static const char *const qLabelsZh[4] = {"加油站", "服务区", "维修点", "洗手间"};
  static const char *const qLabelsEn[4] = {"GAS", "SVC", "REP", "WC"};
  static const uint16_t qCols[4] = {0xFA60, 0x06BF, 0xFDE0, 0x3E7F};
  const int qY = sheetY + 32;
  const int qW = 84;
  const int qH = 54;
  const int qGap = 8;
  const int qStartX = sheetX + 14;

  for (int k = 0; k < 4; k++) {
    int bx = qStartX + k * (qW + qGap);
    gfx->fillRoundRect(bx, qY, qW, qH, 12, 0x10A2);
    gfx->drawRoundRect(bx, qY, qW, qH, 12, qCols[k]);
    drawQuickPoiIcon(bx + qW / 2, qY + 18, k, qCols[k]);
    if (isChineseLang) {
      drawTextUTF8BoldCenter(bx + qW / 2, qY + 46, qLabelsZh[k], C_WHITE);
    } else {
      smoothDrawText(SF16, qLabelsEn[k], bx + qW / 2, qY + 42, C_WHITE, 1, 1, false);
    }
  }

  // 4. 底部不透明操作提示板块（平顶严实遮罩 + 清晰分割线，独立占 48px 高度）
  const int footerH = sheetY + sheetH - listBot; // 48
  gfx->fillRect(sheetX, listBot, sheetW, footerH - 22, 0x0841);
  gfx->fillRoundRect(sheetX, listBot, sheetW, footerH, 22, 0x0841);
  gfx->fillRect(sheetX, listBot, sheetW, 18, 0x0841); // 补平顶部两角，确保分隔线下方严丝合缝
  gfx->drawFastHLine(sheetX + 16, listBot, sheetW - 32, 0x2945);
  if (isChineseLang) {
    if (inNav) {
      drawTextUTF8Center(CX, listBot + 19, "快捷图标顺路加途经点", 0x9CF3);
      drawTextUTF8Center(CX, listBot + 37, "收藏地点一键换目的地", 0x7BEF);
    } else {
      drawTextUTF8Center(CX, listBot + 19, "轻触地点圆屏直接选路", 0x9CF3);
      drawTextUTF8Center(CX, listBot + 37, "上下滑动查看更多收藏", 0x7BEF);
    }
  } else {
    smoothDrawText(SF12, "TAP PLACE TO PLAN ROUTE", CX, listBot + 14, 0x9CF3, 1, 1, false);
    smoothDrawText(SF12, "SWIPE UP/DOWN TO SCROLL", CX, listBot + 32, 0x7BEF, 1, 1, false);
  }

  // 外框收边
  gfx->drawRoundRect(sheetX, sheetY, sheetW, sheetH, 22, 0x39E7);
}

// 绘制圆屏端路线选择浮层（选择候选路线并一键开始导航）
void drawRoutePickerSheet() {
  if (!routePickerOpen) return;
  unsigned long now = millis();
  if (routePickerErrUntil > 0 && now >= routePickerErrUntil) {
    routePickerOpen = false;
    routePickerErrUntil = 0;
    rpErrMsg[0] = 0;
    return;
  }

  const int sheetW = 384;
  const int sheetH = 356;
  const int sheetX = CX - sheetW / 2;
  const int sheetY = CX - sheetH / 2;

  drawTranslucentRoundRect(sheetX, sheetY, sheetW, sheetH, 22, 0x0000, 242);
  gfx->drawRoundRect(sheetX, sheetY, sheetW, sheetH, 22, C_CYAN);

  // 顶部交通工具胶囊 + 目的地名称
  const char *modeStr = (rpMode == 1) ? (isChineseLang ? "骑行" : "BIKE")
                      : (rpMode == 2) ? (isChineseLang ? "步行" : "WALK")
                                      : (isChineseLang ? "驾车" : "DRIVE");
  uint16_t modeCol = (rpMode == 1) ? 0x06BF : (rpMode == 2) ? 0xFDE0 : 0x3E7F;
  drawTranslucentRoundRect(sheetX + 16, sheetY + 14, 52, 24, 8, modeCol, 150);
  gfx->drawRoundRect(sheetX + 16, sheetY + 14, 52, 24, 8, modeCol);
  if (isChineseLang) {
    drawTextUTF8Center(sheetX + 42, sheetY + 31, modeStr, C_WHITE);
  } else {
    drawAaString(sheetX + 42, sheetY + 26, modeStr, 1.2f, 0.75f, 8.5f, C_WHITE, true);
  }

  drawTextUTF8(sheetX + 76, sheetY + 32, rpDestName[0] ? rpDestName : "目的地", C_WHITE);

  // 关闭按钮
  drawTranslucentCircle(sheetX + sheetW - 26, sheetY + 26, 14, 0x2124, 160);
  gfx->drawCircle(sheetX + sheetW - 26, sheetY + 26, 14, 0x4A69);
  gfx->drawLine(sheetX + sheetW - 30, sheetY + 22, sheetX + sheetW - 22, sheetY + 30, C_WHITE);
  gfx->drawLine(sheetX + sheetW - 22, sheetY + 22, sheetX + sheetW - 30, sheetY + 30, C_WHITE);

  gfx->drawLine(sheetX + 16, sheetY + 46, sheetX + sheetW - 16, sheetY + 46, 0x2945);

  if (routePickerLoading) {
    float pulse = 0.5f + 0.5f * sinf(now * 0.008f);
    aaDisc(CX, sheetY + 150, 8.0f + 4.0f * pulse, C_CYAN);
    char lbuf[64];
    snprintf(lbuf, sizeof(lbuf), "正在按%s模式规划路线...", modeStr);
    drawTextUTF8Center(CX, sheetY + 195, lbuf, C_WHITE);
    return;
  }

  if (rpErrMsg[0]) {
    drawTextUTF8Center(CX, sheetY + 170, rpErrMsg, 0xF9A4);
    return;
  }

  // 渲染 1~3 条候选路线卡片
  const int optW = sheetW - 28;
  const int optH = 62;
  const int optX = sheetX + 14;
  int optStartY = sheetY + 58;
  int cnt = (rpOptCount < MAX_ROUTE_PLAN_OPTS) ? rpOptCount : MAX_ROUTE_PLAN_OPTS;

  for (int i = 0; i < cnt; i++) {
    int cy = optStartY + i * (optH + 8);
    bool sel = (i == rpSelected);
    uint16_t bgCol = sel ? 0x09CE : 0x10A2;
    uint16_t bdCol = sel ? C_CYAN : 0x31A6;
    drawTranslucentRoundRect(optX, cy, optW, optH, 12, bgCol, sel ? 210 : 160);
    gfx->drawRoundRect(optX, cy, optW, optH, 12, bdCol);
    if (sel) gfx->drawRoundRect(optX + 1, cy + 1, optW - 2, optH - 2, 11, bdCol);

    // 左侧路况竖条 (绿/黄/红)
    uint16_t tCol = (rpOpts[i].trafficStatus >= 2) ? 0xF9A4 : (rpOpts[i].trafficStatus == 1) ? 0xFDE0 : 0x05E0;
    gfx->fillRoundRect(optX + 8, cy + 10, 5, optH - 20, 2, tCol);

    // 耗时 + 标签
    char minBuf[24];
    snprintf(minBuf, sizeof(minBuf), "%d min", rpOpts[i].mins);
    drawAaString(optX + 24, cy + 23, minBuf, 2.0f, 1.15f, 13.5f, C_WHITE, false);
    if (rpOpts[i].tag[0]) {
      drawTextUTF8(optX + 128, cy + 27, rpOpts[i].tag, sel ? C_CYAN : 0xAFBD);
    }

    // 里程 + 红绿灯
    char subBuf[48];
    if (rpOpts[i].lights > 0) {
      snprintf(subBuf, sizeof(subBuf), "%s · %d个红绿灯", rpOpts[i].dist, rpOpts[i].lights);
    } else {
      snprintf(subBuf, sizeof(subBuf), "%s", rpOpts[i].dist);
    }
    drawTextUTF8(optX + 24, cy + 50, subBuf, 0x9CF3);

    // 右侧选中标识圆点
    if (sel) {
      aaDisc(optX + optW - 22, cy + optH / 2, 7.0f, C_CYAN);
      aaDisc(optX + optW - 22, cy + optH / 2, 3.0f, C_BLACK);
    } else {
      gfx->drawCircle(optX + optW - 22, cy + optH / 2, 7, 0x4A69);
    }
  }

  // 底部“开始导航”按钮
  const int goW = 220, goH = 44;
  const int goX = CX - goW / 2;
  const int goY = sheetY + sheetH - 58;
  drawTranslucentRoundRect(goX, goY, goW, goH, 22, 0x05E0, 225);
  gfx->drawRoundRect(goX, goY, goW, goH, 22, 0x7FE0);
  if (isChineseLang) {
    drawTextUTF8Center(CX, goY + 29, "开始导航", C_BLACK);
  } else {
    drawAaString(CX, goY + 22, "START NAV", 1.9f, 1.1f, 12.5f, C_BLACK, true);
  }
}

// ============ 参考图时钟主页 HUD 组件 ============
extern int8_t phoneBatPct;   // 手机电量（App 通过 BLE 上报），-1 未知
extern bool   phoneBatChg;
extern int    batPct;       // 圆屏自身电量，-1 未知
extern bool   batChg;

// 顶部绿色电池胶囊（居中）：显示圆屏自身电池的真实电量（batPct/batChg，由 batPoll 实时采样）
static void drawHomeBattery() {
  int pct = batPct;
  bool chg = batChg;
  if (pct > 100) pct = 100;
  bool known = pct >= 0;

  const int BW = 58, BH = 28;
  int bx = CX - BW / 2, by = 20;
  uint16_t fill = !known ? 0x4208 : chg ? 0x4E3B : (pct >= 20 ? 0x5FD0 : 0xFD80);
  gfx->fillRoundRect(bx, by, BW, BH, 8, fill);
  gfx->fillRoundRect(bx + BW, by + 9, 5, 10, 2, fill);

  const int innerX = bx + 4, innerY = by + 5, innerW = BW - 8, innerH = BH - 10;
  char bc[8];
  if (!known) {
    snprintf(bc, sizeof(bc), "--");
    smoothDrawTextOutlined(SF16, bc, CX, by + 6, C_WHITE, C_BLACK, 1, 0, 1);
    return;
  }
  // 未充满部分（右侧深色块）按真实比例绘制：剩余 = 100 - pct
  int restW = innerW * (100 - pct) / 100;
  int fillW = innerW - restW;
  if (restW > 0) gfx->fillRoundRect(innerX + fillW, innerY, restW, innerH, 3, 0x0841);

  snprintf(bc, sizeof(bc), "%d", pct);
  int tw = smoothMeasureWidth(SF16, bc, false);
  if (fillW >= tw + 6) {
    // 数字居中在已填充的绿色区域内（深色字）
    smoothDrawText(SF16, bc, innerX + (fillW - tw) / 2, by + 6, C_BLACK, 0, 0, false);
  } else {
    // 低电量：填充区放不下数字，数字居中整个胶囊（白字黑描边，压在深色块上也清晰）
    smoothDrawTextOutlined(SF16, bc, CX, by + 6, C_WHITE, C_BLACK, 1, 0, 1);
  }
}

// 时钟数字跳动修正：每个字符按固定槽位绘制，避免 1 与 0/8 等字宽不同导致整串左右跳动
static inline void drawClockGlyphFixed(char c, int slotLeft, int slotW, int topY) {
  uint8_t u = (uint8_t)c;
  int idx = (u >= 0x20 && u <= 0x7E) ? (int)(u - 0x20) : 0;
  const SmoothGlyph &g = SF76.glyphs[idx];
  if (g.w == 0) return;
  char one[2] = {c, 0};
  // 按字形实际像素宽度居中，而不是按 xAdv 居中，进一步消除“1”偏左的细微软移
  int penX = slotLeft + (slotW - (int)g.w) / 2 - g.xOff;
  smoothDrawTextOutlined(SF76, one, penX, topY, C_WHITE, C_BLACK, 0, 0, 2);
}

static inline void drawClockFixed(const char *s, int cx, int topY) {
  const int digitSlot = 50;   // SF76 数字最大 xAdv（'4'）留 2px 余量
  const int colonSlot = 28;   // 冒号固定槽位，仅用于占位，不随数字变化
  int left = cx - (6 * digitSlot + 2 * colonSlot) / 2;
  for (int i = 0; i < 8; i++) {
    int w = (s[i] == ':') ? colonSlot : digitSlot;
    drawClockGlyphFixed(s[i], left, w, topY);
    left += w;
  }
}

// 待机主页面完整重绘
void drawWaiting(int st) {
  waitSt = st;
  if (sliding) return;

  if (page == 2) { onWaitScreen = false; musicDirty = true; return; }
  if (page == 1) { onWaitScreen = false; settingsDirty = true; return; }
  if (page == 3) { onWaitScreen = false; leanDirty = true; return; }
  if (page == 4) { onWaitScreen = false; return; }

  onWaitScreen = true;

  // 1. 背景：导航中保留原版地图；待机主页用 MX-5 落日插画壁纸
  if (inNav) drawThemedMapBackground();
  else drawHomeWallpaper();

  // 1.5 READY 时叠加插画动画；NO LINK 时内部直接返回，只留静态第一帧
  if (!inNav) homeAnimOverlay();

  // 2. 顶部绿色电池胶囊（手机电量，居中）
  drawHomeBattery();

  // 3. READY / NO LINK / LINK LOST 状态（电池下方，带圆点）
  const int statY = 66;
  if (st == WAIT_READY || (bleConnected && bleAuthed)) {
    aaDisc((float)(CX - 44), (float)statY, 4.2f, 0x760D);
    smoothDrawTextOutlined(SF16, "READY", CX + 6, statY - 6, C_WHITE, C_BLACK, 1, 0, 1);
  } else if (st == WAIT_NOLINK || !bleConnected) {
    aaDisc((float)(CX - 52), (float)statY, 4.2f, 0x9CD3);
    smoothDrawTextOutlined(SF16, "NO LINK", CX + 6, statY - 6, C_WHITE, C_BLACK, 1, 0, 1);
  } else {
    aaDisc((float)(CX - 60), (float)statY, 4.2f, C_RED);
    smoothDrawTextOutlined(SF16, "LINK LOST", CX + 6, statY - 6, C_WHITE, C_BLACK, 1, 0, 1);
  }

  // 4. 白字黑描边大时钟 HH:MM:SS（含秒，参考图布局）
  time_t nowSec = time(NULL);
  struct tm *tmv = localtime(&nowSec);
  int hour = tmv ? tmv->tm_hour  : 19;
  int min  = tmv ? tmv->tm_min   : 14;
  int sec  = tmv ? tmv->tm_sec   : 20;
  int mon  = tmv ? (tmv->tm_mon + 1) : 11;
  int mday = tmv ? tmv->tm_mday  : 24;
  int wday = tmv ? tmv->tm_wday  : 2;
  char clockBuf[16];
  snprintf(clockBuf, sizeof(clockBuf), "%02d:%02d:%02d", hour, min, sec);
  drawClockFixed(clockBuf, CX, 92);

  // 5. 无框日期 "TUE  11/24"（白字黑描边，透出壁纸橙色；星期与日期之间留明显间隔）
  const char *wdayStr = getWdayStr(wday);
  char dateNumBuf[16];
  snprintf(dateNumBuf, sizeof(dateNumBuf), "%02d/%02d", mon, mday);
  const int dateGap = 12;
  int ww = smoothMeasureWidth(SF22, wdayStr, false);
  int nw = smoothMeasureWidth(SF22, dateNumBuf, false);
  int dw = ww + dateGap + nw;
  int dateLeft = CX - dw / 2;
  smoothDrawTextOutlined(SF22, wdayStr, dateLeft + ww / 2, 178, C_WHITE, C_BLACK, 1, 0, 1);
  smoothDrawTextOutlined(SF22, dateNumBuf, dateLeft + ww + dateGap + nw / 2, 178, C_WHITE, C_BLACK, 1, 0, 1);

  // 7. 居中星星收藏按钮（参考图：浅蓝填充 + 白描边五角星）
  const int btnCY = 224;
  drawRockstarStar(CX, btnCY, 19, 8, 0x6DCF, C_WHITE, 2.4f);
  smoothDrawTextOutlined(SF16, "FAVORITES", CX, btnCY + 28, C_WHITE, C_BLACK, 1, 0, 1);

  // 5. 如果用户点击打开了目的地抽屉或路线选择浮层，则覆盖绘制
  if (destSheetOpen) {
    drawDestinationsSheet();
  }
  if (routePickerOpen) {
    drawRoutePickerSheet();
  }

  // 6. 底部页面指示点
  drawPageDots();
  destBgSynced = false;
  needFlush = true;
}

// 刷新当前页面辅助函数（兼容待机与导航/巡航态）
static inline void refreshOverlayPage() {
  if (inNav) navDirty = true;
  else if (page == 0) drawWaiting(waitSt);
}

// 收藏抽屉滚动极速重绘：待机态免重画背景/大时钟 + 异步推屏，消除滑动卡顿
static inline void refreshDestSheetScroll() {
  if (inNav) {
    navDirty = true;
    return;
  }
  if (page != 0 || !destSheetOpen) return;
  if (!destBgSynced && fbBuf[0] && fbBuf[1]) {
    // 等待上一帧推屏完成后立即归还 flushDone 信号量，严防死锁
    if (flushDone && xSemaphoreTake(flushDone, pdMS_TO_TICKS(100)) == pdTRUE) {
      xSemaphoreGive(flushDone);
    }
    memcpy(fbBuf[fbCur], fbBuf[fbCur ^ 1], (size_t)LCD_WIDTH * LCD_HEIGHT * 2);
    destBgSynced = true;
  }
  drawDestinationsSheet();
  drawPageDots();
  frameIsMap = true; // 走 flushAsync() 异步推屏，不阻塞触摸采样
  needFlush = true;
}

// 圆屏选路浮层点击处理（待机/巡航/导航通用）
inline bool routePickerTap(int x, int y) {
  if (!routePickerOpen) return false;
  const int sheetW = 384;
  const int sheetH = 356;
  const int sheetX = CX - sheetW / 2;
  const int sheetY = CX - sheetH / 2;

  // 点击右上角关闭按钮或外部空白区域：取消选路
  int closeX = sheetX + sheetW - 26;
  int closeY = sheetY + 26;
  if ((x - closeX) * (x - closeX) + (y - closeY) * (y - closeY) <= 26 * 26 ||
      x < sheetX || x > sheetX + sheetW || y < sheetY || y > sheetY + sheetH) {
    routePickerOpen = false;
    routePickerLoading = false;
    routePickerErrUntil = 0;
    rpErrMsg[0] = 0;
    if (bleConnected) pendingEvt = "T,RP_CANCEL";
    CompanionMode::startVibration(45, 18);
    refreshOverlayPage();
    return true;
  }

  if (routePickerLoading || rpErrMsg[0]) return true;

  // 检查点击候选路线项
  const int optW = sheetW - 28;
  const int optH = 62;
  const int optX = sheetX + 14;
  int optStartY = sheetY + 58;
  int cnt = (rpOptCount < MAX_ROUTE_PLAN_OPTS) ? rpOptCount : MAX_ROUTE_PLAN_OPTS;
  for (int i = 0; i < cnt; i++) {
    int cy = optStartY + i * (optH + 8);
    if (x >= optX && x <= optX + optW && y >= cy && y <= cy + optH) {
      rpSelected = i;
      CompanionMode::startVibration(50, 20);
      refreshOverlayPage();
      return true;
    }
  }

  // 检查点击底部“开始导航”按钮
  const int goW = 220, goH = 44;
  const int goX = CX - goW / 2;
  const int goY = sheetY + sheetH - 58;
  if (x >= goX - 10 && x <= goX + goW + 10 && y >= goY - 8 && y <= goY + goH + 8 && cnt > 0) {
    CompanionMode::startVibration(80, 35);
    routePickerOpen = false;
    routePickerLoading = false;
    if (bleConnected) {
      pendingEvt = String("T,RP_GO,") + rpSelected;
    }
    refreshOverlayPage();
    return true;
  }

  return true;
}

// 收藏与沿途快捷服务抽屉点击处理（待机/巡航/导航通用）
inline bool destSheetTap(int x, int y) {
  if (!destSheetOpen) return false;
  const int sheetW = 388;
  const int sheetH = 374;
  const int sheetX = CX - sheetW / 2;
  const int sheetY = 60;
  const int listTop = sheetY + 92;
  const int listBot = listTop + 234;

  // 点击外侧顶部居中关闭按钮（放大热区半径 44）或卡片外部任意区域：关闭浮层
  int closeX = CX;
  int closeY = 30;
  if ((x - closeX) * (x - closeX) + (y - closeY) * (y - closeY) <= 44 * 44 ||
      x < sheetX || x > sheetX + sheetW || y < sheetY || y > sheetY + sheetH) {
    destSheetOpen = false;
    CompanionMode::startVibration(45, 18);
    refreshOverlayPage();
    return true;
  }

  // 1. 检查是否点击顶部 4 个沿途/周边快捷服务图标
  static const char *const qCmds[4] = {"T,Q,GAS", "T,Q,SVC", "T,Q,REP", "T,Q,WC"};
  static const char *const qTipZh[4] = {"正在查找顺路加油站...", "正在查找顺路服务区...", "正在查找附近维修点...", "正在查找附近洗手间..."};
  const int qY = sheetY + 32;
  const int qW = 84;
  const int qH = 54;
  const int qGap = 8;
  const int qStartX = sheetX + 14;
  for (int k = 0; k < 4; k++) {
    int bx = qStartX + k * (qW + qGap);
    if (x >= bx && x <= bx + qW && y >= qY && y <= qY + qH) {
      CompanionMode::startVibration(65, 25);
      destSheetOpen = false;
      navStarUntil = 0;
      alongPoi.active = false;
      alongPoi.status = 0;
      alongPoi.detourM = 0;
      alongPoi.distM = 0;
      strncpy(alongPoi.name, qTipZh[k], sizeof(alongPoi.name) - 1);
      alongPoi.name[sizeof(alongPoi.name) - 1] = 0;
      alongPoi.expireAt = millis() + 6500;
      alongSearchRequested = true;
      alongSearching = true;
      alongSearchUntil = millis() + 6500;
      if (bleConnected) pendingEvt = qCmds[k];
      refreshOverlayPage();
      return true;
    }
  }

  // 2. 检查是否点击可滚动收藏地点项（仅在可视列表区域内生效）
  if (y >= listTop && y <= listBot) {
    const int itemW = sheetW - 32;
    const int itemH = 74;
    const int itemGap = 6;
    const int itemX = sheetX + 14;
    for (int i = 0; i < destItemCount; i++) {
      int curY = listTop + i * (itemH + itemGap) - destScrollOffset;
      if (x >= itemX && x <= itemX + itemW && y >= curY && y <= curY + itemH) {
        CompanionMode::startVibration(65, 28);
        destSheetOpen = false;
        navStarUntil = 0;
        if (bleConnected) {
          strncpy(rpDestName, destItems[i].name[0] ? destItems[i].name : "目的地", sizeof(rpDestName) - 1);
          rpDestName[sizeof(rpDestName) - 1] = 0;
          rpOptCount = 0;
          rpSelected = 0;
          rpErrMsg[0] = 0;
          routePickerErrUntil = 0;
          routePickerOpen = true;
          routePickerLoading = true;
          pendingEvt = String("T,DEST_GO,") + i;
        }
        refreshOverlayPage();
        return true;
      }
    }
  }
  return true;
}

// 待机主页面点击处理 (在 TouchInput 中路由)
inline bool waitingScreenTap(int x, int y) {
  if (page != 0 || inNav) return false;
  if (routePickerOpen) return routePickerTap(x, y);
  if (destSheetOpen) return destSheetTap(x, y);

  // 未展开浮层时：检查是否点击了收藏按钮 (CX=233, btnCY=224, 半径 40)
  int dx = x - CX;
  int dy = y - 224;
  if (dx * dx + dy * dy <= 40 * 40) {
    CompanionMode::startVibration(50, 20);
    destScrollOffset = 0;
    destSheetOpen = true;
    if (bleConnected) {
      pendingEvt = "T,DEST_Q";
    }
    drawWaiting(waitSt);
    return true;
  }

  // 需求 2：圆屏已连接 app 的情况下，在圆屏首页点击空白区域可进入巡航模式
  if (bleConnected && bleAuthed) {
    int distSq = (x - CX) * (x - CX) + (y - CX) * (y - CX);
    if (distSq <= 210 * 210) {
      CompanionMode::startVibration(70, 30);
      pendingEvt = "T,CRUISE";
      return true;
    }
  }

  return false;
}
