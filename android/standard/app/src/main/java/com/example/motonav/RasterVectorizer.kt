package com.example.motonav

import kotlin.math.abs
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

/**
 * 高德端侧矢量化引擎（零 OSM 请求）：
 * 将高德 SDK 分类栅格（RasterPacket）就地转化为纯矢量 Feature 列表并打包为 TYPE_CHUNK (ZCHK)。
 * - 水系(3) / 绿地(2) -> Moore-Neighbor 轮廓追踪 + Douglas-Peucker 简化多边形
 * - 道路(1) -> Zhang-Suen 细化中心线骨架 + 局部路宽分级 + 折线追踪简化
 */
object RasterVectorizer {

    private data class DecodedGrid(
        val frameId: Int,
        val x0: Int,
        val y0: Int,
        val w: Int,
        val h: Int,
        val mpp: Double,
        val pixels: ByteArray
    )

    /** 从高德标准 RLE RasterPacket（16x16 分块索引）解码并矢量化 */
    fun vectorizePacket(
        packet: ByteArray,
        cx: Double,
        cy: Double,
        half: Double,
        maxBytes: Int,
        maxFeat: Int,
        shouldCancel: () -> Boolean = { false }
    ): ByteArray? {
        val grid = decodeRasterPacket(packet) ?: return null
        return vectorizeGrid(grid.frameId, grid.x0, grid.y0, grid.w, grid.h, grid.mpp, grid.pixels,
            cx, cy, half, maxBytes, maxFeat, shouldCancel)
    }

    fun vectorizeGrid(
        frameId: Int,
        x0: Int,
        y0: Int,
        w: Int,
        h: Int,
        mpp: Double,
        pixels: ByteArray,
        cx: Double,
        cy: Double,
        half: Double,
        maxBytes: Int,
        maxFeat: Int,
        shouldCancel: () -> Boolean = { false }
    ): ByteArray {
        val step = if (w >= 900) 2 else 1
        val gw = w / step
        val gh = h / step
        val gmpp = mpp * step

        val road = ByteArray(gw * gh)
        val park = ByteArray(gw * gh)
        val water = ByteArray(gw * gh)

        for (gy in 0 until gh) {
            if ((gy and 31) == 0 && shouldCancel()) throw InterruptedException()
            val sy = gy * step
            for (gx in 0 until gw) {
                val sx = gx * step
                var hasRoad = false
                var parkCnt = 0
                var waterCnt = 0
                for (dy in 0 until step) {
                    val row = (sy + dy) * w + sx
                    for (dx in 0 until step) {
                        val c = pixels[row + dx].toInt() and 15
                        if (c == 1) hasRoad = true
                        else if (c == 2) parkCnt++
                        else if (c == 3) waterCnt++
                    }
                }
                val idx = gy * gw + gx
                if (hasRoad) road[idx] = 1
                if (waterCnt >= (if (step == 2) 2 else 1)) water[idx] = 1
                else if (parkCnt >= (if (step == 2) 2 else 1)) park[idx] = 1
            }
        }

        val features = ArrayList<MapGeo.Feature>(512)
        tracePolygons(water, gw, gh, x0, y0, gmpp, MapGeo.CLS_WATER, features, shouldCancel)
        tracePolygons(park, gw, gh, x0, y0, gmpp, MapGeo.CLS_PARK, features, shouldCancel)
        traceRoads(road, gw, gh, x0, y0, gmpp, features, shouldCancel)

        return MapGeo.encodeChunkCompressed(frameId, cx, cy, half, features, maxBytes, maxFeat)
    }

