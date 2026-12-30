#pragma once
#include <Arduino.h>

// ================= 2.5D 透视地图 & 路线两侧 3D 建筑引擎 =================
// 依赖 MapEngine.h 中已定义的:
//   gfx, LCD_WIDTH, LCD_HEIGHT, CX, C_BLACK, C_WHITE,
//   RM, rasW, rasH, rasBW, rasX0, rasY0, rasMpp, rasHasPal, rasterValid,
//   rasterBackValid, rasterBackHeader, rasterBackBuf,
//   routeN, routeX, routeY, routeFrame, routeCurv, routeCum, routeProg,
//   ghostN, ghostX, ghostY, ghostFrame,
//   trafN, trafA, trafB, trafS,
//   lightN, lightX, lightY, lightU, lightDist,
//   mapCamN, mapCamX, mapCamY, mapCamFrame, camPx, camPy, camShown,
//   posFrame, nightOn, TH, blendF, rasRgbSpread, sampleRasterIdxSafe,
//   sampleRasterBilinear, viceAAQuad, mapPolyline, aaDisc, drawTrafficLight,
//   printOutlined, obsAdd, routeUAt, routePt, CURVE_COL, ROUTE_WEATHER

#define BLD3D_MAX_BYTES  (64 * 1024)
#define BLD3D_MAX_ITEMS  800
#define BLD3D_MAX_VERTS  8192

struct Bld3DItem {
  int16_t minx, miny, maxx, maxy;
  uint8_t heightM;
  uint8_t nVerts;
  uint16_t vOffset;
};

static Bld3DItem *bld3dItems = nullptr;
static int16_t   *bld3dVerts = nullptr;  // 成对存储 (vx, vy)，相对 bld3dOx, bld3dOy
static int        bld3dN     = 0;
static int        bld3dFrame = -1;
static int32_t    bld3dOx    = 0;
static int32_t    bld3dOy    = 0;
static bool       bld3dValid = false;

void map3dInit() {
  if (!bld3dItems) bld3dItems = (Bld3DItem *)ps_malloc(sizeof(Bld3DItem) * BLD3D_MAX_ITEMS);
  if (!bld3dVerts) bld3dVerts = (int16_t *)ps_malloc(sizeof(int16_t) * 2 * BLD3D_MAX_VERTS);
}

void parseBld3D(const uint8_t *p, uint32_t len) {
  bld3dValid = false;
  bld3dN = 0;
  if (!bld3dItems || !bld3dVerts || !p || len < 12) return;
  if (len >= 10 && p[0] == 'Z' && p[1] == 'B' && p[2] == 'L' && p[3] == 'D') {
    uint32_t rawLen = (uint32_t)p[4] | ((uint32_t)p[5] << 8) | ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24);
    if (rawLen < 12 || rawLen > RASTER_MAX_BYTES || !rasterUnpackBuf) return;
    if (!viceInflater) viceInflater = (tinfl_decompressor *)malloc(sizeof(tinfl_decompressor));
    if (!viceInflater) return;
    tinfl_init(viceInflater);
    size_t inBytes = len - 8, outBytes = rawLen;
    tinfl_status status = tinfl_decompress(viceInflater, p + 8, &inBytes,
        rasterUnpackBuf, rasterUnpackBuf, &outBytes,
        TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    if (status != TINFL_STATUS_DONE || inBytes != len - 8 || outBytes != rawLen) return;
    p = rasterUnpackBuf;
    len = rawLen;
  }
  int frame = (int)(p[0] | (p[1] << 8));
  int32_t ox = (int32_t)((uint32_t)p[2] | ((uint32_t)p[3] << 8) | ((uint32_t)p[4] << 16) | ((uint32_t)p[5] << 24));
  int32_t oy = (int32_t)((uint32_t)p[6] | ((uint32_t)p[7] << 8) | ((uint32_t)p[8] << 16) | ((uint32_t)p[9] << 24));
  int count  = (int)(p[10] | (p[11] << 8));
  if (count <= 0) {
    bld3dFrame = frame; bld3dOx = ox; bld3dOy = oy; bld3dValid = true;
    return;
  }
  uint32_t pos = 12;
  int outN = 0;
  int vPos = 0;
  for (int i = 0; i < count && outN < BLD3D_MAX_ITEMS; i++) {
    if (pos + 10 > len) break;
    int16_t minx = (int16_t)(p[pos] | (p[pos + 1] << 8));
    int16_t miny = (int16_t)(p[pos + 2] | (p[pos + 3] << 8));
    int16_t maxx = (int16_t)(p[pos + 4] | (p[pos + 5] << 8));
    int16_t maxy = (int16_t)(p[pos + 6] | (p[pos + 7] << 8));
    uint8_t hM   = p[pos + 8];
    uint8_t nv   = p[pos + 9];
    pos += 10;
    if (nv < 3 || nv > 20 || pos + (uint32_t)nv * 4 > len) break;
    if (vPos + nv > BLD3D_MAX_VERTS) break;
    Bld3DItem &it = bld3dItems[outN];
    it.minx = minx; it.miny = miny; it.maxx = maxx; it.maxy = maxy;
    it.heightM = hM; it.nVerts = nv; it.vOffset = (uint16_t)vPos;
    for (int k = 0; k < nv; k++) {
      bld3dVerts[2 * (vPos + k)]     = (int16_t)(p[pos] | (p[pos + 1] << 8));
      bld3dVerts[2 * (vPos + k) + 1] = (int16_t)(p[pos + 2] | (p[pos + 3] << 8));
      pos += 4;
    }
    vPos += nv;
    outN++;
  }
  bld3dN = outN;
  bld3dFrame = frame;
  bld3dOx = ox;
  bld3dOy = oy;
  bld3dValid = true;
}

// ================= 标准物理 3D 针孔追尾相机 =================
struct Cam3D {
  float cx, cy, sc, cs, sn;
  float pitchDeg;
  float tiltT;
  float bldgScale;
  float camF;
  float py3d;
  float sinP;
  float cosP;
  float camDist;
  float camBack;
  float camHeight;
  float horizonY;
  float nearZ;
  float localScale;

  void setup(float _cx, float _cy, float _sc, float _cs, float _sn, float _pitchDeg) {
    cx = _cx; cy = _cy; sc = _sc; cs = _cs; sn = _sn;
    pitchDeg  = constrain(_pitchDeg, 20.0f, 90.0f);
    tiltT     = constrain((90.0f - pitchDeg) / 70.0f, 0.0f, 1.0f);
    camF      = (LCD_HEIGHT > 300) ? 360.0f : (LCD_HEIGHT * 0.78f);
    float basePy = (LCD_HEIGHT > 300) ? (float)MAP_PY : (LCD_HEIGHT * 0.56f);
    float lowPy  = (LCD_HEIGHT > 300) ? 316.0f : (LCD_HEIGHT * 0.68f);
    py3d      = basePy + (lowPy - basePy) * tiltT;
    float pRad = pitchDeg * ((float)M_PI / 180.0f);
    sinP      = sinf(pRad);
    cosP      = cosf(pRad);
    float zoomBoost = 1.0f + 1.60f * tiltT * tiltT;
    localScale = sc * zoomBoost;
    camDist   = camF / localScale;
    camBack   = camDist * cosP;
    camHeight = camDist * sinP;
    horizonY  = py3d - camF * (sinP / fmaxf(cosP, 0.001f));
    nearZ     = fmaxf(8.0f, camDist * 0.08f);
    bldgScale = 1.45f * sinf(tiltT * 1.5707963f);
  }

