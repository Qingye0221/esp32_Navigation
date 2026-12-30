package com.example.motonav;

import java.io.ByteArrayOutputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;

/** 从高德建筑差分图或离线楼块底图包提取路线两侧规整 OBB 3D 楼块（供固件 3D 视角实时渲染）。 */
public final class Building3DExtractor {
    private static final int MAX_BUILDINGS = 600;
    private static final int MAX_BLD_BYTES = 64 * 1024;
    private static final double CORRIDOR_M = 850.0;
    private static final double FALLBACK_RADIUS_M = 950.0;

    private Building3DExtractor() {}

    private static final class Pt {
        double x, y;
        Pt(double x, double y) { this.x = x; this.y = y; }
    }

    private static final class Bldg {
        int minx, miny, maxx, maxy;
        int heightM;
        double sortKey;
        Pt[] verts; // 严格 4 顶点逆时针 CCW 旋转矩形 (OBB)
    }

    /** 从高德建筑差分 RGB 图提取 3D 楼块 */
    public static byte[] extract(int[] marked, int w, int h, int x0, int y0, double mpp,
                                 int frameId, double[] routeXY, double cx, double cy) {
        if (marked == null || w <= 0 || h <= 0 || (long) w * h != marked.length) return null;
        byte[] mask = new byte[marked.length];
        int markedCnt = 0;
        for (int i = 0; i < marked.length; i++) {
            if (AmapBuildings.marked(marked[i])) {
                mask[i] = 1;
                markedCnt++;
            }
        }
        if (markedCnt == 0 || markedCnt > marked.length / 2) return null;
        return extractFromMask(mask, w, h, x0, y0, mpp, frameId, routeXY, cx, cy);
    }

    /** 从离线缓存的带楼块 RasterPacket 直接解码提取 3D 楼块（零重新抓图） */
    public static byte[] extractFromRasterPacket(byte[] packet, double[] routeXY, double cx, double cy) {
        if (!RasterPacket.isBuilding(packet) || RasterPacket.isDeflated(packet) || RasterPacket.isDelta(packet)) return null;
        int frameId = (packet[0] & 255) | ((packet[1] & 255) << 8);
        int x0 = (packet[2] & 255) | ((packet[3] & 255) << 8) | ((packet[4] & 255) << 16) | ((packet[5] & 255) << 24);
        int y0 = (packet[6] & 255) | ((packet[7] & 255) << 8) | ((packet[8] & 255) << 16) | ((packet[9] & 255) << 24);
        int w  = (packet[10] & 255) | ((packet[11] & 255) << 8);
        int h  = (packet[12] & 255) | ((packet[13] & 255) << 8);
        int flags = (packet[14] & 255) | ((packet[15] & 255) << 8);
        int mm = RasterPacket.decodeMm(flags);
        if (w <= 0 || h <= 0 || mm <= 0 || (long) w * h > 2_000_000L) return null;
        double mpp = mm / 1000.0;

        int total = w * h;
        byte[] mask = new byte[total];
        int pos = 16, k = 0, markedCnt = 0;
        while (pos < packet.length && k < total) {
            int v = packet[pos++] & 255;
            int run = (v >>> 4) + 1;
            if (run == 16) {
                if (pos >= packet.length) return null;
                run += packet[pos++] & 255;
            }
            if (run > total - k) return null;
            int c = v & 15;
            if (c >= 4) {
                for (int r = 0; r < run; r++) mask[k + r] = 1;
                markedCnt += run;
            }
            k += run;
        }
        if (k != total || markedCnt == 0) return null;
        return extractFromMask(mask, w, h, x0, y0, mpp, frameId, routeXY, cx, cy);
    }