    private fun decodeRasterPacket(p: ByteArray): DecodedGrid? {
        if (p.size < 16) return null
        val flags = (p[14].toInt() and 255) or ((p[15].toInt() and 255) shl 8)
        if ((flags and (RasterPacket.FLAG_PALETTE or RasterPacket.FLAG_DEFLATE or RasterPacket.FLAG_DELTA)) != 0) {
            return null
        }
        val frameId = (p[0].toInt() and 255) or ((p[1].toInt() and 255) shl 8)
        val x0 = (p[2].toInt() and 255) or ((p[3].toInt() and 255) shl 8) or
            ((p[4].toInt() and 255) shl 16) or ((p[5].toInt() and 255) shl 24)
        val y0 = (p[6].toInt() and 255) or ((p[7].toInt() and 255) shl 8) or
            ((p[8].toInt() and 255) shl 16) or ((p[9].toInt() and 255) shl 24)
        val w = (p[10].toInt() and 255) or ((p[11].toInt() and 255) shl 8)
        val h = (p[12].toInt() and 255) or ((p[13].toInt() and 255) shl 8)
        val mm = RasterPacket.decodeMm(flags)
        if (w <= 0 || h <= 0 || mm <= 0) return null

        val total = w * h
        val out = ByteArray(total)
        var pos = 16
        var k = 0
        while (pos < p.size && k < total) {
            val b = p[pos++].toInt() and 255
            val c = (b and 15).toByte()
            var run = (b ushr 4) + 1
            if ((b ushr 4) == 15) {
                if (pos >= p.size) return null
                run = 16 + (p[pos++].toInt() and 255)
            }
            if (run > total - k) return null
            if (c.toInt() != 0) {
                for (i in 0 until run) out[k + i] = c
            }
            k += run
        }
        if (k != total) return null
        return DecodedGrid(frameId, x0, y0, w, h, mm / 1000.0, out)
    }

    private fun tracePolygons(
        mask: ByteArray, gw: Int, gh: Int,
        x0: Int, y0: Int, mpp: Double, cls: Int,
        out: MutableList<MapGeo.Feature>, shouldCancel: () -> Boolean
    ) {
        val visited = BooleanArray(gw * gh)
        val queue = IntArray(gw * gh)
        // 8邻域顺时针方向：E, SE, S, SW, W, NW, N, NE
        val dx8 = intArrayOf(1, 1, 0, -1, -1, -1, 0, 1)
        val dy8 = intArrayOf(0, 1, 1, 1, 0, -1, -1, -1)

        for (sy in 1 until gh - 1) {
            if ((sy and 31) == 0 && shouldCancel()) throw InterruptedException()
            for (sx in 1 until gw - 1) {
                val startIdx = sy * gw + sx
                if (mask[startIdx].toInt() == 0 || visited[startIdx]) continue
                if (mask[startIdx - 1].toInt() != 0) continue // 只从左边缘起点出发

                // BFS 标记连通域并统计面积
                var qh = 0; var qt = 0
                queue[qt++] = startIdx
                visited[startIdx] = true
                while (qh < qt) {
                    val cur = queue[qh++]
                    val cx = cur % gw; val cy = cur / gw
                    if (cx > 0 && mask[cur - 1].toInt() != 0 && !visited[cur - 1]) { visited[cur - 1] = true; queue[qt++] = cur - 1 }
                    if (cx + 1 < gw && mask[cur + 1].toInt() != 0 && !visited[cur + 1]) { visited[cur + 1] = true; queue[qt++] = cur + 1 }
                    if (cy > 0 && mask[cur - gw].toInt() != 0 && !visited[cur - gw]) { visited[cur - gw] = true; queue[qt++] = cur - gw }
                    if (cy + 1 < gh && mask[cur + gw].toInt() != 0 && !visited[cur + gw]) { visited[cur + gw] = true; queue[qt++] = cur + gw }
                }
                if (qt < 12) continue

                // Moore-Neighbor 外轮廓追踪
                val poly = ArrayList<Double>(128)
                var bx = sx; var by = sy
                var backDir = 4 // 从左边(W)进入
                var steps = 0
                val maxSteps = min(16000, qt * 4 + 32)
                do {
                    poly.add(x0 + (bx + 0.5) * mpp)
                    poly.add(y0 - (by + 0.5) * mpp)
                    var found = false
                    val startDir = (backDir + 1) and 7
                    for (k in 0 until 8) {
                        val d = (startDir + k) and 7
                        val nx = bx + dx8[d]
                        val ny = by + dy8[d]
                        if (nx in 0 until gw && ny in 0 until gh && mask[ny * gw + nx].toInt() != 0) {
                            bx = nx; by = ny
                            backDir = (d + 4) and 7
                            found = true
                            break
                        }
                    }
                    if (!found) break
                    steps++
                } while ((bx != sx || by != sy) && steps < maxSteps)

                if (poly.size >= 6) {
                    val simp = MapGeo.simplify(poly.toDoubleArray(), max(2.5, mpp * 0.75))
                    if (simp.size >= 6) {
                        out.add(MapGeo.Feature(cls, true, simp))
                    }
                }
            }
        }
    }