  // 世界坐标 (wx, wy) -> 车头平面坐标 (rx 右, ry 前)
  inline void worldToCam(float wx, float wy, float &rx, float &ry) const {
    float dx = wx - cx, dy = wy - cy;
    rx = dx * cs - dy * sn;
    ry = dx * sn + dy * cs;
  }

  // 车头平面坐标 (rx, ry) + 高度 z(米) -> 屏幕坐标 (sx, sy) 与透视比例 s
  inline bool projectCam(float rx, float ry, float z, float &sx, float &sy, float &sOut) const {
    float vy = ry + camBack;
    float vz = z - camHeight;
    float zc = vy * cosP - vz * sinP;
    if (zc < nearZ) return false;
    float yc = vy * sinP + vz * cosP;
    float s = camF / zc;
    sx = CX + rx * s;
    sy = py3d - yc * s;
    sOut = s;
    return true;
  }

  inline bool projectWorld(float wx, float wy, float z, float &sx, float &sy, float &sOut) const {
    float rx, ry;
    worldToCam(wx, wy, rx, ry);
    return projectCam(rx, ry, z, sx, sy, sOut);
  }

  // 对跨越近裁剪面 zc == nearZ 的地面线段 (z=0) 做精确裁剪并投影
  inline bool clipAndProjectWorldSeg(float wx0, float wy0, float wx1, float wy1,
                                     float &sx0, float &sy0, float &s0,
                                     float &sx1, float &sy1, float &s1) const {
    float rx0, ry0, rx1, ry1;
    worldToCam(wx0, wy0, rx0, ry0);
    worldToCam(wx1, wy1, rx1, ry1);
    float zc0 = (ry0 + camBack) * cosP + camHeight * sinP;
    float zc1 = (ry1 + camBack) * cosP + camHeight * sinP;
    if (zc0 < nearZ && zc1 < nearZ) return false;
    if (zc0 < nearZ) {
      float t = (nearZ - zc0) / (zc1 - zc0);
      rx0 += (rx1 - rx0) * t;
      ry0 += (ry1 - ry0) * t;
      zc0 = nearZ;
    } else if (zc1 < nearZ) {
      float t = (nearZ - zc1) / (zc0 - zc1);
      rx1 += (rx0 - rx1) * t;
      ry1 += (ry0 - ry1) * t;
      zc1 = nearZ;
    }
    float yc0 = (ry0 + camBack) * sinP - camHeight * cosP;
    float yc1 = (ry1 + camBack) * sinP - camHeight * cosP;
    s0 = camF / zc0;
    sx0 = CX + rx0 * s0;
    sy0 = py3d - yc0 * s0;
    s1 = camF / zc1;
    sx1 = CX + rx1 * s1;
    sy1 = py3d - yc1 * s1;
    return true;
  }
};

static Cam3D cam3d;