    private static byte[] extractFromMask(byte[] rawMask, int w, int h, int x0, int y0, double mpp,
                                          int frameId, double[] routeXY, double cx, double cy) {
        // 1px 轻量 4-邻域腐蚀：断开相邻建筑之间的 1~2px 细桥粘连，显著提升独立楼块还原度
        byte[] mask = new byte[rawMask.length];
        for (int y = 1; y < h - 1; y++) {
            int row = y * w;
            for (int x = 1; x < w - 1; x++) {
                int idx = row + x;
                if (rawMask[idx] == 1 && rawMask[idx - 1] == 1 && rawMask[idx + 1] == 1 &&
                    rawMask[idx - w] == 1 && rawMask[idx + w] == 1) {
                    mask[idx] = 1;
                }
            }
        }

        boolean hasRoute = routeXY != null && routeXY.length >= 4;
        double maxDist2 = hasRoute ? (CORRIDOR_M * CORRIDOR_M) : (FALLBACK_RADIUS_M * FALLBACK_RADIUS_M);

        int[] queue = new int[Math.min(mask.length, 65536)];
        int[] edgeBuf = new int[16384];
        List<Bldg> list = new ArrayList<>();

        for (int i = 0; i < mask.length; i++) {
            if (mask[i] != 1) continue;
            int head = 0, tail = 1;
            queue[0] = i;
            mask[i] = 2;
            int edgeN = 0;
            double sumX = 0, sumY = 0;
            int minPx = i % w, maxPx = minPx, minPy = i / w, maxPy = minPy;

            while (head < tail) {
                int p = queue[head++];
                int px = p % w, py = p / w;
                sumX += px;
                sumY += py;
                if (px < minPx) minPx = px;
                if (px > maxPx) maxPx = px;
                if (py < minPy) minPy = py;
                if (py > maxPy) maxPy = py;

                boolean isEdge = (px == 0 || px + 1 == w || py == 0 || py + 1 == h);
                if (px > 0) {
                    if (mask[p - 1] == 1 && tail < queue.length) { mask[p - 1] = 2; queue[tail++] = p - 1; }
                    else if (mask[p - 1] == 0) isEdge = true;
                }
                if (px + 1 < w) {
                    if (mask[p + 1] == 1 && tail < queue.length) { mask[p + 1] = 2; queue[tail++] = p + 1; }
                    else if (mask[p + 1] == 0) isEdge = true;
                }
                if (py > 0) {
                    if (mask[p - w] == 1 && tail < queue.length) { mask[p - w] = 2; queue[tail++] = p - w; }
                    else if (mask[p - w] == 0) isEdge = true;
                }
                if (py + 1 < h) {
                    if (mask[p + w] == 1 && tail < queue.length) { mask[p + w] = 2; queue[tail++] = p + w; }
                    else if (mask[p + w] == 0) isEdge = true;
                }
                if (isEdge && edgeN < edgeBuf.length) {
                    edgeBuf[edgeN++] = p;
                }
            }

            // 腐蚀后有效面积门限适当放宽至 6 px
            if (tail < 6 || tail > mask.length / 8 || edgeN < 3) continue;
            int bw = maxPx - minPx + 1, bh = maxPy - minPy + 1;
            if (bw < 2 || bh < 2 || (long) tail * 10 < (long) bw * bh) continue;

            double wxCenter = x0 + (sumX / tail) * mpp;
            double wyCenter = y0 - (sumY / tail) * mpp;
            double dCar2 = (wxCenter - cx) * (wxCenter - cx) + (wyCenter - cy) * (wyCenter - cy);
            double dRoute2 = hasRoute ? distToRouteSq(wxCenter, wyCenter, routeXY) : dCar2;
            if (dRoute2 > maxDist2) continue;

            List<Pt> pts = new ArrayList<>(edgeN);
            for (int k = 0; k < edgeN; k++) {
                int p = edgeBuf[k];
                double wx = x0 + (p % w) * mpp;
                double wy = y0 - (p / w) * mpp;
                pts.add(new Pt(wx - x0, wy - y0));
            }
            List<Pt> hull = convexHullCCW(pts);
            if (hull.size() < 3) continue;

            // 大型/异形建筑（如椭圆体育场、弧形场馆）保留真实多边形轮廓（最多16顶点）；小楼保持规整矩形
            Pt[] poly;
            if (tail >= 36 && hull.size() >= 5) {
                poly = simplifyHull(hull, 16, Math.max(1.5, mpp * 0.9));
            } else {
                poly = minAreaOBB(hull, mpp * 0.6);
            }
            if (poly == null || poly.length < 3) continue;

            int minx = Integer.MAX_VALUE, miny = Integer.MAX_VALUE;
            int maxx = Integer.MIN_VALUE, maxy = Integer.MIN_VALUE;
            for (Pt pt : poly) {
                int rx = (int) Math.round(pt.x), ry = (int) Math.round(pt.y);
                if (rx < minx) minx = rx;
                if (rx > maxx) maxx = rx;
                if (ry < miny) miny = ry;
                if (ry > maxy) maxy = ry;
            }
            if (maxx - minx < 3 || maxy - miny < 3) continue;

            Bldg b = new Bldg();
            b.minx = minx; b.miny = miny; b.maxx = maxx; b.maxy = maxy;
            b.verts = poly;
            // 优先保留靠近当前车位且贴近路线的楼群（避免 1.5km 外的小平房挤占车头名额）
            b.sortKey = Math.sqrt(dCar2) * 0.55 + Math.sqrt(dRoute2) * 1.1;
            b.heightM = pickHeight(tail, wxCenter, wyCenter);
            list.add(b);
        }

        Collections.sort(list, new Comparator<Bldg>() {
            @Override public int compare(Bldg a, Bldg b) {
                return Double.compare(a.sortKey, b.sortKey);
            }
        });
        int count = Math.min(list.size(), MAX_BUILDINGS);

        ByteArrayOutputStream out = new ByteArrayOutputStream(12 + count * 30);
        writeU16(out, frameId);
        writeI32(out, x0);
        writeI32(out, y0);
        writeU16(out, count);
        for (int i = 0; i < count; i++) {
            Bldg b = list.get(i);
            writeI16(out, b.minx);
            writeI16(out, b.miny);
            writeI16(out, b.maxx);
            writeI16(out, b.maxy);
            out.write(b.heightM & 0xFF);
            out.write(b.verts.length & 0xFF);
            for (int v = 0; v < b.verts.length; v++) {
                writeI16(out, (int) Math.round(b.verts[v].x));
                writeI16(out, (int) Math.round(b.verts[v].y));
            }
        }
        byte[] packed = compressZbld(out.toByteArray());
        return packed.length <= MAX_BLD_BYTES ? packed : null;
    }

