#!/usr/bin/env python3
"""
统一生成导航多出行模式动态位置图标素材，并同步到所有端：
  - ESP32 固件 (stopwatch / 175 / 185b): PlayerSprites.h (48x48 RGB565 + 8-bit Alpha)
  - Android (standard / countdown): res/drawable-xxhdpi/ic_player_*.png (96x96)
  - iOS (MotoNav): Assets.xcassets/ic_player_*.imageset/ (96x96 @3x)

用法:
  python tools/build_player_sprites.py [--verify]
"""
import argparse
import json
import math
import os
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

OUTLINE = (20, 16, 30, 255)
SHADOW = (15, 12, 24, 95)
WHITE = (248, 250, 255, 255)
CAR_SHADE = (205, 214, 230, 255)
CAR_GLASS = (45, 58, 86, 255)
CAR_GLASS_HI = (95, 128, 175, 255)
CAR_TAIL = (225, 52, 58, 255)
CAR_BRAKE = (255, 42, 42, 255)
CAR_BRAKE_GLOW = (255, 110, 80, 180)
CAR_HEADLIGHT = (255, 248, 195, 255)
# 红色车身（原白色车身改为小红车；车身、阴影、高光分三层色）
CAR_BODY = (226, 54, 62, 255)
CAR_BODY_SHADE = (176, 34, 45, 255)
CAR_BODY_HI = (248, 108, 104, 255)
CAR_BODY_ACCEL = (240, 78, 80, 255)
CAR_BODY_BRAKE = (196, 42, 54, 255)
CAR_TAIL_LIGHT = (112, 14, 26, 255)

TIRE = (28, 30, 38, 255)
TIRE_HI = (78, 84, 98, 255)
BAR_BLACK = (24, 26, 32, 255)
BAR_HI = (72, 78, 92, 255)
METAL_SILVER = (165, 174, 190, 255)
RED_SUIT = (232, 46, 54, 255)
RED_DARK = (168, 24, 34, 255)
HELMET_WHITE = (246, 248, 252, 255)
HELMET_SHADE = (195, 206, 224, 255)
VISOR = (38, 44, 60, 255)

BLUE_HELMET = (38, 134, 238, 255)
BLUE_HELMET_HI = (110, 188, 255, 255)
BLUE_SHORTS = (46, 108, 198, 255)
SKIN = (242, 196, 158, 255)
HAIR_BROWN = (114, 72, 44, 255)
HAIR_DARK = (76, 46, 26, 255)
CAP_RED = (226, 44, 52, 255)
CAP_RED_DARK = (162, 22, 32, 255)
SHOE = (46, 40, 44, 255)


def new_canvas(size=192):
    return Image.new("RGBA", (size, size), (0, 0, 0, 0))


def add_outline(img, radius=5):
    w, h = img.size
    px = img.load()
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    opx = out.load()
    r2 = radius * radius
    for y in range(h):
        for x in range(w):
            if px[x, y][3] > 180:
                continue
            found = False
            for dy in range(-radius, radius + 1):
                yy = y + dy
                if yy < 0 or yy >= h:
                    continue
                for dx in range(-radius, radius + 1):
                    if dx * dx + dy * dy > r2:
                        continue
                    xx = x + dx
                    if 0 <= xx < w and px[xx, yy][3] > 160:
                        found = True
                        break
                if found:
                    break
            if found:
                opx[x, y] = OUTLINE
    out.alpha_composite(img)
    return out