// ================= 2.5D 透视底图光栅化（双核并行） =================
__attribute__((optimize("O3")))
void raster3DRows(int y0, int y1, int step) {
  uint16_t *fb = RM.fb;
  const uint16_t *pal = RM.pal;
  if (!fb) return;
  if (step < 1) step = 1;

  const float R = CX - 2.0f;
  const float horY = cam3d.horizonY;
  const int   horYi = (int)horY;
  const float invMpp = 1.0f / rasMpp;
  const float sinP = cam3d.sinP, cosP = cam3d.cosP;
  const float cx = cam3d.cx, cy = cam3d.cy;
  const float cs = cam3d.cs, sn = cam3d.sn;
  const float camH = cam3d.camHeight, camBack = cam3d.camBack, camF = cam3d.camF, py3d = cam3d.py3d;

  const bool useVice = rasterViceValid && (rasterVice != nullptr);
  const bool canUseBack = !useVice && rasterBackValid && (rasterBackHeader.frame == rasterFrame);
  int32_t backDx = 0, backDy = 0;
  if (canUseBack) {
    backDx = rasX0 - rasterBackHeader.x0;
    backDy = rasterBackHeader.y0 - rasY0;
  }
  const int32_t fBW = rasBW;
  const int32_t fLimU = rasW - 2, fLimV = rasH - 2;
  const uint8_t *fBuf = rasterBuf;
  const uint16_t *vBuf = rasterVice;
  const bool allowSmooth = !rasHasPal && !RM.pix2;

  // 多主题对齐的天空与雾效配色
  uint16_t skyTop, skyBot;
  const int st = styleIdx();
  if (st == 0) { // 经典原版
    skyTop = nightOn ? 0x0842 : 0x9E5E;
    skyBot = nightOn ? 0x18E5 : 0xEF7F;
  } else if (st == 1) { // 罪恶都市
    skyTop = nightOn ? 0x1805 : 0xD41B;
    skyBot = nightOn ? 0x386B : 0xF5B9;
  } else if (st == 5) { // 极简黑白
    skyTop = nightOn ? 0x0841 : 0xDEFB;
    skyBot = nightOn ? 0x18C3 : 0xF7DF;
  } else {
    skyTop = nightOn ? 0x0841 : blendF(TH.block, C_WHITE, 120);
    skyBot = nightOn ? blendF(TH.block, C_BLACK, 120) : TH.block;
  }
  const uint16_t fogCol = skyBot;
  const float fogSpan = 42.0f * cam3d.tiltT;

  for (int y = y0; y < y1; y += step) {
    if (y < 0 || y >= LCD_HEIGHT) continue;
    float dyc = y + 0.5f - CX;
    if (fabsf(dyc) >= R) continue;
    float half = sqrtf(R * R - dyc * dyc);
    int xa = max(0, (int)(CX - half)), xb = min(LCD_WIDTH - 1, (int)(CX + half));
    uint16_t *row = fb + y * LCD_WIDTH;

    if (horYi >= 0 && y <= horYi) {
      int alpha = (horYi > 0) ? (y * 255 / horYi) : 255;
      if (alpha < 0) alpha = 0; else if (alpha > 255) alpha = 255;
      uint16_t skyC = blendF(skyTop, skyBot, (uint8_t)alpha);
      fbFillSpan(row, xa, xb, skyC);
      continue;
    }

    float dyh = (y + 0.5f) - horY;
    float uy = (py3d - (y + 0.5f)) / camF;
    float denom = sinP - uy * cosP;
    if (denom <= 1e-4f) {
      for (int x = xa; x <= xb; x++) row[x] = fogCol;
      continue;
    }
    float vy = camH * (cosP + uy * sinP) / denom;
    float ry = vy - camBack;
    float zc = vy * cosP + camH * sinP;
    float mppRow = zc / camF;

    float rx0 = (xa + 0.5f - CX) * mppRow;
    float dx0 = rx0 * cs + ry * sn;
    float dy0 = -rx0 * sn + ry * cs;
    float u0 = (cx + dx0 - rasX0) * invMpp;
    float v0 = (rasY0 - (cy + dy0)) * invMpp;

    float du = (mppRow * cs) * invMpp;
    float dv = (mppRow * sn) * invMpp;
    int32_t U = (int32_t)(u0 * 65536.0f);
    int32_t V = (int32_t)(v0 * 65536.0f);
    int32_t DU = (int32_t)(du * 65536.0f);
    int32_t DV = (int32_t)(dv * 65536.0f);

    float pxPerSrc = rasMpp / fmaxf(mppRow, 1e-4f);
    bool useBilinear = (dyh > 36.0f) || (pxPerSrc >= 0.75f);
    bool useSmoothRow = allowSmooth && useBilinear && (pxPerSrc >= 0.85f);
    int32_t edgeGain = useSmoothRow ? (int32_t)(fminf(pxPerSrc, 16.0f) * (256.0f / 1.15f)) : 0;
    int fogAlpha = 0;
    if (fogSpan > 1.0f && dyh < fogSpan) {
      fogAlpha = (int)((fogSpan - dyh) * (230.0f / fogSpan));
      if (fogAlpha > 230) fogAlpha = 230;
    }

    for (int x = xa; x <= xb; x++) {
      int32_t ui = U >> 16, vi = V >> 16;
      uint16_t col;
      if (useVice) {
        if ((uint32_t)ui < (uint32_t)rasW && (uint32_t)vi < (uint32_t)rasH) {
          uint32_t k = ((uint32_t)((vi >> 4) * fBW + (ui >> 4)) << 8) | ((vi & 15) << 4) | (ui & 15);
          col = pal[(vBuf[k] >> 14) & 3];
        } else {
          col = pal[0];
        }
      } else if (useBilinear && (uint32_t)ui < (uint32_t)fLimU && (uint32_t)vi < (uint32_t)fLimV) {
        uint32_t k00 = ((uint32_t)((vi >> 4) * fBW + (ui >> 4)) << 8) | ((vi & 15) << 4) | (ui & 15);
        uint32_t k10 = ((ui & 15) != 15) ? k00 + 1 : k00 + 241;
        uint32_t k01 = ((vi & 15) != 15) ? k00 + 16 : k00 + (uint32_t)fBW * 256 - 240;
        uint32_t k11 = ((vi & 15) != 15) ? k10 + 16 : k10 + (uint32_t)fBW * 256 - 240;
        uint8_t i00 = (k00 & 1) ? (fBuf[k00 >> 1] >> 4) : (fBuf[k00 >> 1] & 15);
        uint8_t i10 = (k10 & 1) ? (fBuf[k10 >> 1] >> 4) : (fBuf[k10 >> 1] & 15);
        uint8_t i01 = (k01 & 1) ? (fBuf[k01 >> 1] >> 4) : (fBuf[k01 >> 1] & 15);
        uint8_t i11 = (k11 & 1) ? (fBuf[k11 >> 1] >> 4) : (fBuf[k11 >> 1] & 15);
        if (i00 == i10 && i00 == i01 && i00 == i11) {
          col = pal[i00];
        } else {
          uint32_t ax = (U >> 11) & 31, ay = (V >> 11) & 31;
          if (!useSmoothRow || ui < 1 || vi < 1 ||
              !trySmoothEdgeFast(fBuf, fBW, ui, vi, i00, i10, i01, i11, ax, ay, pal, edgeGain, col)) {
            uint32_t c00 = rasRgbSpread(pal[i00]), c10 = rasRgbSpread(pal[i10]);
            uint32_t c01 = rasRgbSpread(pal[i01]), c11 = rasRgbSpread(pal[i11]);
            uint32_t top = ((c00 * (32 - ax) + c10 * ax) >> 5) & 0x07E0F81Fu;
            uint32_t bot = ((c01 * (32 - ax) + c11 * ax) >> 5) & 0x07E0F81Fu;
            uint32_t mm  = ((top * (32 - ay) + bot * ay) >> 5) & 0x07E0F81Fu;
            col = (uint16_t)(mm | (mm >> 16));
          }
        }
      } else {
        if ((uint32_t)ui < (uint32_t)rasW && (uint32_t)vi < (uint32_t)rasH) {
          uint32_t k = ((uint32_t)((vi >> 4) * fBW + (ui >> 4)) << 8) | ((vi & 15) << 4) | (ui & 15);
          uint8_t idx = (k & 1) ? (fBuf[k >> 1] >> 4) : (fBuf[k >> 1] & 15);
          col = pal[idx];
        } else if (canUseBack) {
          bool usedBack = false;
          int32_t bu = ui + (int32_t)lroundf((float)backDx * invMpp);
          int32_t bv = vi + (int32_t)lroundf((float)backDy * invMpp);
          uint8_t idx = sampleRasterIdxSafe(ui, vi, true, bu, bv, usedBack);
          col = (usedBack && RM.backHasPal) ? RM.backPal[idx] : pal[idx];
        } else {
          col = pal[0];
        }
      }
      if (fogAlpha > 0) col = blendF(col, fogCol, (uint8_t)fogAlpha);
      row[x] = col;
      U += DU; V += DV;
    }
  }
}

// ================= 纯整数快速凸多边形填充（圆形视口裁剪） =================
__attribute__((optimize("O3")))
static inline void fillConvexPoly3D(uint16_t *fb, const float *xs, const float *ys, int n, uint16_t color) {
  if (!fb || n < 3) return;
  float ymin = ys[0], ymax = ys[0];
  for (int i = 1; i < n; i++) {
    if (ys[i] < ymin) ymin = ys[i];
    if (ys[i] > ymax) ymax = ys[i];
  }
  int y0 = max(0, (int)ceilf(ymin - 0.5f));
  int y1 = min(LCD_HEIGHT - 1, (int)floorf(ymax - 0.5f));
  if (y0 > y1) return;

  const float R = CX - 2.0f;
  const float R2 = R * R;

  for (int y = y0; y <= y1; y++) {
    float dyc = (y + 0.5f) - CX;
    float rem = R2 - dyc * dyc;
    if (rem <= 0.0f) continue;
    float half = sqrtf(rem);
    int cxa = max(0, (int)ceilf(CX - half));
    int cxb = min(LCD_WIDTH - 1, (int)floorf(CX + half));

    float fy = y + 0.5f;
    float xl = 1e9f, xr = -1e9f;
    for (int i = 0; i < n; i++) {
      int j = (i + 1 == n) ? 0 : i + 1;
      float yA = ys[i], yB = ys[j];
      if ((yA <= fy && yB > fy) || (yB <= fy && yA > fy)) {
        float x = xs[i] + (fy - yA) * (xs[j] - xs[i]) / (yB - yA);
        if (x < xl) xl = x;
        if (x > xr) xr = x;
      }
    }
    if (xl < xr) {
      uint16_t *row = fb + y * LCD_WIDTH;
      int pL = (int)floorf(xl);
      int pR = (int)floorf(xr);
      if (pL == pR) {
        if (pL >= cxa && pL <= cxb) {
          int alpha = (int)((xr - xl) * 256.0f + 0.5f);
          if (alpha > 0) row[pL] = (alpha >= 256) ? color : blendF(row[pL], color, (uint32_t)alpha);
        }
      } else {
        if (pL >= cxa && pL <= cxb) {
          int alphaL = (int)(((float)(pL + 1) - xl) * 256.0f + 0.5f);
          if (alphaL > 0) row[pL] = (alphaL >= 256) ? color : blendF(row[pL], color, (uint32_t)alphaL);
        }
        int solidL = max(cxa, pL + 1);
        int solidR = min(cxb, pR - 1);
        if (solidR >= solidL) fbFillSpan(row, solidL, solidR, color);
        if (pR >= cxa && pR <= cxb) {
          int alphaR = (int)((xr - (float)pR) * 256.0f + 0.5f);
          if (alphaR > 0) row[pR] = (alphaR >= 256) ? color : blendF(row[pR], color, (uint32_t)alphaR);
        }
      }
    }
  }
}