    /** 将 TYPE_BLD3D 数据压缩为 ZBLD（'Z','B','L','D' + u32 rawLen + zlib），仅当压缩后更小时启用 */
    public static byte[] compressZbld(byte[] raw) {
        if (raw == null || raw.length < 16) return raw;
        java.util.zip.Deflater deflater = new java.util.zip.Deflater(java.util.zip.Deflater.DEFAULT_COMPRESSION);
        ByteArrayOutputStream out = new ByteArrayOutputStream(raw.length);
        out.write('Z'); out.write('B'); out.write('L'); out.write('D');
        writeI32(out, raw.length);
        deflater.setInput(raw);
        deflater.finish();
        byte[] buf = new byte[2048];
        while (!deflater.finished()) {
            int n = deflater.deflate(buf);
            if (n > 0) out.write(buf, 0, n);
        }
        deflater.end();
        byte[] compressed = out.toByteArray();
        return compressed.length < raw.length ? compressed : raw;
    }

    /** 对凸包做角度/距离抽稀，保留真实轮廓并限制最大顶点数 */
    private static Pt[] simplifyHull(List<Pt> hull, int maxVerts, double minDist) {
        if (hull.size() <= maxVerts) return hull.toArray(new Pt[0]);
        List<Pt> cur = new ArrayList<>(hull);
        double tol = minDist;
        while (cur.size() > maxVerts && tol < 40.0) {
            List<Pt> next = new ArrayList<>(cur.size());
            int n = cur.size();
            for (int i = 0; i < n; i++) {
                Pt p = cur.get(i);
                if (next.isEmpty()) { next.add(p); continue; }
                Pt prev = next.get(next.size() - 1);
                if (Math.hypot(p.x - prev.x, p.y - prev.y) >= tol) next.add(p);
            }
            if (next.size() >= 3) cur = next;
            tol *= 1.35;
        }
        if (cur.size() > maxVerts) {
            Pt[] sampled = new Pt[maxVerts];
            for (int i = 0; i < maxVerts; i++) {
                sampled[i] = cur.get((i * cur.size()) / maxVerts);
            }
            return sampled;
        }
        return cur.toArray(new Pt[0]);
    }

    /** 修正后的城市楼高分布：紧凑塔楼偏高，超大扁平商场/厂房给中低高度 */
    private static int pickHeight(int areaPx, double wx, double wy) {
        int h = (int) (Math.abs(Math.round(wx * 13 + wy * 29)) % 5);
        if (areaPx >= 420) return 14 + h * 2; // 大型商场/厂房/场馆：14~22m
        if (areaPx >= 120) return 24 + h * 4; // 典型高层住宅/写字楼塔楼：24~40m
        if (areaPx >= 40)  return 16 + h * 3; // 多层/小高层住宅：16~28m
        return 10 + h * 2;                    // 小型临街建筑：10~18m
    }