def draw_rotated_wheel(base_im, cx, cy, w, h, angle_deg, fill=TIRE, hi=TIRE_HI):
    patch = new_canvas(96)
    pd = ImageDraw.Draw(patch)
    pc = 48
    pd.rounded_rectangle([pc - w // 2, pc - h // 2, pc + w // 2, pc + h // 2], radius=max(3, w // 2), fill=fill)
    if hi is not None:
        pd.rounded_rectangle([pc - max(1, w // 4), pc - h // 2 + 4, pc + max(1, w // 4), pc + h // 2 - 4], radius=2, fill=hi)
    rot = patch.rotate(-angle_deg, resample=Image.Resampling.BICUBIC)
    base_im.alpha_composite(rot, (int(cx - 48), int(cy - 48)))


def draw_car(state="idle"):
    im = new_canvas(192)
    d = ImageDraw.Draw(im)
    cx, cy = 96, 96

    if state == "accel":
        y_top, y_bot = 28, 166
        w_half = 33
        shift_y = -4
    elif state == "brake":
        y_top, y_bot = 36, 160
        w_half = 35
        shift_y = 4
    else:
        y_top, y_bot = 32, 162
        w_half = 34
        shift_y = 0

    d.rounded_rectangle([cx - w_half - 6, y_top + 6, cx + w_half + 6, y_bot + 10], radius=24, fill=SHADOW)
    d.rounded_rectangle([cx - w_half - 9, cy - 22 + shift_y, cx - w_half + 2, cy - 10 + shift_y], radius=4, fill=CAR_BODY_SHADE)
    d.rounded_rectangle([cx + w_half - 2, cy - 22 + shift_y, cx + w_half + 9, cy - 10 + shift_y], radius=4, fill=CAR_BODY_SHADE)
    d.rounded_rectangle([cx - w_half, y_top, cx + w_half, y_bot], radius=20, fill=CAR_BODY_SHADE)
    d.rounded_rectangle([cx - w_half + 3, y_top + 3, cx + w_half - 3, y_bot - 6], radius=18, fill=CAR_BODY)

    if state == "accel":
        d.rounded_rectangle([cx - w_half + 9, y_top + 7, cx + w_half - 9, y_top + 38], radius=10, fill=CAR_BODY_ACCEL)
    elif state == "brake":
        d.rounded_rectangle([cx - w_half + 9, y_top + 6, cx + w_half - 9, y_top + 32], radius=10, fill=CAR_BODY_BRAKE)

    d.rounded_rectangle([cx - w_half + 7, y_top + 4, cx - w_half + 18, y_top + 13], radius=4, fill=CAR_HEADLIGHT)
    d.rounded_rectangle([cx + w_half - 18, y_top + 4, cx + w_half - 7, y_top + 13], radius=4, fill=CAR_HEADLIGHT)

    ws_top = y_top + 38 + shift_y
    ws_bot = ws_top + 28
    d.polygon([(cx - 24, ws_top), (cx + 24, ws_top), (cx + 20, ws_bot), (cx - 20, ws_bot)], fill=CAR_GLASS)
    d.polygon([(cx - 18, ws_top + 4), (cx - 4, ws_top + 4), (cx - 10, ws_bot - 4), (cx - 17, ws_bot - 4)], fill=CAR_GLASS_HI)

    roof_top = ws_bot + 2
    roof_bot = roof_top + 38
    d.rounded_rectangle([cx - 21, roof_top, cx + 21, roof_bot], radius=9, fill=CAR_BODY)
    d.rounded_rectangle([cx - 17, roof_top + 5, cx + 17, roof_bot - 5], radius=6, fill=CAR_BODY_HI)

    rw_top = roof_bot + 2
    rw_bot = min(y_bot - 16, rw_top + 20)
    d.polygon([(cx - 19, rw_top), (cx + 19, rw_top), (cx + 23, rw_bot), (cx - 23, rw_bot)], fill=CAR_GLASS)

    if state == "brake":
        d.rounded_rectangle([cx - w_half + 4, y_bot - 18, cx - 8, y_bot - 3], radius=5, fill=CAR_BRAKE_GLOW)
        d.rounded_rectangle([cx + 8, y_bot - 18, cx + w_half - 4, y_bot - 3], radius=5, fill=CAR_BRAKE_GLOW)
        d.rounded_rectangle([cx - w_half + 7, y_bot - 14, cx - 12, y_bot - 5], radius=4, fill=CAR_BRAKE)
        d.rounded_rectangle([cx + 12, y_bot - 14, cx + w_half - 7, y_bot - 5], radius=4, fill=CAR_BRAKE)
    else:
        d.rounded_rectangle([cx - w_half + 8, y_bot - 13, cx - 14, y_bot - 6], radius=3, fill=CAR_TAIL_LIGHT)
        d.rounded_rectangle([cx + 14, y_bot - 13, cx + w_half - 8, y_bot - 6], radius=3, fill=CAR_TAIL_LIGHT)

    return add_outline(im, radius=5)


def draw_moto(lean=0):
    im = new_canvas(192)
    d = ImageDraw.Draw(im)
    cx = 96
    body_deg = lean * 8.0
    steer_deg = lean * 12.0

    d.ellipse([cx - 24 - lean * 8, 48, cx + 24 - lean * 8, 160], fill=SHADOW)

    body_im = new_canvas(192)
    bd = ImageDraw.Draw(body_im)
    bx = 96
    tire_side_shift = -lean * 6

    draw_rotated_wheel(body_im, bx + tire_side_shift, 44, 15, 34, steer_deg)
    draw_rotated_wheel(body_im, bx + tire_side_shift, 146, 20, 38, lean * 2.0)

    if lean != 0:
        side_x = bx - (14 if lean > 0 else -14)
        bd.rounded_rectangle([side_x - 5, 86, side_x + 5, 140], radius=4, fill=METAL_SILVER)

    bd.polygon([
        (bx - 16 + tire_side_shift // 2, 50),
        (bx + 16 + tire_side_shift // 2, 50),
        (bx + 14, 138),
        (bx - 14, 138)
    ], fill=RED_DARK)
    bd.rounded_rectangle([bx - 12, 68, bx + 12, 92], radius=6, fill=(42, 46, 56, 255))
    bd.rounded_rectangle([bx - 6, 135, bx + 6, 143], radius=3, fill=CAR_BRAKE)

    rad_s = math.radians(steer_deg)
    bar_half = 33
    dx_b = math.cos(rad_s) * bar_half
    dy_b = math.sin(rad_s) * bar_half
    hx_l, hy_l = bx + tire_side_shift * 0.6 - dx_b, 60 - dy_b
    hx_r, hy_r = bx + tire_side_shift * 0.6 + dx_b, 60 + dy_b
    bd.line([(hx_l, hy_l), (hx_r, hy_r)], fill=BAR_BLACK, width=12)
    bd.line([(hx_l + 4, hy_l - 1), (hx_r - 4, hy_r - 1)], fill=BAR_HI, width=3)
    bd.ellipse([hx_l - 8, hy_l - 7, hx_l + 6, hy_l + 7], fill=BAR_BLACK)
    bd.ellipse([hx_r - 6, hy_r - 7, hx_r + 8, hy_r + 7], fill=BAR_BLACK)
    bd.rounded_rectangle([hx_l - 7, hy_l - 14, hx_l + 3, hy_l - 7], radius=2, fill=BAR_HI)
    bd.rounded_rectangle([hx_r - 3, hy_r - 14, hx_r + 7, hy_r - 7], radius=2, fill=BAR_HI)

    rider_x = bx + lean * 10
    bd.line([(rider_x - 16, 86), (hx_l + 4, hy_l)], fill=RED_SUIT, width=13)
    bd.line([(rider_x + 16, 86), (hx_r - 4, hy_r)], fill=RED_SUIT, width=13)
    bd.ellipse([hx_l - 5, hy_l - 5, hx_l + 7, hy_l + 7], fill=BAR_BLACK)
    bd.ellipse([hx_r - 7, hy_r - 5, hx_r + 5, hy_r + 7], fill=BAR_BLACK)

    bd.rounded_rectangle([rider_x - 20, 76, rider_x + 20, 122], radius=14, fill=RED_SUIT)
    bd.rounded_rectangle([rider_x - 13, 98, rider_x + 13, 120], radius=8, fill=RED_DARK)

    hx = rider_x + lean * 4
    bd.ellipse([hx - 18, 59, hx + 18, 97], fill=HELMET_SHADE)
    bd.ellipse([hx - 16, 59, hx + 16, 93], fill=HELMET_WHITE)
    bd.arc([hx - 14, 58, hx + 14, 77], start=200 + lean * 14, end=340 + lean * 14, fill=VISOR, width=5)

    rot_body = body_im.rotate(-body_deg, resample=Image.Resampling.BICUBIC)
    im.alpha_composite(rot_body)
    return add_outline(im, radius=5)


def draw_bike(phase=0):
    im = new_canvas(192)
    d = ImageDraw.Draw(im)
    cx = 96

    sway_deg = {0: 0.0, 1: -7.0, 2: 0.0, 3: 7.0}[phase]
    steer_deg = {0: 0.0, 1: -14.0, 2: 0.0, 3: 14.0}[phase]
    sway_px = {0: 0, 1: -5, 2: 0, 3: 5}[phase]
    left_knee_y = {0: 108, 1: 120, 2: 108, 3: 94}[phase]
    right_knee_y = {0: 108, 1: 94, 2: 108, 3: 120}[phase]

    d.ellipse([cx - 20 - sway_px // 2, 46, cx + 20 - sway_px // 2, 160], fill=SHADOW)

    body_im = new_canvas(192)
    bd = ImageDraw.Draw(body_im)
    bx = 96

    draw_rotated_wheel(body_im, bx, 46, 10, 34, steer_deg, fill=TIRE, hi=TIRE_HI)
    draw_rotated_wheel(body_im, bx, 146, 10, 34, 0, fill=TIRE, hi=TIRE_HI)

    bd.line([(bx, 54), (bx, 142)], fill=(70, 82, 98, 255), width=6)
    bd.rounded_rectangle([bx - 9, 108, bx + 9, 128], radius=5, fill=TIRE)

    rad_s = math.radians(steer_deg)
    dx_b = math.cos(rad_s) * 29
    dy_b = math.sin(rad_s) * 29
    hx_l, hy_l = bx - dx_b, 60 - dy_b
    hx_r, hy_r = bx + dx_b, 60 + dy_b
    bd.line([(hx_l, hy_l), (hx_r, hy_r)], fill=BAR_BLACK, width=9)
    bd.ellipse([hx_l - 5, hy_l - 5, hx_l + 5, hy_l + 5], fill=SKIN)
    bd.ellipse([hx_r - 5, hy_r - 5, hx_r + 5, hy_r + 5], fill=SKIN)

    bd.rounded_rectangle([bx - 16, 96, bx - 5, left_knee_y + 12], radius=5, fill=BLUE_SHORTS)
    bd.rounded_rectangle([bx + 5, 96, bx + 16, right_knee_y + 12], radius=5, fill=BLUE_SHORTS)
    bd.ellipse([bx - 15, left_knee_y + 6, bx - 6, left_knee_y + 16], fill=SHOE)
    bd.ellipse([bx + 6, right_knee_y + 6, bx + 15, right_knee_y + 16], fill=SHOE)

    rx = bx + sway_px
    bd.line([(rx - 14, 84), (hx_l + 2, hy_l)], fill=WHITE, width=12)
    bd.line([(rx + 14, 84), (hx_r - 2, hy_r)], fill=WHITE, width=12)
    bd.rounded_rectangle([rx - 18, 76, rx + 18, 114], radius=12, fill=WHITE)
    bd.rounded_rectangle([rx - 15, 98, rx + 15, 114], radius=6, fill=BLUE_SHORTS)

    bd.ellipse([rx - 16, 61, rx + 16, 93], fill=BLUE_HELMET)
    bd.ellipse([rx - 11, 64, rx + 5, 79], fill=BLUE_HELMET_HI)

    rot_body = body_im.rotate(-sway_deg, resample=Image.Resampling.BICUBIC)
    im.alpha_composite(rot_body)
    return add_outline(im, radius=5)


def draw_walk(phase=0):
    im = new_canvas(192)
    d = ImageDraw.Draw(im)
    cx = 96

    cfg = {
        0: (0, 0, 0, 0, 0),
        1: (-18, 14, 14, -14, -2),
        2: (-5, 5, 4, -4, 0),
        3: (14, -18, -14, 14, 2),
        4: (5, -5, -4, 4, 0),
    }[phase]
    lf, rf, la, ra, sway = cfg
    bx = cx + sway

    d.ellipse([bx - 22, 74, bx + 22, 134], fill=SHADOW)

    d.rounded_rectangle([bx - 16, 102 + lf, bx - 4, 134 + lf], radius=5, fill=SHOE)
    d.rounded_rectangle([bx + 4, 102 + rf, bx + 16, 134 + rf], radius=5, fill=SHOE)
    d.rounded_rectangle([bx - 17, 94 + min(0, lf // 2), bx - 3, 122 + lf], radius=5, fill=BLUE_SHORTS)
    d.rounded_rectangle([bx + 3, 94 + min(0, rf // 2), bx + 17, 122 + rf], radius=5, fill=BLUE_SHORTS)

    d.rounded_rectangle([bx - 27, 76 + la, bx - 15, 106 + la], radius=6, fill=SKIN)
    d.rounded_rectangle([bx + 15, 76 + ra, bx + 27, 106 + ra], radius=6, fill=SKIN)

    d.rounded_rectangle([bx - 20, 72, bx + 20, 110], radius=12, fill=WHITE)
    d.rounded_rectangle([bx - 24, 74, bx - 12, 92], radius=6, fill=CAR_SHADE)
    d.rounded_rectangle([bx + 12, 74, bx + 24, 92], radius=6, fill=CAR_SHADE)
    d.rounded_rectangle([bx - 17, 72, bx + 17, 106], radius=10, fill=WHITE)

    d.ellipse([bx - 18, 50, bx + 18, 86], fill=HAIR_DARK)
    d.ellipse([bx - 16, 50, bx + 16, 82], fill=HAIR_BROWN)

    # 宝可梦红白反戴鸭舌帽（加外轮廓线使白帽檐与白T恤清晰分层）
    hat_im = new_canvas(120)
    hd = ImageDraw.Draw(hat_im)
    hc = 60
    hd.ellipse([hc - 18, hc - 18, hc + 18, hc + 18], fill=CAP_RED_DARK)
    hd.ellipse([hc - 16, hc - 18, hc + 16, hc + 14], fill=CAP_RED)
    hd.pieslice([hc - 15, hc - 17, hc + 15, hc + 13], start=210, end=330, fill=WHITE)
    hd.chord([hc - 14, hc + 6, hc + 14, hc + 32], start=0, end=180, fill=OUTLINE)
    hd.pieslice([hc - 12, hc + 4, hc + 12, hc + 28], start=0, end=180, fill=WHITE)
    hd.ellipse([hc - 3, hc - 4, hc + 3, hc + 2], fill=WHITE)

    hat_rot = hat_im.rotate(45, resample=Image.Resampling.BICUBIC)
    im.alpha_composite(hat_rot, (int(bx - 60), int(68 - 60)))

    return add_outline(im, radius=5)


SPRITE_DEFS = [
    ("ic_player_car_idle", lambda: draw_car("idle")),
    ("ic_player_car_accel", lambda: draw_car("accel")),
    ("ic_player_car_brake", lambda: draw_car("brake")),
    ("ic_player_moto_l2", lambda: draw_moto(-2)),
    ("ic_player_moto_l1", lambda: draw_moto(-1)),
    ("ic_player_moto_c", lambda: draw_moto(0)),
    ("ic_player_moto_r1", lambda: draw_moto(1)),
    ("ic_player_moto_r2", lambda: draw_moto(2)),
    ("ic_player_bike_idle", lambda: draw_bike(0)),
    ("ic_player_bike_l", lambda: draw_bike(1)),
    ("ic_player_bike_m", lambda: draw_bike(2)),
    ("ic_player_bike_r", lambda: draw_bike(3)),
    ("ic_player_walk_idle", lambda: draw_walk(0)),
    ("ic_player_walk_1", lambda: draw_walk(1)),
    ("ic_player_walk_2", lambda: draw_walk(2)),
    ("ic_player_walk_3", lambda: draw_walk(3)),
    ("ic_player_walk_4", lambda: draw_walk(4)),
]


def rgb888_to_565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def export_firmware_header(path, sprites_48):
    lines = [
        "#pragma once",
        "#include <Arduino.h>",
        "#include <pgmspace.h>",
        "",
        "// Auto-generated by tools/build_player_sprites.py",
        "// 48x48 RGB565 + Alpha multi-mode animated player sprites",
        "#define PLAYER_SPRITE_W 48",
        "#define PLAYER_SPRITE_H 48",
        f"#define PLAYER_SPRITE_COUNT {len(sprites_48)}",
        "",
        "enum PlayerSpriteId : uint8_t {",
    ]
    for idx, (name, _) in enumerate(sprites_48):
        enum_name = name.replace("ic_player_", "PS_").upper()
        lines.append(f"  {enum_name} = {idx},")
    lines.append("};")
    lines.append("")

    for idx, (name, img) in enumerate(sprites_48):
        px = img.load()
        lines.append(f"static const uint16_t PROGMEM ps_rgb_{idx}[2304] = {{")
        vals = []
        for y in range(48):
            for x in range(48):
                r, g, b, a = px[x, y]
                vals.append(f"0x{rgb888_to_565(r, g, b):04X}")
        for i in range(0, len(vals), 16):
            lines.append("  " + ",".join(vals[i:i + 16]) + ",")
        lines.append("};")

        lines.append(f"static const uint8_t PROGMEM ps_alpha_{idx}[2304] = {{")
        avals = []
        for y in range(48):
            for x in range(48):
                avals.append(str(px[x, y][3]))
        for i in range(0, len(avals), 24):
            lines.append("  " + ",".join(avals[i:i + 24]) + ",")
        lines.append("};")

    lines += [
        "",
        "static const uint16_t *const PLAYER_RGB_TABLE[PLAYER_SPRITE_COUNT] = {",
        "  " + ", ".join(f"ps_rgb_{i}" for i in range(len(sprites_48))),
        "};",
        "static const uint8_t *const PLAYER_ALPHA_TABLE[PLAYER_SPRITE_COUNT] = {",
        "  " + ", ".join(f"ps_alpha_{i}" for i in range(len(sprites_48))),
        "};",
        "",
        "// 选择当前运动态对应的精灵帧",
        "inline uint8_t selectPlayerSprite(uint8_t mode, int speedKmh, float lonG, float leanDeg, float hdgRateDegPerSec, unsigned long nowMs) {",
        "  if (mode == 1) {",
        "    // 摩托车：优先使用硬件倾角，无倾角时用航向角变化率推算等效压弯角",
        "    float effLean = !isnan(leanDeg) ? leanDeg : (hdgRateDegPerSec * 0.85f);",
        "    if (effLean <= -15.0f) return PS_MOTO_L2;",
        "    if (effLean <= -5.0f)  return PS_MOTO_L1;",
        "    if (effLean >= 15.0f)  return PS_MOTO_R2;",
        "    if (effLean >= 5.0f)   return PS_MOTO_R1;",
        "    return PS_MOTO_C;",
        "  }",
        "  if (mode == 2) {",
        "    if (speedKmh <= 1) return PS_BIKE_IDLE;",
        "    int periodMs = constrain(420 - speedKmh * 8, 130, 360);",
        "    static const uint8_t bikeSeq[4] = {PS_BIKE_L, PS_BIKE_M, PS_BIKE_R, PS_BIKE_M};",
        "    return bikeSeq[(nowMs / (unsigned long)periodMs) & 3];",
        "  }",
        "  if (mode == 3) {",
        "    if (speedKmh <= 0) return PS_WALK_IDLE;",
        "    int periodMs = constrain(340 - speedKmh * 20, 120, 280);",
        "    static const uint8_t walkSeq[4] = {PS_WALK_1, PS_WALK_2, PS_WALK_3, PS_WALK_4};",
        "    return walkSeq[(nowMs / (unsigned long)periodMs) & 3];",
        "  }",
        "  // mode == 0: 汽车（加速抬头 / 减速点头刹车）",
        "  static float lastLonSpeed = -1.0f;",
        "  static unsigned long lastLonMs = 0;",
        "  static float smoothAccel = 0.0f;",
        "  float effLonG = lonG;",
        "  if (isnan(effLonG)) {",
        "    if (speedKmh >= 0 && lastLonMs > 0 && nowMs > lastLonMs) {",
        "      float dt = (nowMs - lastLonMs) / 1000.0f;",
        "      if (dt >= 0.15f && dt < 3.0f) {",
        "        float inst = ((float)speedKmh - lastLonSpeed) / (3.6f * 9.8f * dt);",
        "        smoothAccel = smoothAccel * 0.65f + inst * 0.35f;",
        "        lastLonSpeed = (float)speedKmh;",
        "        lastLonMs = nowMs;",
        "      }",
        "    } else if (speedKmh >= 0) {",
        "      lastLonSpeed = (float)speedKmh;",
        "      lastLonMs = nowMs;",
        "    }",
        "    effLonG = smoothAccel;",
        "  }",
        "  if (effLonG >= 0.07f) return PS_CAR_ACCEL;",
        "  if (effLonG <= -0.07f) return PS_CAR_BRAKE;",
        "  return PS_CAR_IDLE;",
        "}",
        "",
        "// 内部辅助：带透明度的 RGB565 双线性采样（覆盖率加权防黑边）",
        "inline bool samplePlayerSpriteBilinear(const uint16_t *rgb, const uint8_t *alp, float tx, float ty, uint16_t &outRgb, uint8_t &outA) {",
        "  int ix0 = (int)floorf(tx);",
        "  int iy0 = (int)floorf(ty);",
        "  float fx = tx - (float)ix0;",
        "  float fy = ty - (float)iy0;",
        "  float w00 = (1.0f - fx) * (1.0f - fy);",
        "  float w10 = fx * (1.0f - fy);",
        "  float w01 = (1.0f - fx) * fy;",
        "  float w11 = fx * fy;",
        "  float aSum = 0.0f, rSum = 0.0f, gSum = 0.0f, bSum = 0.0f;",
        "  const int xs[2] = {ix0, ix0 + 1};",
        "  const int ys[2] = {iy0, iy0 + 1};",
        "  const float ws[4] = {w00, w10, w01, w11};",
        "  for (int j = 0; j < 2; j++) {",
        "    int y = ys[j];",
        "    if (y < 0 || y >= PLAYER_SPRITE_H) continue;",
        "    int rowOff = y * PLAYER_SPRITE_W;",
        "    for (int i = 0; i < 2; i++) {",
        "      int x = xs[i];",
        "      if (x < 0 || x >= PLAYER_SPRITE_W) continue;",
        "      float w = ws[j * 2 + i];",
        "      if (w <= 0.0f) continue;",
        "      uint8_t a = pgm_read_byte(&alp[rowOff + x]);",
        "      if (a == 0) continue;",
        "      float wa = w * (float)a;",
        "      uint16_t c = pgm_read_word(&rgb[rowOff + x]);",
        "      aSum += wa;",
        "      rSum += wa * (float)((c >> 11) & 0x1F);",
        "      gSum += wa * (float)((c >> 5) & 0x3F);",
        "      bSum += wa * (float)(c & 0x1F);",
        "    }",
        "  }",
        "  if (aSum < 8.0f) return false;",
        "  float invA = 1.0f / aSum;",
        "  uint16_t r = (uint16_t)min(31, max(0, (int)lroundf(rSum * invA)));",
        "  uint16_t g = (uint16_t)min(63, max(0, (int)lroundf(gSum * invA)));",
        "  uint16_t b = (uint16_t)min(31, max(0, (int)lroundf(bSum * invA)));",
        "  outRgb = (uint16_t)((r << 11) | (g << 5) | b);",
        "  outA = (uint8_t)min(255, (int)lroundf(aSum));",
        "  return true;",
        "}",
        "",
        "// 在帧缓冲上混合绘制 48x48 精灵（居中于 cx, cy；pitchDeg<88.5 时应用 3D 透视形变）",
        "inline void drawPlayerSpriteFb(uint16_t *fb, int lcdW, int lcdH, float cx, float cy, uint8_t spriteId, float pitchDeg = 90.0f) {",
        "  if (!fb || spriteId >= PLAYER_SPRITE_COUNT) return;",
        "  const uint16_t *rgb = PLAYER_RGB_TABLE[spriteId];",
        "  const uint8_t *alp = PLAYER_ALPHA_TABLE[spriteId];",
        "  if (pitchDeg >= 88.5f) {",
        "    int xStart = (int)lroundf(cx) - PLAYER_SPRITE_W / 2;",
        "    int yStart = (int)lroundf(cy) - PLAYER_SPRITE_H / 2;",
        "    for (int sy = 0; sy < PLAYER_SPRITE_H; sy++) {",
        "      int dy = yStart + sy;",
        "      if (dy < 0 || dy >= lcdH) continue;",
        "      uint16_t *dstRow = fb + dy * lcdW;",
        "      int sOff = sy * PLAYER_SPRITE_W;",
        "      for (int sx = 0; sx < PLAYER_SPRITE_W; sx++) {",
        "        int dx = xStart + sx;",
        "        if (dx < 0 || dx >= lcdW) continue;",
        "        uint8_t a = pgm_read_byte(&alp[sOff + sx]);",
        "        if (a < 8) continue;",
        "        uint16_t fg = pgm_read_word(&rgb[sOff + sx]);",
        "        if (a >= 248) {",
        "          dstRow[dx] = fg;",
        "        } else {",
        "          uint16_t bg = dstRow[dx];",
        "          uint16_t r = (((fg >> 11) & 0x1F) * a + ((bg >> 11) & 0x1F) * (255 - a)) / 255;",
        "          uint16_t g = (((fg >> 5) & 0x3F) * a + ((bg >> 5) & 0x3F) * (255 - a)) / 255;",
        "          uint16_t b = ((fg & 0x1F) * a + (bg & 0x1F) * (255 - a)) / 255;",
        "          dstRow[dx] = (uint16_t)((r << 11) | (g << 5) | b);",
        "        }",
        "      }",
        "    }",
        "    return;",
        "  }",
        "  float p = constrain(pitchDeg, 20.0f, 88.5f);",
        "  float tiltT = (90.0f - p) / 70.0f;",
        "  float sinP = sinf(p * 0.0174532925f);",
        "  float scaleY = 0.45f + 0.55f * sinP;",
        "  float wTop = 1.0f - 0.24f * tiltT;",
        "  float wBot = 1.0f + 0.16f * tiltT;",
        "  float d0 = 0.5f * (1.0f / wTop + 1.0f / wBot);",
        "  float k  = 0.5f * (1.0f / wTop - 1.0f / wBot);",
        "  float halfW = PLAYER_SPRITE_W * 0.5f;",
        "  float halfH = PLAYER_SPRITE_H * 0.5f;",
        "  float hScale = (halfH * scaleY) / (0.5f * (wTop + wBot));",
        "  int y0 = max(0, (int)floorf(cy - wTop * hScale));",
        "  int y1 = min(lcdH - 1, (int)ceilf(cy + wBot * hScale));",
        "  for (int dy = y0; dy <= y1; dy++) {",
        "    float nyRaw = ((float)dy - cy) / hScale;",
        "    if (nyRaw < -wTop || nyRaw > wBot) continue;",
        "    float rowScale = (1.0f + k * nyRaw) / d0;",
        "    float v = nyRaw / rowScale;",
        "    float ty = (v + 1.0f) * halfH - 0.5f;",
        "    float rowHalfW = rowScale * halfW;",
        "    int x0 = max(0, (int)floorf(cx - rowHalfW));",
        "    int x1 = min(lcdW - 1, (int)ceilf(cx + rowHalfW));",
        "    uint16_t *dstRow = fb + dy * lcdW;",
        "    for (int dx = x0; dx <= x1; dx++) {",
        "      float u = ((float)dx - cx) / rowHalfW;",
        "      float tx = (u + 1.0f) * halfW - 0.5f;",
        "      uint16_t fg = 0;",
        "      uint8_t a = 0;",
        "      if (!samplePlayerSpriteBilinear(rgb, alp, tx, ty, fg, a)) continue;",
        "      if (a >= 248) {",
        "        dstRow[dx] = fg;",
        "      } else {",
        "        uint16_t bg = dstRow[dx];",
        "        uint16_t r = (((fg >> 11) & 0x1F) * a + ((bg >> 11) & 0x1F) * (255 - a)) / 255;",
        "        uint16_t g = (((fg >> 5) & 0x3F) * a + ((bg >> 5) & 0x3F) * (255 - a)) / 255;",
        "        uint16_t b = ((fg & 0x1F) * a + (bg & 0x1F) * (255 - a)) / 255;",
        "        dstRow[dx] = (uint16_t)((r << 11) | (g << 5) | b);",
        "      }",
        "    }",
        "  }",
        "}",
        "",
        "// 无帧缓冲兜底直画版本（如 185b 板型）",
        "template <typename GfxT>",
        "inline void drawPlayerSpriteGfx(GfxT *g, float cx, float cy, uint8_t spriteId, float pitchDeg = 90.0f) {",
        "  if (!g || spriteId >= PLAYER_SPRITE_COUNT) return;",
        "  const uint16_t *rgb = PLAYER_RGB_TABLE[spriteId];",
        "  const uint8_t *alp = PLAYER_ALPHA_TABLE[spriteId];",
        "  if (pitchDeg >= 88.5f) {",
        "    int xStart = (int)lroundf(cx) - PLAYER_SPRITE_W / 2;",
        "    int yStart = (int)lroundf(cy) - PLAYER_SPRITE_H / 2;",
        "    for (int sy = 0; sy < PLAYER_SPRITE_H; sy++) {",
        "      int dy = yStart + sy;",
        "      int sOff = sy * PLAYER_SPRITE_W;",
        "      for (int sx = 0; sx < PLAYER_SPRITE_W; sx++) {",
        "        uint8_t a = pgm_read_byte(&alp[sOff + sx]);",
        "        if (a >= 128) {",
        "          g->drawPixel(xStart + sx, dy, pgm_read_word(&rgb[sOff + sx]));",
        "        }",
        "      }",
        "    }",
        "    return;",
        "  }",
        "  float p = constrain(pitchDeg, 20.0f, 88.5f);",
        "  float tiltT = (90.0f - p) / 70.0f;",
        "  float sinP = sinf(p * 0.0174532925f);",
        "  float scaleY = 0.45f + 0.55f * sinP;",
        "  float wTop = 1.0f - 0.24f * tiltT;",
        "  float wBot = 1.0f + 0.16f * tiltT;",
        "  float d0 = 0.5f * (1.0f / wTop + 1.0f / wBot);",
        "  float k  = 0.5f * (1.0f / wTop - 1.0f / wBot);",
        "  float halfW = PLAYER_SPRITE_W * 0.5f;",
        "  float halfH = PLAYER_SPRITE_H * 0.5f;",
        "  float hScale = (halfH * scaleY) / (0.5f * (wTop + wBot));",
        "  int y0 = (int)floorf(cy - wTop * hScale);",
        "  int y1 = (int)ceilf(cy + wBot * hScale);",
        "  for (int dy = y0; dy <= y1; dy++) {",
        "    float nyRaw = ((float)dy - cy) / hScale;",
        "    if (nyRaw < -wTop || nyRaw > wBot) continue;",
        "    float rowScale = (1.0f + k * nyRaw) / d0;",
        "    float v = nyRaw / rowScale;",
        "    float ty = (v + 1.0f) * halfH - 0.5f;",
        "    float rowHalfW = rowScale * halfW;",
        "    int x0 = (int)floorf(cx - rowHalfW);",
        "    int x1 = (int)ceilf(cx + rowHalfW);",
        "    for (int dx = x0; dx <= x1; dx++) {",
        "      float u = ((float)dx - cx) / rowHalfW;",
        "      float tx = (u + 1.0f) * halfW - 0.5f;",
        "      uint16_t fg = 0;",
        "      uint8_t a = 0;",
        "      if (samplePlayerSpriteBilinear(rgb, alp, tx, ty, fg, a) && a >= 128) {",
        "        g->drawPixel(dx, dy, fg);",
        "      }",
        "    }",
        "  }",
        "}",
    ]
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()

    sprites_96 = []
    sprites_48 = []
    for name, fn in SPRITE_DEFS:
        hi = fn()
        s96 = hi.resize((96, 96), Image.Resampling.LANCZOS)
        s48 = hi.resize((48, 48), Image.Resampling.LANCZOS)
        sprites_96.append((name, s96))
        sprites_48.append((name, s48))

    # 1. Android standard & countdown PNG
    android_dirs = [
        os.path.join(ROOT, "android", "standard", "app", "src", "main", "res", "drawable-xxhdpi"),
        os.path.join(ROOT, "android", "countdown", "app", "src", "main", "res", "drawable-xxhdpi"),
    ]
    for adir in android_dirs:
        os.makedirs(adir, exist_ok=True)
        for name, img in sprites_96:
            img.save(os.path.join(adir, f"{name}.png"))

    # 2. iOS Assets.xcassets
    ios_assets = os.path.join(ROOT, "ios", "MotoNav", "Assets.xcassets")
    for name, img in sprites_96:
        imgset = os.path.join(ios_assets, f"{name}.imageset")
        os.makedirs(imgset, exist_ok=True)
        png_name = f"{name}@3x.png"
        img.save(os.path.join(imgset, png_name))
        contents = {
            "images": [
                {"idiom": "universal", "scale": "1x"},
                {"idiom": "universal", "scale": "2x"},
                {"filename": png_name, "idiom": "universal", "scale": "3x"},
            ],
            "info": {"author": "xcode", "version": 1},
        }
        with open(os.path.join(imgset, "Contents.json"), "w", encoding="utf-8", newline="\n") as f:
            json.dump(contents, f, indent=2)
            f.write("\n")

    # 3. ESP32 Firmware headers
    fw_targets = [
        os.path.join(ROOT, "firmware", "boards", "stopwatch", "MotoNav", "PlayerSprites.h"),
        os.path.join(ROOT, "firmware", "boards", "175", "MotoNav", "PlayerSprites.h"),
        os.path.join(ROOT, "firmware", "boards", "185b", "MotoNav", "PlayerSprites.h"),
    ]
    for fpath in fw_targets:
        export_firmware_header(fpath, sprites_48)

    if args.verify:
        for adir in android_dirs:
            for name, _ in sprites_96:
                p = os.path.join(adir, f"{name}.png")
                assert os.path.isfile(p), f"Missing {p}"
                with Image.open(p) as im:
                    assert im.size == (96, 96) and im.mode == "RGBA"
        for name, _ in sprites_96:
            p = os.path.join(ios_assets, f"{name}.imageset", f"{name}@3x.png")
            assert os.path.isfile(p), f"Missing {p}"
        for fpath in fw_targets:
            assert os.path.isfile(fpath) and os.path.getsize(fpath) > 50000, f"Invalid {fpath}"
        print(f"Verified {len(SPRITE_DEFS)} sprites across Android (x2), iOS, and ESP32 (x3).")


if __name__ == "__main__":
    main()