static inline void plotAACirclePixel(uint16_t *fb, int x, int y, float r2, uint16_t color, int alpha) {
  if (alpha <= 0 || x < 0 || x >= LCD_WIDTH || y < 0 || y >= LCD_HEIGHT) return;
  float dx = x + 0.5f - CX, dy = y + 0.5f - CX;
  if (dx * dx + dy * dy > r2) return;
  uint16_t &dst = fb[y * LCD_WIDTH + x];
  dst = (alpha >= 256) ? color : blendF(dst, color, (uint32_t)alpha);
}

__attribute__((optimize("O3")))
static inline void drawLine3DClip(uint16_t *fb, float x0, float y0, float x1, float y1, uint16_t color) {
  if (!fb) return;
  if ((x0 < -1.0f && x1 < -1.0f) || (x0 >= LCD_WIDTH + 1.0f && x1 >= LCD_WIDTH + 1.0f)) return;
  if ((y0 < -1.0f && y1 < -1.0f) || (y0 >= LCD_HEIGHT + 1.0f && y1 >= LCD_HEIGHT + 1.0f)) return;

  const float r2 = (CX - 2.0f) * (CX - 2.0f);
  bool steep = fabsf(y1 - y0) > fabsf(x1 - x0);
  if (steep) {
    float t = x0; x0 = y0; y0 = t;
    t = x1; x1 = y1; y1 = t;
  }
  if (x0 > x1) {
    float t = x0; x0 = x1; x1 = t;
    t = y0; y0 = y1; y1 = t;
  }

  float dx = x1 - x0;
  float dy = y1 - y0;
  float gradient = (dx < 1e-4f) ? 0.0f : (dy / dx);

  int maxMajor = (steep ? LCD_HEIGHT : LCD_WIDTH) - 1;
  int xStart = max(0, (int)floorf(x0 + 0.5f));
  int xEnd   = min(maxMajor, (int)floorf(x1 + 0.5f));
  if (xStart > xEnd) return;

  float intery = y0 + gradient * ((float)xStart - x0);
  for (int x = xStart; x <= xEnd; x++) {
    int yBase = (int)floorf(intery);
    float f = intery - (float)yBase;
    int a0 = (int)((1.0f - f) * 256.0f + 0.5f);
    int a1 = 256 - a0;
    if (steep) {
      plotAACirclePixel(fb, yBase,     x, r2, color, a0);
      plotAACirclePixel(fb, yBase + 1, x, r2, color, a1);
    } else {
      plotAACirclePixel(fb, x, yBase,     r2, color, a0);
      plotAACirclePixel(fb, x, yBase + 1, r2, color, a1);
    }
    intery += gradient;
  }
}

// ================= 路线两侧 3D 立体建筑绘制（画家算法 + 背面剔除 + 近平面裁剪） =================
struct Bld3DSortEntry {
  uint16_t idx;
  float depth;
};

// 对 3D 凸多边形按近裁剪面 zc >= nearZ 做 Sutherland-Hodgman 裁剪
static inline int clipPolyNearZ(const float *ix, const float *iy, const float *iz, int n,
                                float nearZ, float *ox, float *oy, float *oz) {
  int outN = 0;
  for (int i = 0; i < n; i++) {
    int j = (i + 1 == n) ? 0 : i + 1;
    float z0 = iz[i], z1 = iz[j];
    bool in0 = (z0 >= nearZ);
    bool in1 = (z1 >= nearZ);
    if (in0 && in1) {
      ox[outN] = ix[j]; oy[outN] = iy[j]; oz[outN] = z1; outN++;
    } else if (in0 && !in1) {
      float t = (nearZ - z0) / (z1 - z0);
      ox[outN] = ix[i] + (ix[j] - ix[i]) * t;
      oy[outN] = iy[i] + (iy[j] - iy[i]) * t;
      oz[outN] = nearZ;
      outN++;
    } else if (!in0 && in1) {
      float t = (nearZ - z0) / (z1 - z0);
      ox[outN] = ix[i] + (ix[j] - ix[i]) * t;
      oy[outN] = iy[i] + (iy[j] - iy[i]) * t;
      oz[outN] = nearZ;
      outN++;
      ox[outN] = ix[j]; oy[outN] = iy[j]; oz[outN] = z1; outN++;
    }
  }
  return outN;
}

static inline void fillPoly3D(uint16_t *fb, const float *xs, const float *ys, int n, uint16_t color);