    /** 对凸包计算最小面积外接旋转矩形（严格逆时针 CCW 4 顶点） */
    private static Pt[] minAreaOBB(List<Pt> hull, double pad) {
        int n = hull.size();
        if (n < 3) return null;
        double bestArea = Double.MAX_VALUE;
        double bestUx = 1, bestUy = 0;
        double bMinU = 0, bMaxU = 0, bMinV = 0, bMaxV = 0;

        for (int i = 0; i < n; i++) {
            Pt a = hull.get(i);
            Pt b = hull.get((i + 1) % n);
            double ex = b.x - a.x, ey = b.y - a.y;
            double len = Math.hypot(ex, ey);
            if (len < 1e-6) continue;
            double ux = ex / len, uy = ey / len;
            double vx = -uy, vy = ux;
            double minU = Double.MAX_VALUE, maxU = -Double.MAX_VALUE;
            double minV = Double.MAX_VALUE, maxV = -Double.MAX_VALUE;
            for (int k = 0; k < n; k++) {
                Pt p = hull.get(k);
                double pu = p.x * ux + p.y * uy;
                double pv = p.x * vx + p.y * vy;
                if (pu < minU) minU = pu;
                if (pu > maxU) maxU = pu;
                if (pv < minV) minV = pv;
                if (pv > maxV) maxV = pv;
            }
            double area = (maxU - minU) * (maxV - minV);
            if (area < bestArea) {
                bestArea = area;
                bestUx = ux; bestUy = uy;
                bMinU = minU; bMaxU = maxU;
                bMinV = minV; bMaxV = maxV;
            }
        }
        if (bestArea == Double.MAX_VALUE) return null;
        bMinU -= pad; bMaxU += pad;
        bMinV -= pad; bMaxV += pad;
        double vx = -bestUy, vy = bestUx;
        // (minU, minV) -> (maxU, minV) -> (maxU, maxV) -> (minU, maxV) 在右手系下严格逆时针 CCW
        return new Pt[] {
            new Pt(bMinU * bestUx + bMinV * vx, bMinU * bestUy + bMinV * vy),
            new Pt(bMaxU * bestUx + bMinV * vx, bMaxU * bestUy + bMinV * vy),
            new Pt(bMaxU * bestUx + bMaxV * vx, bMaxU * bestUy + bMaxV * vy),
            new Pt(bMinU * bestUx + bMaxV * vx, bMinU * bestUy + bMaxV * vy)
        };
    }

    private static double distToRouteSq(double px, double py, double[] routeXY) {
        double best = Double.MAX_VALUE;
        for (int i = 0; i + 3 < routeXY.length; i += 2) {
            double ax = routeXY[i], ay = routeXY[i + 1];
            double bx = routeXY[i + 2], by = routeXY[i + 3];
            double dx = bx - ax, dy = by - ay;
            double len2 = dx * dx + dy * dy;
            double t = len2 > 1e-6 ? ((px - ax) * dx + (py - ay) * dy) / len2 : 0.0;
            if (t < 0.0) t = 0.0;
            else if (t > 1.0) t = 1.0;
            double cx = ax + t * dx - px, cy = ay + t * dy - py;
            double d2 = cx * cx + cy * cy;
            if (d2 < best) best = d2;
        }
        return best;
    }

    private static double cross(Pt o, Pt a, Pt b) {
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
    }

    private static List<Pt> convexHullCCW(List<Pt> pts) {
        Collections.sort(pts, new Comparator<Pt>() {
            @Override public int compare(Pt a, Pt b) {
                int c = Double.compare(a.x, b.x);
                return c != 0 ? c : Double.compare(a.y, b.y);
            }
        });
        int n = pts.size();
        List<Pt> hull = new ArrayList<>(n);
        for (int i = 0; i < n; i++) {
            Pt p = pts.get(i);
            while (hull.size() >= 2 && cross(hull.get(hull.size() - 2), hull.get(hull.size() - 1), p) <= 0) {
                hull.remove(hull.size() - 1);
            }
            hull.add(p);
        }
        int lower = hull.size() + 1;
        for (int i = n - 2; i >= 0; i--) {
            Pt p = pts.get(i);
            while (hull.size() >= lower && cross(hull.get(hull.size() - 2), hull.get(hull.size() - 1), p) <= 0) {
                hull.remove(hull.size() - 1);
            }
            hull.add(p);
        }
        if (hull.size() > 1) hull.remove(hull.size() - 1);
        return hull;
    }

    private static void writeU16(ByteArrayOutputStream out, int v) {
        out.write(v & 0xFF);
        out.write((v >>> 8) & 0xFF);
    }

    private static void writeI16(ByteArrayOutputStream out, int v) {
        out.write(v & 0xFF);
        out.write((v >>> 8) & 0xFF);
    }

    private static void writeI32(ByteArrayOutputStream out, int v) {
        out.write(v & 0xFF);
        out.write((v >>> 8) & 0xFF);
        out.write((v >>> 16) & 0xFF);
        out.write((v >>> 24) & 0xFF);
    }
}
