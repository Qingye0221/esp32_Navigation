package com.yuminaga.motonav;

import java.io.ByteArrayOutputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;

/** 从高德建筑差分图提取路线两侧极简凸包 3D 楼块（供固件 ST_3D 主题实时渲染）。 */
public final class Building3DExtractor {
    private static final int MAX_BUILDINGS = 120;
    private static final int MAX_VERTS = 8;
    private static final double CORRIDOR_M = 120.0;
    private static final double FALLBACK_RADIUS_M = 360.0;

    private Building3DExtractor() {}

    private static final class Pt {
        double x, y;
        Pt(double x, double y) { this.x = x; this.y = y; }
    }

    private static final class Bldg {
        int minx, miny, maxx, maxy;
        int heightM;
        double sortDist2;
        List<Pt> verts;
    }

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

        boolean hasRoute = routeXY != null && routeXY.length >= 4;
        double maxDist2 = hasRoute ? (CORRIDOR_M * CORRIDOR_M) : (FALLBACK_RADIUS_M * FALLBACK_RADIUS_M);

        int[] queue = new int[Math.min(marked.length, 65536)];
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

            if (tail < 12 || tail > marked.length / 8 || edgeN < 3) continue;
            int bw = maxPx - minPx + 1, bh = maxPy - minPy + 1;
            if (bw < 2 || bh < 2 || (long) tail * 8 < (long) bw * bh) continue;

            double wxCenter = x0 + (sumX / tail) * mpp;
            double wyCenter = y0 - (sumY / tail) * mpp;
            double d2 = hasRoute
                ? distToRouteSq(wxCenter, wyCenter, routeXY)
                : ((wxCenter - cx) * (wxCenter - cx) + (wyCenter - cy) * (wyCenter - cy));
            if (d2 > maxDist2) continue;

            List<Pt> pts = new ArrayList<>(edgeN);
            for (int k = 0; k < edgeN; k++) {
                int p = edgeBuf[k];
                double wx = x0 + (p % w) * mpp;
                double wy = y0 - (p / w) * mpp;
                pts.add(new Pt(wx - x0, wy - y0));
            }
            List<Pt> hull = convexHullCCW(pts);
            if (hull.size() < 3) continue;
            simplifyConvex(hull, MAX_VERTS);
            if (hull.size() < 3) continue;

            int minx = Integer.MAX_VALUE, miny = Integer.MAX_VALUE;
            int maxx = Integer.MIN_VALUE, maxy = Integer.MIN_VALUE;
            for (Pt pt : hull) {
                int rx = (int) Math.round(pt.x), ry = (int) Math.round(pt.y);
                if (rx < minx) minx = rx;
                if (rx > maxx) maxx = rx;
                if (ry < miny) miny = ry;
                if (ry > maxy) maxy = ry;
            }
            if (maxx - minx < 3 || maxy - miny < 3) continue;

            Bldg b = new Bldg();
            b.minx = minx; b.miny = miny; b.maxx = maxx; b.maxy = maxy;
            b.verts = hull;
            b.sortDist2 = d2;
            b.heightM = pickHeight(tail, wxCenter, wyCenter);
            list.add(b);
        }

        Collections.sort(list, new Comparator<Bldg>() {
            @Override public int compare(Bldg a, Bldg b) {
                return Double.compare(a.sortDist2, b.sortDist2);
            }
        });
        int count = Math.min(list.size(), MAX_BUILDINGS);

        ByteArrayOutputStream out = new ByteArrayOutputStream(12 + count * 36);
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
            out.write(b.verts.size() & 0xFF);
            for (Pt pt : b.verts) {
                writeI16(out, (int) Math.round(pt.x));
                writeI16(out, (int) Math.round(pt.y));
            }
        }
        return out.toByteArray();
    }

    private static int pickHeight(int areaPx, double wx, double wy) {
        int h = (int) (Math.abs(Math.round(wx * 13 + wy * 29)) % 4);
        if (areaPx >= 450) return 30 + h * 4;
        if (areaPx >= 180) return 20 + h * 3;
        if (areaPx >= 60)  return 14 + h * 2;
        return 10 + h * 2;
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

    private static void simplifyConvex(List<Pt> hull, int maxV) {
        while (hull.size() > maxV) {
            int n = hull.size();
            int bestIdx = 0;
            double minArea = Double.MAX_VALUE;
            for (int i = 0; i < n; i++) {
                Pt prev = hull.get((i + n - 1) % n);
                Pt cur  = hull.get(i);
                Pt next = hull.get((i + 1) % n);
                double area = Math.abs(cross(prev, cur, next));
                if (area < minArea) {
                    minArea = area;
                    bestIdx = i;
                }
            }
            hull.remove(bestIdx);
        }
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