__attribute__((optimize("O3")))
void drawBuildings3D() {
  if (!bld3dValid || bld3dFrame != posFrame || bld3dN <= 0 || !bld3dItems || !bld3dVerts) return;
  if (cam3d.bldgScale < 0.04f) return;
  uint16_t *fb = gfx->getFramebuffer();
  if (!fb) return;

  const float camBack = cam3d.camBack;
  const float camH    = cam3d.camHeight;
  const float sinP    = cam3d.sinP;
  const float cosP    = cam3d.cosP;
  const float camF    = cam3d.camF;
  const float py3d    = cam3d.py3d;
  const float nearZ   = cam3d.nearZ;
  const float maxViewD = 820.0f / cam3d.sc;
  const float maxLatR  = 540.0f / cam3d.sc;

  const int VIS_MAX = 180;
  Bld3DSortEntry vis[VIS_MAX];
  int visN = 0;

  for (int i = 0; i < bld3dN; i++) {
    const Bld3DItem &it = bld3dItems[i];
    float mx = bld3dOx + 0.5f * (it.minx + it.maxx);
    float my = bld3dOy + 0.5f * (it.miny + it.maxy);
    float rx, ry;
    cam3d.worldToCam(mx, my, rx, ry);
    // 用建筑包围半径做视锥与近/远平面剔除 + 车辆前景视角避让（防止楼块盖在车标和前景底部）
    float br = 0.5f * ((float)(it.maxx - it.minx) + (float)(it.maxy - it.miny));
    if (ry + br < 10.0f) continue;                              // 完全在车后方：避免底部前景遮挡
    if (fabsf(rx) < br + 16.0f && ry < br + 22.0f) continue;    // 覆盖车标及正前方起步走廊：视角避让
    float D = (ry + camBack) * cosP + camH * sinP;
    if (D + br * cosP < nearZ || D - br > maxViewD) continue;
    if (fabsf(rx) - br > maxLatR) continue;
    float hMax = (float)it.heightM * cam3d.bldgScale;
    float vyTop = ry + br + camBack;
    float vzTop = hMax - camH;
    float zcTop = vyTop * cosP - vzTop * sinP;
    if (zcTop >= nearZ) {
      float ycTop = vyTop * sinP + vzTop * cosP;
      float syTop = py3d - camF * (ycTop / zcTop);
      if (syTop > (float)LCD_HEIGHT + 8.0f) continue;
    }
    if (visN < VIS_MAX) {
      vis[visN++] = {(uint16_t)i, D};
    } else {
      // 替换最远的一栋（优先保留近处）
      int farIdx = 0;
      for (int k = 1; k < visN; k++) if (vis[k].depth > vis[farIdx].depth) farIdx = k;
      if (D < vis[farIdx].depth) vis[farIdx] = {(uint16_t)i, D};
    }
  }
  if (visN == 0) return;

  // 按深度从远到近插入排序
  for (int i = 1; i < visN; i++) {
    Bld3DSortEntry key = vis[i];
    int j = i - 1;
    while (j >= 0 && vis[j].depth < key.depth) {
      vis[j + 1] = vis[j];
      j--;
    }
    vis[j + 1] = key;
  }

  // 多主题柔和蓝灰建筑层次配色（对齐高质感 3D 城市场景）
  uint16_t roofCol, wallLight, wallDark, edgeCol;
  const int st = styleIdx();
  if (st == 0) { // 经典原版：通透蓝灰建筑群
    roofCol   = nightOn ? 0x2965 : 0xDEFB;
    wallLight = nightOn ? 0x2124 : 0xB5D9;
    wallDark  = nightOn ? 0x10A3 : 0x7B92;
    edgeCol   = nightOn ? 0x4A69 : 0xEF7F;
  } else if (st == 1) { // 罪恶都市
    roofCol   = nightOn ? 0x390C : 0xE67E;
    wallLight = nightOn ? 0x28A9 : 0x9C55;
    wallDark  = nightOn ? 0x1846 : 0x6B2F;
    edgeCol   = nightOn ? 0x78EC : 0xF45B;
  } else if (st == 5) { // 极简黑白
    roofCol   = nightOn ? 0x3186 : 0xE73E;
    wallLight = nightOn ? 0x2104 : 0xB5D9;
    wallDark  = nightOn ? 0x1082 : 0x84B5;
    edgeCol   = nightOn ? 0x528A : 0xF7DF;
  } else {
    roofCol   = blendF(TH.block, TH.road, 64);
    wallLight = blendF(TH.block, TH.road, 128);
    wallDark  = blendF(TH.block, TH.road, 180);
    edgeCol   = TH.road;
  }

  float crx[20], cry[20];
  float bxc[20], byc[20], bzc[20];
  float txc[20], tyc[20], tzc[20];

  for (int vi = 0; vi < visN; vi++) {
    const Bld3DItem &it = bld3dItems[vis[vi].idx];
    int nv = it.nVerts;
    if (nv < 3 || nv > 20) continue;
    float h = (float)it.heightM * cam3d.bldgScale;
    if (h < 1.0f) continue;

    // 两级 LOD：远景小楼跳过屋顶 AA 描边，大幅降低高密度楼群渲染耗时
    float depth = vis[vi].depth;
    float approxPxH = (depth > 1.0f) ? (h * camF / depth) : 99.0f;
    bool drawOutline = (depth < 420.0f) && (approxPxH >= 10.0f);

    bool anyInFront = false;
    float vzB = -camH;
    float vzT = h - camH;
    for (int k = 0; k < nv; k++) {
      float wx = (float)(bld3dOx + bld3dVerts[2 * (it.vOffset + k)]);
      float wy = (float)(bld3dOy + bld3dVerts[2 * (it.vOffset + k) + 1]);
      cam3d.worldToCam(wx, wy, crx[k], cry[k]);
      float vy = cry[k] + camBack;
      bxc[k] = crx[k];
      byc[k] = vy * sinP + vzB * cosP;
      bzc[k] = vy * cosP - vzB * sinP;
      txc[k] = crx[k];
      tyc[k] = vy * sinP + vzT * cosP;
      tzc[k] = vy * cosP - vzT * sinP;
      if (bzc[k] >= nearZ || tzc[k] >= nearZ) anyInFront = true;
    }
    if (!anyInFront) continue;

    // 1. 绘制朝向相机的立面（背面剔除 + 近裁剪面裁剪）
    for (int k = 0; k < nv; k++) {
      int kn = (k + 1 == nv) ? 0 : k + 1;
      float ex = crx[kn] - crx[k];
      float ey = cry[kn] - cry[k];
      // 世界坐标逆时针 CCW -> 外法线 (ey, -ex)
      float nx = ey, ny = -ex;
      float mx = 0.5f * (crx[k] + crx[kn]);
      float my = 0.5f * (cry[k] + cry[kn]);
      // 从面中心指向相机水平投影 (0, -camBack) 的向量点积
      if (nx * (0.0f - mx) + ny * (-camBack - my) <= 0.0f) continue;

      float wix[4] = {bxc[k], bxc[kn], txc[kn], txc[k]};
      float wiy[4] = {byc[k], byc[kn], tyc[kn], tyc[k]};
      float wiz[4] = {bzc[k], bzc[kn], tzc[kn], tzc[k]};
      float wox[5], woy[5], woz[5];
      int wn = clipPolyNearZ(wix, wiy, wiz, 4, nearZ, wox, woy, woz);
      if (wn < 3) continue;

      float qx[5], qy[5];
      for (int p = 0; p < wn; p++) {
        float s = camF / woz[p];
        qx[p] = CX + wox[p] * s;
        qy[p] = py3d - woy[p] * s;
      }
      // 简单方向光照明（右前方为阳面）
      bool sunny = (nx * 0.65f - ny * 0.76f) > 0.0f;
      fillConvexPoly3D(fb, qx, qy, wn, sunny ? wallLight : wallDark);
    }

    // 2. 绘制屋顶平面（改用 fillPoly3D 原生支持凹多边形、L型与椭圆体育场）与 LOD 描边
    float rox[22], roy[22], roz[22];
    int rn = clipPolyNearZ(txc, tyc, tzc, nv, nearZ, rox, roy, roz);
    if (rn >= 3) {
      float rx2d[22], ry2d[22];
      for (int p = 0; p < rn; p++) {
        float s = camF / roz[p];
        rx2d[p] = CX + rox[p] * s;
        ry2d[p] = py3d - roy[p] * s;
      }
      fillPoly3D(fb, rx2d, ry2d, rn, roofCol);
      if (drawOutline) {
        for (int p = 0; p < rn; p++) {
          int pn = (p + 1 == rn) ? 0 : p + 1;
          drawLine3DClip(fb, rx2d[p], ry2d[p], rx2d[pn], ry2d[pn], edgeCol);
        }
      }
    }
  }
}