    private fun traceRoads(
        roadMask: ByteArray, gw: Int, gh: Int,
        x0: Int, y0: Int, mpp: Double,
        out: MutableList<MapGeo.Feature>, shouldCancel: () -> Boolean
    ) {
        val skel = roadMask.clone()
        val toZero = IntArray(gw * gh)

        // Zhang-Suen 迭代细化（完整收敛，最多 24 轮），确保宽主干道彻底细化为 1px 中心线
        for (iter in 0 until 24) {
            if (shouldCancel()) throw InterruptedException()
            var changed = false
            for (phase in 0..1) {
                var zc = 0
                for (y in 1 until gh - 1) {
                    val row = y * gw
                    for (x in 1 until gw - 1) {
                        val idx = row + x
                        if (skel[idx].toInt() == 0) continue
                        val p2 = skel[idx - gw].toInt()
                        val p3 = skel[idx - gw + 1].toInt()
                        val p4 = skel[idx + 1].toInt()
                        val p5 = skel[idx + gw + 1].toInt()
                        val p6 = skel[idx + gw].toInt()
                        val p7 = skel[idx + gw - 1].toInt()
                        val p8 = skel[idx - 1].toInt()
                        val p9 = skel[idx - gw - 1].toInt()

                        val bp = p2 + p3 + p4 + p5 + p6 + p7 + p8 + p9
                        if (bp < 2 || bp > 6) continue

                        var ap = 0
                        if (p2 == 0 && p3 == 1) ap++
                        if (p3 == 0 && p4 == 1) ap++
                        if (p4 == 0 && p5 == 1) ap++
                        if (p5 == 0 && p6 == 1) ap++
                        if (p6 == 0 && p7 == 1) ap++
                        if (p7 == 0 && p8 == 1) ap++
                        if (p8 == 0 && p9 == 1) ap++
                        if (p9 == 0 && p2 == 1) ap++
                        if (ap != 1) continue

                        val cond = if (phase == 0) {
                            (p2 * p4 * p6 == 0) && (p4 * p6 * p8 == 0)
                        } else {
                            (p2 * p4 * p8 == 0) && (p2 * p6 * p8 == 0)
                        }
                        if (cond) toZero[zc++] = idx
                    }
                }
                if (zc > 0) {
                    changed = true
                    for (i in 0 until zc) skel[toZero[i]] = 0
                }
            }
            if (!changed) break
        }

        // 1. 消除 4-邻域 L 型冗余角点（避免直路被判定成 deg>=3 的假交叉口而切碎）
        for (y in 1 until gh - 1) {
            val row = y * gw
            for (x in 1 until gw - 1) {
                val idx = row + x
                if (skel[idx].toInt() == 0) continue
                val n = skel[idx - gw].toInt()
                val s = skel[idx + gw].toInt()
                val w = skel[idx - 1].toInt()
                val e = skel[idx + 1].toInt()
                val nw = skel[idx - gw - 1].toInt()
                val ne = skel[idx - gw + 1].toInt()
                val sw = skel[idx + gw - 1].toInt()
                val se = skel[idx + gw + 1].toInt()
                val corner = (n == 1 && e == 1 && s == 0 && w == 0 && sw == 0) ||
                             (e == 1 && s == 1 && w == 0 && n == 0 && nw == 0) ||
                             (s == 1 && w == 1 && n == 0 && e == 0 && ne == 0) ||
                             (w == 1 && n == 1 && e == 0 && s == 0 && se == 0)
                if (corner) skel[idx] = 0
            }
        }

        val dx8 = intArrayOf(1, 1, 0, -1, -1, -1, 0, 1)
        val dy8 = intArrayOf(0, 1, 1, 1, 0, -1, -1, -1)

        fun degree(x: Int, y: Int): Int {
            var d = 0
            for (k in 0 until 8) {
                val nx = x + dx8[k]; val ny = y + dy8[k]
                if (nx in 0 until gw && ny in 0 until gh && skel[ny * gw + nx].toInt() != 0) d++
            }
            return d
        }

        // 2. 短毛刺剪枝：消除 <= 4 格的假分支，防止路边锯齿凸起打断主路
        for (y in 1 until gh - 1) {
            for (x in 1 until gw - 1) {
                if (skel[y * gw + x].toInt() == 0 || degree(x, y) != 1) continue
                val spur = IntArray(5)
                spur[0] = y * gw + x
                var len = 1
                var px = x; var py = y
                var cx = x; var cy = y
                var hitJunction = false
                while (len <= 4) {
                    var nx = -1; var ny = -1
                    for (k in 0 until 8) {
                        val tx = cx + dx8[k]; val ty = cy + dy8[k]
                        if (tx !in 1 until gw - 1 || ty !in 1 until gh - 1) continue
                        if (tx == px && ty == py) continue
                        if (skel[ty * gw + tx].toInt() != 0) { nx = tx; ny = ty; break }
                    }
                    if (nx < 0) break
                    val d = degree(nx, ny)
                    if (d >= 3) { hitJunction = true; break }
                    if (d != 2) break
                    spur[len++] = ny * gw + nx
                    px = cx; py = cy
                    cx = nx; cy = ny
                }
                if (hitJunction && len <= 4) {
                    for (i in 0 until len) skel[spur[i]] = 0
                }
            }
        }

        val visited = BooleanArray(gw * gh)

        fun emitChain(sx: Int, sy: Int, firstNx: Int, firstNy: Int) {
            val pts = ArrayList<Double>(32)
            val gxList = ArrayList<Int>(32)
            pts.add(x0 + (sx + 0.5) * mpp); pts.add(y0 - (sy + 0.5) * mpp)
            gxList.add(sx); gxList.add(sy)

            var px = sx; var py = sy
            var cx = firstNx; var cy = firstNy
            while (true) {
                val cIdx = cy * gw + cx
                visited[cIdx] = true
                pts.add(x0 + (cx + 0.5) * mpp); pts.add(y0 - (cy + 0.5) * mpp)
                gxList.add(cx); gxList.add(cy)

                val deg = degree(cx, cy)
                if (deg != 2) break

                var nx = -1; var ny = -1
                for (k in 0 until 8) {
                    val tx = cx + dx8[k]; val ty = cy + dy8[k]
                    if (tx !in 1 until gw - 1 || ty !in 1 until gh - 1) continue
                    if (tx == px && ty == py) continue
                    if (skel[ty * gw + tx].toInt() != 0) {
                        nx = tx; ny = ty
                        break
                    }
                }
                if (nx < 0 || (nx == sx && ny == sy)) break
                if (visited[ny * gw + nx]) {
                    pts.add(x0 + (nx + 0.5) * mpp); pts.add(y0 - (ny + 0.5) * mpp)
                    break
                }
                px = cx; py = cy
                cx = nx; cy = ny
            }

            if (pts.size < 4) return
            val rawArr = pts.toDoubleArray()
            val nPts = rawArr.size / 2
            // 3. 端点固定 3 轮滑动平均平滑：消除 4m 像素网格锯齿，保持路口端点不动
            if (nPts >= 3) {
                var cur = rawArr
                repeat(3) {
                    val nxt = cur.clone()
                    for (i in 1 until nPts - 1) {
                        nxt[2 * i] = 0.25 * cur[2 * (i - 1)] + 0.5 * cur[2 * i] + 0.25 * cur[2 * (i + 1)]
                        nxt[2 * i + 1] = 0.25 * cur[2 * (i - 1) + 1] + 0.5 * cur[2 * i + 1] + 0.25 * cur[2 * (i + 1) + 1]
                    }
                    cur = nxt
                }
                for (i in cur.indices) rawArr[i] = cur[i]
            }
            val cls = estimateRoadClass(roadMask, gw, gh, gxList, mpp)
            val simp = MapGeo.simplify(rawArr, max(4.5, mpp * 1.25))
            if (simp.size >= 4) {
                out.add(MapGeo.Feature(cls, false, simp))
            }
        }

        // 先从端点与交叉口出发追踪线段
        for (y in 1 until gh - 1) {
            if ((y and 31) == 0 && shouldCancel()) throw InterruptedException()
            for (x in 1 until gw - 1) {
                val idx = y * gw + x
                if (skel[idx].toInt() == 0) continue
                val deg = degree(x, y)
                if (deg == 0 || deg == 2) continue
                visited[idx] = true
                for (k in 0 until 8) {
                    val nx = x + dx8[k]; val ny = y + dy8[k]
                    if (nx in 1 until gw - 1 && ny in 1 until gh - 1 &&
                        skel[ny * gw + nx].toInt() != 0 && !visited[ny * gw + nx]) {
                        emitChain(x, y, nx, ny)
                    }
                }
            }
        }

        // 兜底追踪纯闭合环路
        for (y in 1 until gh - 1) {
            for (x in 1 until gw - 1) {
                val idx = y * gw + x
                if (skel[idx].toInt() == 0 || visited[idx]) continue
                visited[idx] = true
                for (k in 0 until 8) {
                    val nx = x + dx8[k]; val ny = y + dy8[k]
                    if (nx in 1 until gw - 1 && ny in 1 until gh - 1 &&
                        skel[ny * gw + nx].toInt() != 0 && !visited[ny * gw + nx]) {
                        emitChain(x, y, nx, ny)
                        break
                    }
                }
            }
        }
    }

    private fun estimateRoadClass(roadMask: ByteArray, gw: Int, gh: Int, gxList: List<Int>, mpp: Double): Int {
        val count = gxList.size / 2
        if (count == 0) return 4
        val mid = count / 2
        val x = gxList[2 * mid]
        val y = gxList[2 * mid + 1]
        var hSpan = 1
        var vSpan = 1
        for (d in 1..6) {
            if (x + d < gw && roadMask[y * gw + x + d].toInt() != 0) hSpan++ else break
        }
        for (d in 1..6) {
            if (x - d >= 0 && roadMask[y * gw + x - d].toInt() != 0) hSpan++ else break
        }
        for (d in 1..6) {
            if (y + d < gh && roadMask[(y + d) * gw + x].toInt() != 0) vSpan++ else break
        }
        for (d in 1..6) {
            if (y - d >= 0 && roadMask[(y - d) * gw + x].toInt() != 0) vSpan++ else break
        }
        val widthM = min(hSpan, vSpan) * mpp
        return when {
            widthM >= 22.0 -> 1
            widthM >= 15.0 -> 2
            widthM >= 10.0 -> 3
            widthM >= 6.0 -> 4
            else -> 5
        }
    }
}