// ================= 3D 透视路线与地标绘制 =================
static inline void drawSeg3D(float wx0, float wy0, float wx1, float wy1,
                             float wBase, uint16_t col, bool capStart, bool capEnd,
                             float overlapPx = 0.0f) {
  float sx0, sy0, s0, sx1, sy1, s1;
  if (!cam3d.clipAndProjectWorldSeg(wx0, wy0, wx1, wy1, sx0, sy0, s0, sx1, sy1, s1)) return;
  if ((sx0 < -20 && sx1 < -20) || (sx0 > LCD_WIDTH + 20 && sx1 > LCD_WIDTH + 20)) return;
  if ((sy0 < -20 && sy1 < -20) || (sy0 > LCD_HEIGHT + 20 && sy1 > LCD_HEIGHT + 20)) return;

  float k0 = constrain(s0 / cam3d.localScale, 0.30f, 1.65f);
  float k1 = constrain(s1 / cam3d.localScale, 0.30f, 1.65f);
  float r0 = fmaxf(1.2f, 0.5f * wBase * k0);
  float r1 = fmaxf(1.2f, 0.5f * wBase * k1);

  float dx = sx1 - sx0, dy = sy1 - sy0;
  float len = sqrtf(dx * dx + dy * dy);
  if (len < 0.5f) {
    if (capStart || capEnd) aaDisc(sx0, sy0, r0, col);
    return;
  }
  float ux = dx / len, uy = dy / len;
  float nx = -uy, ny = ux;
  float ax0 = sx0 - ux * overlapPx, ay0 = sy0 - uy * overlapPx;
  float ax1 = sx1 + ux * overlapPx, ay1 = sy1 + uy * overlapPx;
  float qx[4] = {ax0 + nx * r0, ax1 + nx * r1, ax1 - nx * r1, ax0 - nx * r0};
  float qy[4] = {ay0 + ny * r0, ay1 + ny * r1, ay1 - ny * r1, ay0 - ny * r0};
  viceAAQuad(qx, qy, col);
  if (capStart) aaDisc(sx0, sy0, r0, col);
  if (capEnd)   aaDisc(sx1, sy1, r1, col);
}

void drawRouteRange3D(float a, float b, float w0, float w1, uint16_t c0, uint16_t c1) {
  if (b - a < 0.001f || routeN < 2) return;
  const float maxR = 650.0f / cam3d.sc;
  for (int pass = 0; pass < 2; pass++) {
    float w = (pass == 0) ? w0 : w1;
    uint16_t col = (pass == 0) ? c0 : c1;
    for (int bi = 0; bi * RB_STEP < routeN - 1; bi++) {
      int s = bi * RB_STEP, e = min(routeN - 1, s + RB_STEP);
      if (e <= a || s >= b) continue;
      const int32_t *bb = rbBox + 4 * bi;
      if (bb[2] < cam3d.cx - maxR || bb[0] > cam3d.cx + maxR ||
          bb[3] < cam3d.cy - maxR || bb[1] > cam3d.cy + maxR) continue;
      float ua = fmaxf(a, (float)s), ub = fminf(b, (float)e);
      float px, py;
      routePt(ua, px, py);
      bool firstSeg = true;
      for (int k = (int)floorf(ua) + 1; k < ub; k++) {
        float nx = (float)routeX[k], ny = (float)routeY[k];
        drawSeg3D(px, py, nx, ny, w, col, firstSeg, true);
        firstSeg = false;
        px = nx; py = ny;
      }
      float ex, ey;
      routePt(ub, ex, ey);
      drawSeg3D(px, py, ex, ey, w, col, firstSeg, true);
    }
  }
}

void drawRouteCurved3D(float a, float b, float w1) {
  if (b - a < 0.001f || routeN < 2 || !routeCurv) return;
  const float maxR = 650.0f / cam3d.sc;
  for (int bi = 0; bi * RB_STEP < routeN - 1; bi++) {
    int s = bi * RB_STEP, e = min(routeN - 1, s + RB_STEP);
    if (e <= a || s >= b) continue;
    const int32_t *bb = rbBox + 4 * bi;
    if (bb[2] < cam3d.cx - maxR || bb[0] > cam3d.cx + maxR ||
        bb[3] < cam3d.cy - maxR || bb[1] > cam3d.cy + maxR) continue;
    float ua = fmaxf(a, (float)s), ub = fminf(b, (float)e);
    float px, py;
    routePt(ua, px, py);
    int cls = routeCurv[(int)floorf(ua)];
    bool firstSeg = true;
    for (int k = (int)floorf(ua) + 1; k < ub; k++) {
      float nx = (float)routeX[k], ny = (float)routeY[k];
      drawSeg3D(px, py, nx, ny, w1, CURVE_COL[cls], firstSeg, true);
      firstSeg = false;
      px = nx; py = ny;
      cls = routeCurv[k];
    }
    float ex, ey;
    routePt(ub, ex, ey);
    drawSeg3D(px, py, ex, ey, w1, CURVE_COL[cls], firstSeg, true);
  }
}

void drawGhost3D(float w) {
  if (ghostN < 2 || ghostFrame != posFrame) return;
  const float maxR = 650.0f / cam3d.sc;
  for (int bi = 0; bi * RB_STEP < ghostN - 1; bi++) {
    const int32_t *bb = gbBox + 4 * bi;
    if (bb[2] < cam3d.cx - maxR || bb[0] > cam3d.cx + maxR ||
        bb[3] < cam3d.cy - maxR || bb[1] > cam3d.cy + maxR) continue;
    int s = bi * RB_STEP, e = min(ghostN - 1, s + RB_STEP);
    for (int k = s; k < e; k++) {
      drawSeg3D((float)ghostX[k], (float)ghostY[k], (float)ghostX[k + 1], (float)ghostY[k + 1], w, 0xFD20, k == s, true);
    }
  }
}

void drawTraffic3D(float w0, float w1, float from) {
  if (trafN == 0 || routeN < 2 || routeFrame != posFrame) return;
  for (int i = 0; i < trafN; i++) {
    float a = fmaxf(routeUAt(trafA[i]), from), b = routeUAt(trafB[i]);
    if (b <= a) continue;
    uint16_t c;
    if (trafS[i] >= 4) c = 0x8880;
    else if (trafS[i] == 3) c = 0xF9A4;
    else if (trafS[i] == 2) c = 0xFDE0;
    else c = 0x05E0;
    drawRouteRange3D(a, b, w0, w1, 0x18C3, c);
  }
}

void drawMapLights3D() {
  if (lightN == 0 || routeFrame != posFrame) return;
  bool first = true;
  for (int i = 0; i < lightN; i++) {
    if (routeProg >= 0 && lightU[i] <= routeProg + 0.02f) continue;
    float px, py, s;
    if (!cam3d.projectWorld((float)lightX[i], (float)lightY[i], 0.0f, px, py, s)) continue;
    bool isNext = first;
    first = false;
    float ex = px - CX, ey = py - CX;
    if (ex * ex + ey * ey > 196.0f * 196.0f) continue;
    float scale = constrain(s / cam3d.localScale, 0.55f, 1.15f);
    float lh = 30.0f * scale;
    drawTrafficLight(px, py - lh * 0.55f, lh);
    obsAdd(px - 9, py - lh - 4, px + 9, py);
    if (isNext && lightDist >= 0) {
      String t = String(lightDist) + "m";
      printOutlined(t, (int)px + 34, (int)py - 24, 2, C_WHITE);
      float tw = t.length() * 12;
      obsAdd(px + 34 - tw / 2 - 3, py - 26, px + 34 + tw / 2 + 3, py - 6);
    }
  }
}

void drawMapCams3D() {
  for (int i = 0; i < MCAM_MAX; i++) camShown[i] = false;
  if (mapCamN == 0 || mapCamFrame != posFrame) return;
  for (int i = 0; i < mapCamN; i++) {
    float px, py, s;
    if (!cam3d.projectWorld((float)mapCamX[i], (float)mapCamY[i], 0.0f, px, py, s)) continue;
    if (py > cam3d.py3d + 12) continue;
    float ex = px - CX, ey = py - CX;
    if (ex * ex + ey * ey > 194.0f * 194.0f) continue;
    camPx[i] = px; camPy[i] = py; camShown[i] = true;
  }
}

void drawDestBlip3D() {
  if (routeN < 2 || routeFrame != posFrame) return;
  float px, py, s;
  bool inFront = cam3d.projectWorld((float)routeX[routeN - 1], (float)routeY[routeN - 1], 0.0f, px, py, s);
  if (!inFront) {
    float rx, ry;
    cam3d.worldToCam((float)routeX[routeN - 1], (float)routeY[routeN - 1], rx, ry);
    px = CX + rx;
    py = cam3d.py3d - ry;
  }
  float ex = px - CX, ey = py - CX, er = sqrtf(ex * ex + ey * ey);
  const float RMAX = 192.0f;
  bool outside = !inFront || (er > RMAX);
  if (outside && er > 0.001f) {
    px = CX + ex / er * RMAX;
    py = CX + ey / er * RMAX;
  }
  aaDisc(px, py, outside ? 9 : 11, C_BLACK);
  aaDisc(px, py, outside ? 7 : 9, TH.blip);
  obsAdd(px - 12, py - 12, px + 12, py + 12);
  if (!outside) aaDisc(px, py, 3, C_BLACK);
}

// ================= 3D 纯矢量底图渲染（天空渐变 + 地平线雾效 + 矢量面/道路） =================
__attribute__((optimize("O3")))
void drawSkyAndGround3DRows(int y0, int y1, int step) {
  uint16_t *fb = gfx->getFramebuffer();
  if (!fb) return;
  if (step < 1) step = 1;

  const float R = CX - 2.0f;
  const float horY = cam3d.horizonY;
  const int horYi = (int)horY;

  uint16_t skyTop, skyBot;
  const int st = styleIdx();
  if (st == 0) {
    skyTop = nightOn ? 0x0842 : 0x9E5E;
    skyBot = nightOn ? 0x18E5 : 0xEF7F;
  } else if (st == 1) {
    skyTop = nightOn ? 0x1805 : 0xD41B;
    skyBot = nightOn ? 0x386B : 0xF5B9;
  } else if (st == 5) {
    skyTop = nightOn ? 0x0841 : 0xDEFB;
    skyBot = nightOn ? 0x18C3 : 0xF7DF;
  } else {
    skyTop = nightOn ? 0x0841 : blendF(TH.block, C_WHITE, 120);
    skyBot = nightOn ? blendF(TH.block, C_BLACK, 120) : TH.block;
  }
  const uint16_t fogCol = skyBot;
  const uint16_t groundCol = C_BLOCK;
  const float fogSpan = 42.0f * cam3d.tiltT;

  for (int y = y0; y < y1; y += step) {
    if (y < 0 || y >= LCD_HEIGHT) continue;
    float dyc = y + 0.5f - CX;
    if (fabsf(dyc) >= R) continue;
    float half = sqrtf(R * R - dyc * dyc);
    int xa = max(0, (int)(CX - half)), xb = min(LCD_WIDTH - 1, (int)(CX + half));
    uint16_t *row = fb + y * LCD_WIDTH;

    if (horYi >= 0 && y <= horYi) {
      int alpha = (horYi > 0) ? (y * 255 / horYi) : 255;
      if (alpha < 0) alpha = 0; else if (alpha > 255) alpha = 255;
      uint16_t skyC = blendF(skyTop, skyBot, (uint8_t)alpha);
      fbFillSpan(row, xa, xb, skyC);
      continue;
    }

    float dyh = (y + 0.5f) - horY;
    uint16_t col = groundCol;
    if (fogSpan > 1.0f && dyh < fogSpan) {
      int fogAlpha = (int)((fogSpan - dyh) * (230.0f / fogSpan));
      if (fogAlpha > 230) fogAlpha = 230;
      if (fogAlpha > 0) col = blendF(groundCol, fogCol, (uint8_t)fogAlpha);
    }
    for (int x = xa; x <= xb; x++) row[x] = col;
  }
}

__attribute__((optimize("O3")))
static inline void fillPoly3D(uint16_t *fb, const float *xs, const float *ys, int n, uint16_t color) {
  if (!fb || n < 3) return;
  float ymin = 1e9f, ymax = -1e9f, xmin = 1e9f, xmax = -1e9f;
  for (int i = 0; i < n; i++) {
    if (ys[i] < ymin) ymin = ys[i];
    if (ys[i] > ymax) ymax = ys[i];
    if (xs[i] < xmin) xmin = xs[i];
    if (xs[i] > xmax) xmax = xs[i];
  }
  if (ymax < 0 || ymin >= LCD_HEIGHT || xmax < 0 || xmin >= LCD_WIDTH) return;
  int y0 = max(0, (int)ceilf(ymin - 0.5f));
  int y1 = min(LCD_HEIGHT - 1, (int)floorf(ymax - 0.5f));
  if (y0 > y1) return;

  const float R = CX - 2.0f;
  const float R2 = R * R;
  float xsHit[96];

  for (int y = y0; y <= y1; y++) {
    float dyc = (y + 0.5f) - CX;
    float rem = R2 - dyc * dyc;
    if (rem <= 0.0f) continue;
    float half = sqrtf(rem);
    int cxa = max(0, (int)ceilf(CX - half));
    int cxb = min(LCD_WIDTH - 1, (int)floorf(CX + half));

    float sy = y + 0.5f;
    int k = 0;
    for (int i = 0, j = n - 1; i < n; j = i++) {
      float ya = ys[j], yb = ys[i];
      if ((ya <= sy && yb > sy) || (yb <= sy && ya > sy)) {
        if (k < 96) xsHit[k++] = xs[j] + (sy - ya) * (xs[i] - xs[j]) / (yb - ya);
      }
    }
    for (int a = 1; a < k; a++) {
      float v = xsHit[a];
      int b = a - 1;
      while (b >= 0 && xsHit[b] > v) { xsHit[b + 1] = xsHit[b]; b--; }
      xsHit[b + 1] = v;
    }

    uint16_t *row = fb + y * LCD_WIDTH;
    for (int a = 0; a + 1 < k; a += 2) {
      float xl = xsHit[a], xr = xsHit[a + 1];
      if (xr <= xl) continue;
      int pL = (int)floorf(xl);
      int pR = (int)floorf(xr);
      if (pL == pR) {
        if (pL >= cxa && pL <= cxb) {
          int alpha = (int)((xr - xl) * 256.0f + 0.5f);
          if (alpha > 0) row[pL] = (alpha >= 256) ? color : blendF(row[pL], color, (uint32_t)alpha);
        }
      } else {
        if (pL >= cxa && pL <= cxb) {
          int alphaL = (int)(((float)(pL + 1) - xl) * 256.0f + 0.5f);
          if (alphaL > 0) row[pL] = (alphaL >= 256) ? color : blendF(row[pL], color, (uint32_t)alphaL);
        }
        int solidL = max(cxa, pL + 1);
        int solidR = min(cxb, pR - 1);
        if (solidR >= solidL) fbFillSpan(row, solidL, solidR, color);
        if (pR >= cxa && pR <= cxb) {
          int alphaR = (int)((xr - (float)pR) * 256.0f + 0.5f);
          if (alphaR > 0) row[pR] = (alphaR >= 256) ? color : blendF(row[pR], color, (uint32_t)alphaR);
        }
      }
    }
  }
}

__attribute__((optimize("O3")))
void drawVectorMap3D(float cx, float cy, float sc, float cs, float sn) {
  parallelRows(drawSkyAndGround3DRows, (int)(CX - 233), (int)(CX + 233));
  if (!mapValid || mapFrame != posFrame || mapFeatN <= 0 || !mapShow) return;
  uint16_t *fb = gfx->getFramebuffer();
  if (!fb) return;

  const float maxViewD = 680.0f / sc;
  const float maxLatR  = 460.0f / sc;
  const float wk = sc / 0.6f;
  const float roadW[6] = {0, 15, 12, 10, 7, 5};
  const bool dropRamp = (sc < 0.25f) || mapZoomActive;
  const bool dropMinor = (sc < 0.15f) || mapZoomActive;

  const float camBack = cam3d.camBack;
  const float camH = cam3d.camHeight;
  const float sinP = cam3d.sinP;
  const float cosP = cam3d.cosP;
  const float camF = cam3d.camF;
  const float py3d = cam3d.py3d;
  const float nearZ = cam3d.nearZ;

  float ixc[96], iyc[96], izc[96];
  float oxc[128], oyc[128], ozc[128];
  float px[128], py[128];

  for (int i = 0; i < mapFeatN; i++) {
    const int16_t *bx = featBox + 4 * i;
    float fmx = mapOx + 0.5f * (bx[0] + bx[2]);
    float fmy = mapOy + 0.5f * (bx[1] + bx[3]);
    float frx, fry;
    cam3d.worldToCam(fmx, fmy, frx, fry);
    float fbr = 0.5f * ((float)(bx[2] - bx[0]) + (float)(bx[3] - bx[1])) + 20.0f;
    float fD = (fry + camBack) * cosP + camH * sinP;
    if (fD + fbr * cosP < nearZ || fD - fbr > maxViewD) continue;
    if (fabsf(frx) - fbr > maxLatR) continue;

    uint8_t cls = featCls[i];
    int np = featNp[i];
    const uint8_t *pp = mapShow + featOff[i];

    if (cls & 0x80) {
      if (np < 3) continue;
      int bw = bx[2] - bx[0], bh = bx[3] - bx[1];
      if ((dropMinor && bw < 40 && bh < 40) || (dropRamp && bw < 18 && bh < 18)) continue;

      int step = 1;
      while ((np + step - 1) / step > 90) step++;
      int cnt = 0;
      bool anyFront = false;
      for (int k = 0; k < np && cnt < 96; k += step) {
        float wx = (float)(mapOx + rd16(pp + 4 * k));
        float wy = (float)(mapOy + rd16(pp + 4 * k + 2));
        float rx, ry;
        cam3d.worldToCam(wx, wy, rx, ry);
        float vy = ry + camBack;
        ixc[cnt] = rx;
        iyc[cnt] = vy * sinP - camH * cosP;
        izc[cnt] = vy * cosP + camH * sinP;
        if (izc[cnt] >= nearZ) anyFront = true;
        cnt++;
      }
      if (!anyFront || cnt < 3) continue;

      int outN = clipPolyNearZ(ixc, iyc, izc, cnt, nearZ, oxc, oyc, ozc);
      if (outN < 3) continue;
      for (int p = 0; p < outN; p++) {
        float s = camF / ozc[p];
        px[p] = CX + oxc[p] * s;
        py[p] = py3d - oyc[p] * s;
      }
      fillPoly3D(fb, px, py, outN, (cls & 0x7F) == 11 ? C_WATER : C_PARK);
    } else {
      if (np < 2) continue;
      int c = cls & 0x7F;
      if (c < 1 || c > 5) c = 5;
      if (dropMinor && c >= 4) continue;
      if (dropRamp && c >= 5) continue;

      uint16_t rc = (styleIdx() == ST_MINIMAL && c <= 2)
        ? (nightOn ? C_MINIMAL_MAJOR_NIGHT : C_MINIMAL_MAJOR_DAY) : C_ROADM;
      float w = fmaxf(2.0f, roadW[c] * wk);
      float wx0 = (float)(mapOx + rd16(pp));
      float wy0 = (float)(mapOy + rd16(pp + 2));
      float prevUx = 0.0f, prevUy = 0.0f;
      bool hasPrevDir = false;
      for (int k = 1; k < np; k++) {
        float wx1 = (float)(mapOx + rd16(pp + 4 * k));
        float wy1 = (float)(mapOy + rd16(pp + 4 * k + 2));
        float dx = wx1 - wx0, dy = wy1 - wy0;
        float d2 = dx * dx + dy * dy;
        if (k + 1 < np && d2 * sc * sc < 2.5f) continue;
        float len = sqrtf(d2);
        if (len < 0.1f) continue;
        float ux = dx / len, uy = dy / len;
        bool needCornerCap = hasPrevDir && ((prevUx * ux + prevUy * uy) < 0.96f);
        drawSeg3D(wx0, wy0, wx1, wy1, w, rc, needCornerCap, false, 0.75f);
        prevUx = ux; prevUy = uy; hasPrevDir = true;
        wx0 = wx1; wy0 = wy1;
      }
    }
  }
}
