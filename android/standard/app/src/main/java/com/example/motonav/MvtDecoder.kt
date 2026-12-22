package com.example.motonav

import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.util.zip.GZIPInputStream
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.atan
import kotlin.math.exp
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sinh

/**
 * 轻量级 Mapbox Vector Tile (MVT v2) 纯 Kotlin Protobuf 解码器（零第三方依赖）。
 * 负责将 OSM 矢量瓦片解析为：
 * 1. MapGeo.Feature 列表（道路 CLS 1..5、水系 CLS_WATER、绿地 CLS_PARK）
 * 2. 高精度 3D 建筑列表（保留真实 render_height / height / building:levels 楼高）
 */
object MvtDecoder {

    data class OsmBuilding(
        val pts: DoubleArray, // 平面米坐标 [x0,y0,...]（闭合去掉重复尾点）
        val heightM: Int,
        val minx: Int,
        val miny: Int,
        val maxx: Int,
        val maxy: Int
    )

    data class TileResult(
        val features: List<MapGeo.Feature>,
        val buildings: List<OsmBuilding>
    )

    private class PbReader(private val buf: ByteArray, private val end: Int = buf.size) {
        var pos = 0

        fun hasMore() = pos < end

        fun readVarint(): Long {
            var shift = 0
            var result = 0L
            while (pos < end) {
                val b = buf[pos++].toInt() and 0xFF
                result = result or ((b and 0x7F).toLong() shl shift)
                if ((b and 0x80) == 0) return result
                shift += 7
                if (shift > 63) break
            }
            return result
        }

        fun readBytesSlice(): Pair<Int, Int> {
            val len = readVarint().toInt().coerceAtLeast(0)
            val s = pos
            val e = min(end, pos + len)
            pos = e
            return s to e
        }

        fun skipField(wireType: Int) {
            when (wireType) {
                0 -> readVarint()
                1 -> pos = min(end, pos + 8)
                2 -> {
                    val len = readVarint().toInt().coerceAtLeast(0)
                    pos = min(end, pos + len)
                }
                5 -> pos = min(end, pos + 4)
                else -> pos = end
            }
        }
    }

    private sealed class TagVal {
        class Str(val v: String) : TagVal()
        class Num(val v: Double) : TagVal()
        class BoolVal(val v: Boolean) : TagVal()
    }

    private fun zigZag(v: Long): Int = ((v ushr 1) xor -(v and 1L)).toInt()

    private fun maybeGunzip(raw: ByteArray): ByteArray {
        if (raw.size >= 2 && raw[0] == 0x1F.toByte() && raw[1] == 0x8B.toByte()) {
            GZIPInputStream(ByteArrayInputStream(raw)).use { gis ->
                return gis.readBytes()
            }
        }
        return raw
    }

    private fun tilePixelToLatLng(z: Int, tx: Int, ty: Int, px: Double, py: Double, extent: Int): DoubleArray {
        val n = (1 shl z).toDouble()
        val lng = ((tx + px / extent) / n) * 360.0 - 180.0
        val latRad = atan(sinh(PI * (1.0 - 2.0 * (ty + py / extent) / n)))
        val lat = Math.toDegrees(latRad)
        return MapGeo.wgsToGcj(lat, lng)
    }

    fun decode(rawPbf: ByteArray, z: Int, tx: Int, ty: Int, frame: MapGeo.Frame, includeBuildings: Boolean): TileResult {
        val data = maybeGunzip(rawPbf)
        val r = PbReader(data)
        val features = ArrayList<MapGeo.Feature>(256)
        val buildings = ArrayList<OsmBuilding>(128)

        while (r.hasMore()) {
            val tag = r.readVarint().toInt()
            val field = tag ushr 3
            val wire = tag and 7
            if (field == 3 && wire == 2) {
                val (ls, le) = r.readBytesSlice()
                parseLayer(data, ls, le, z, tx, ty, frame, includeBuildings, features, buildings)
            } else {
                r.skipField(wire)
            }
        }
        return TileResult(features, buildings)
    }

    private fun parseLayer(
        buf: ByteArray, start: Int, end: Int,
        z: Int, tx: Int, ty: Int, frame: MapGeo.Frame, includeBuildings: Boolean,
        outFeatures: MutableList<MapGeo.Feature>, outBuildings: MutableList<OsmBuilding>
    ) {
        val r = PbReader(buf, end)
        r.pos = start
        var name = ""
        var extent = 4096
        val keys = ArrayList<String>(32)
        val vals = ArrayList<TagVal?>(32)
        val rawFeats = ArrayList<Pair<Int, Int>>(128)

        while (r.hasMore()) {
            val tag = r.readVarint().toInt()
            val field = tag ushr 3
            val wire = tag and 7
            when (field) {
                1 -> if (wire == 2) {
                    val (s, e) = r.readBytesSlice()
                    name = String(buf, s, e - s, Charsets.UTF_8)
                } else r.skipField(wire)
                2 -> if (wire == 2) rawFeats.add(r.readBytesSlice()) else r.skipField(wire)
                3 -> if (wire == 2) {
                    val (s, e) = r.readBytesSlice()
                    keys.add(String(buf, s, e - s, Charsets.UTF_8))
                } else r.skipField(wire)
                4 -> if (wire == 2) {
                    val (s, e) = r.readBytesSlice()
                    vals.add(parseValue(buf, s, e))
                } else r.skipField(wire)
                5 -> if (wire == 0) extent = r.readVarint().toInt().coerceAtLeast(256) else r.skipField(wire)
                else -> r.skipField(wire)
            }
        }

        val lname = name.lowercase()
        val isRoad = lname == "transportation" || lname == "road" || lname == "roads"
        val isWater = lname == "water" || lname == "waterway"
        val isPark = lname == "park" || lname == "landuse" || lname == "landcover"
        val isBuilding = includeBuildings && (lname == "building" || lname == "buildings")
        if (!isRoad && !isWater && !isPark && !isBuilding) return

        for ((fs, fe) in rawFeats) {
            parseFeature(buf, fs, fe, lname, isRoad, isWater, isPark, isBuilding,
                keys, vals, z, tx, ty, extent, frame, outFeatures, outBuildings)
        }
    }

    private fun parseValue(buf: ByteArray, start: Int, end: Int): TagVal? {
        val r = PbReader(buf, end)
        r.pos = start
        var res: TagVal? = null
        while (r.hasMore()) {
            val tag = r.readVarint().toInt()
            val field = tag ushr 3
            val wire = tag and 7
            when (field) {
                1 -> if (wire == 2) {
                    val (s, e) = r.readBytesSlice()
                    res = TagVal.Str(String(buf, s, e - s, Charsets.UTF_8))
                } else r.skipField(wire)
                2 -> if (wire == 5) {
                    val bits = (buf[r.pos].toInt() and 0xFF) or
                        ((buf[r.pos + 1].toInt() and 0xFF) shl 8) or
                        ((buf[r.pos + 2].toInt() and 0xFF) shl 16) or
                        ((buf[r.pos + 3].toInt() and 0xFF) shl 24)
                    r.pos += 4
                    res = TagVal.Num(java.lang.Float.intBitsToFloat(bits).toDouble())
                } else r.skipField(wire)
                3 -> if (wire == 1) {
                    var bits = 0L
                    for (i in 0 until 8) bits = bits or ((buf[r.pos + i].toLong() and 0xFFL) shl (8 * i))
                    r.pos += 8
                    res = TagVal.Num(java.lang.Double.longBitsToDouble(bits))
                } else r.skipField(wire)
                4 -> if (wire == 0) res = TagVal.Num(r.readVarint().toDouble()) else r.skipField(wire)
                5 -> if (wire == 0) res = TagVal.Num(r.readVarint().toDouble()) else r.skipField(wire)
                6 -> if (wire == 0) res = TagVal.Num(zigZag(r.readVarint()).toDouble()) else r.skipField(wire)
                7 -> if (wire == 0) res = TagVal.BoolVal(r.readVarint() != 0L) else r.skipField(wire)
                else -> r.skipField(wire)
            }
        }
        return res
    }

    private fun parseFeature(
        buf: ByteArray, start: Int, end: Int,
        layerName: String, isRoad: Boolean, isWater: Boolean, isPark: Boolean, isBuilding: Boolean,
        keys: List<String>, vals: List<TagVal?>,
        z: Int, tx: Int, ty: Int, extent: Int, frame: MapGeo.Frame,
        outFeatures: MutableList<MapGeo.Feature>, outBuildings: MutableList<OsmBuilding>
    ) {
        val r = PbReader(buf, end)
        r.pos = start
        var geomType = 0
        var tagsSlice: Pair<Int, Int>? = null
        var geomSlice: Pair<Int, Int>? = null

        while (r.hasMore()) {
            val tag = r.readVarint().toInt()
            val field = tag ushr 3
            val wire = tag and 7
            when (field) {
                2 -> if (wire == 2) tagsSlice = r.readBytesSlice() else r.skipField(wire)
                3 -> if (wire == 0) geomType = r.readVarint().toInt() else r.skipField(wire)
                4 -> if (wire == 2) geomSlice = r.readBytesSlice() else r.skipField(wire)
                else -> r.skipField(wire)
            }
        }
        val gs = geomSlice ?: return
        if (geomType != 2 && geomType != 3) return

        var clsStr = ""
        var subclassStr = ""
        var heightVal = -1.0
        var levelsVal = -1.0
        var hide3d = false

        if (tagsSlice != null) {
            val tr = PbReader(buf, tagsSlice.second)
            tr.pos = tagsSlice.first
            while (tr.hasMore()) {
                val ki = tr.readVarint().toInt()
                if (!tr.hasMore()) break
                val vi = tr.readVarint().toInt()
                val k = keys.getOrNull(ki) ?: continue
                val v = vals.getOrNull(vi) ?: continue
                when (k) {
                    "class", "highway", "type" -> if (v is TagVal.Str) clsStr = v.v.lowercase()
                    "subclass" -> if (v is TagVal.Str) subclassStr = v.v.lowercase()
                    "render_height", "height" -> {
                        if (v is TagVal.Num) heightVal = v.v
                        else if (v is TagVal.Str) heightVal = v.v.replace("m", "").trim().toDoubleOrNull() ?: heightVal
                    }
                    "building:levels", "levels" -> {
                        if (v is TagVal.Num) levelsVal = v.v
                        else if (v is TagVal.Str) levelsVal = v.v.toDoubleOrNull() ?: levelsVal
                    }
                    "hide_3d" -> if (v is TagVal.BoolVal) hide3d = v.v
                }
            }
        }

        if (isBuilding) {
            if (geomType != 3 || hide3d) return
            val rings = decodeRings(buf, gs.first, gs.second, z, tx, ty, extent, frame, closeRing = false)
            val hM = when {
                heightVal > 1.0 -> heightVal.roundToInt().coerceIn(3, 250)
                levelsVal > 0.0 -> (levelsVal * 3.2).roundToInt().coerceIn(4, 250)
                else -> 12
            }
            for (ring in rings) {
                if (ring.size < 6) continue
                val hull = convexHull(ring)
                val poly = simplifyToMaxVerts(hull, 8)
                val nv = poly.size / 2
                if (nv < 3 || nv > 8) continue
                ensureCcw(poly)
                var minx = Int.MAX_VALUE; var miny = Int.MAX_VALUE
                var maxx = Int.MIN_VALUE; var maxy = Int.MIN_VALUE
                for (i in 0 until nv) {
                    val xi = poly[2 * i].roundToInt()
                    val yi = poly[2 * i + 1].roundToInt()
                    minx = min(minx, xi); maxx = max(maxx, xi)
                    miny = min(miny, yi); maxy = max(maxy, yi)
                }
                if (maxx - minx < 2 && maxy - miny < 2) continue
                outBuildings.add(OsmBuilding(poly, hM, minx, miny, maxx, maxy))
            }
            return
        }

        if (isRoad) {
            if (geomType != 2) return
            val roadCls = mapRoadClass(clsStr, subclassStr) ?: return
            val lines = decodeRings(buf, gs.first, gs.second, z, tx, ty, extent, frame, closeRing = false)
            for (line in lines) {
                if (line.size >= 4) outFeatures.add(MapGeo.Feature(roadCls, false, line))
            }
            return
        }

        if (isWater) {
            if (geomType == 3) {
                val rings = decodeRings(buf, gs.first, gs.second, z, tx, ty, extent, frame, closeRing = true)
                for (ring in rings) if (ring.size >= 6) outFeatures.add(MapGeo.Feature(MapGeo.CLS_WATER, true, ring))
            } else if (geomType == 2 && (clsStr == "river" || clsStr == "canal" || clsStr == "stream" || layerName == "waterway")) {
                val lines = decodeRings(buf, gs.first, gs.second, z, tx, ty, extent, frame, closeRing = false)
                for (line in lines) if (line.size >= 4) outFeatures.add(MapGeo.Feature(3, false, line))
            }
            return
        }

        if (isPark && geomType == 3) {
            val greenClasses = setOf(
                "park", "grass", "wood", "forest", "garden", "recreation_ground",
                "meadow", "cemetery", "pitch", "farmland", "wetland", "scrub",
                "heath", "orchard", "vineyard", "village_green", "allotments",
                "golf_course", "nature_reserve", "playground", "stadium",
                "school", "university", "hospital", "botanical_garden"
            )
            val ok = when (layerName) {
                "park" -> true
                "landcover" -> clsStr !in setOf("ice", "glacier", "sand", "rock", "bare_rock")
                else -> (clsStr in greenClasses) || (subclassStr in greenClasses)
            }
            if (!ok) return
            val rings = decodeRings(buf, gs.first, gs.second, z, tx, ty, extent, frame, closeRing = true)
            for (ring in rings) if (ring.size >= 6) outFeatures.add(MapGeo.Feature(MapGeo.CLS_PARK, true, ring))
        }
    }

    private fun mapRoadClass(cls: String, subclass: String): Int? = when (cls) {
        "motorway", "trunk" -> 1
        "primary" -> 2
        "secondary" -> 3
        "tertiary" -> 4
        "minor", "service", "street", "unclassified", "residential", "living_street", "track" -> 5
        "motorway_link", "trunk_link", "primary_link" -> 5
        "rail", "transit", "path", "footway", "cycleway", "ferry" -> null
        else -> if (subclass in setOf("motorway", "trunk")) 1 else null
    }

    private fun decodeRings(
        buf: ByteArray, start: Int, end: Int,
        z: Int, tx: Int, ty: Int, extent: Int, frame: MapGeo.Frame, closeRing: Boolean
    ): List<DoubleArray> {
        val r = PbReader(buf, end)
        r.pos = start
        val result = ArrayList<DoubleArray>()
        var curX = 0
        var curY = 0
        val pts = ArrayList<Double>(32)

        fun flush() {
            if (pts.size >= 4) {
                if (closeRing && pts.size >= 6) {
                    val x0 = pts[0]; val y0 = pts[1]
                    val xn = pts[pts.size - 2]; val yn = pts[pts.size - 1]
                    if (hypot(xn - x0, yn - y0) > 1.0) {
                        pts.add(x0); pts.add(y0)
                    }
                }
                result.add(pts.toDoubleArray())
            }
            pts.clear()
        }

        while (r.hasMore()) {
            val cmdInt = r.readVarint().toInt()
            val cmd = cmdInt and 7
            val count = cmdInt ushr 3
            when (cmd) {
                1 -> { // MoveTo
                    flush()
                    for (i in 0 until count) {
                        if (!r.hasMore()) break
                        curX += zigZag(r.readVarint())
                        curY += zigZag(r.readVarint())
                        val gcj = tilePixelToLatLng(z, tx, ty, curX.toDouble(), curY.toDouble(), extent)
                        pts.add(frame.x(gcj[1]))
                        pts.add(frame.y(gcj[0]))
                    }
                }
                2 -> { // LineTo
                    for (i in 0 until count) {
                        if (!r.hasMore()) break
                        curX += zigZag(r.readVarint())
                        curY += zigZag(r.readVarint())
                        val gcj = tilePixelToLatLng(z, tx, ty, curX.toDouble(), curY.toDouble(), extent)
                        pts.add(frame.x(gcj[1]))
                        pts.add(frame.y(gcj[0]))
                    }
                }
                7 -> { // ClosePath
                    flush()
                }
                else -> break
            }
        }
        flush()
        return result
    }

    /** Andrew's Monotone Chain 凸包，确保复杂凹多边形建筑也能在 3D 引擎中完美闭合渲染 */
    private fun convexHull(pts: DoubleArray): DoubleArray {
        val n = pts.size / 2
        if (n <= 3) return pts
        data class P(val x: Double, val y: Double)
        val sorted = ArrayList<P>(n)
        for (i in 0 until n) sorted.add(P(pts[2 * i], pts[2 * i + 1]))
        sorted.sortWith(compareBy<P>({ it.x }, { it.y }))

        val hull = ArrayList<P>(n)
        fun cross(o: P, a: P, b: P) = (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x)
        for (p in sorted) {
            while (hull.size >= 2 && cross(hull[hull.size - 2], hull[hull.size - 1], p) <= 0.0) {
                hull.removeAt(hull.size - 1)
            }
            hull.add(p)
        }
        val lowerSize = hull.size + 1
        for (i in sorted.size - 2 downTo 0) {
            val p = sorted[i]
            while (hull.size >= lowerSize && cross(hull[hull.size - 2], hull[hull.size - 1], p) <= 0.0) {
                hull.removeAt(hull.size - 1)
            }
            hull.add(p)
        }
        if (hull.size > 1) hull.removeAt(hull.size - 1)
        if (hull.size < 3) return pts
        val out = DoubleArray(hull.size * 2)
        for (i in hull.indices) {
            out[2 * i] = hull[i].x
            out[2 * i + 1] = hull[i].y
        }
        return out
    }

    private fun simplifyToMaxVerts(pts: DoubleArray, maxVerts: Int): DoubleArray {
        var cur = pts
        // 先去掉末尾与起点重合的闭合点
        if (cur.size >= 8 && hypot(cur[0] - cur[cur.size - 2], cur[1] - cur[cur.size - 1]) < 1.5) {
            cur = cur.copyOf(cur.size - 2)
        }
        var tol = 1.5
        while (cur.size / 2 > maxVerts && tol < 30.0) {
            cur = MapGeo.simplify(cur, tol)
            tol *= 1.6
        }
        if (cur.size / 2 > maxVerts) {
            val step = (cur.size / 2 + maxVerts - 1) / maxVerts
            val out = ArrayList<Double>(maxVerts * 2)
            var i = 0
            while (i < cur.size / 2 && out.size / 2 < maxVerts) {
                out.add(cur[2 * i]); out.add(cur[2 * i + 1])
                i += step
            }
            cur = out.toDoubleArray()
        }
        return cur
    }

    private fun ensureCcw(pts: DoubleArray) {
        val n = pts.size / 2
        if (n < 3) return
        var area = 0.0
        for (i in 0 until n) {
            val j = (i + 1) % n
            area += pts[2 * i] * pts[2 * j + 1] - pts[2 * j] * pts[2 * i + 1]
        }
        if (area < 0) {
            var l = 0; var r = n - 1
            while (l < r) {
                val tx = pts[2 * l]; val ty = pts[2 * l + 1]
                pts[2 * l] = pts[2 * r]; pts[2 * l + 1] = pts[2 * r + 1]
                pts[2 * r] = tx; pts[2 * r + 1] = ty
                l++; r--
            }
        }
    }

    /** 将筛选后的高精度 OSM 3D 建筑打包为 TYPE_BLD3D 二进制格式 */
    fun encodeBld3D(
        buildings: List<OsmBuilding>,
        frameId: Int,
        routeXY: DoubleArray?,
        cx: Double,
        cy: Double
    ): ByteArray? {
        if (buildings.isEmpty()) return null
        val ox = cx.roundToInt()
        val oy = cy.roundToInt()
        val hasRoute = routeXY != null && routeXY.size >= 4
        val maxD2 = if (hasRoute) 260.0 * 260.0 else 900.0 * 900.0

        data class Ranked(val b: OsmBuilding, val key: Double)
        val picked = ArrayList<Ranked>(256)

        for (b in buildings) {
            val mx = 0.5 * (b.minx + b.maxx)
            val my = 0.5 * (b.miny + b.maxy)
            val d2 = if (hasRoute) distSqToRoute(mx, my, routeXY!!) else ((mx - cx) * (mx - cx) + (my - cy) * (my - cy))
            if (d2 > maxD2) continue
            val score = hypot(mx - cx, my - cy) + kotlin.math.sqrt(d2) * 0.5
            picked.add(Ranked(b, score))
        }
        if (picked.isEmpty()) return null
        picked.sortBy { it.key }
        val limit = min(256, picked.size)

        val out = ByteArrayOutputStream(4096)
        fun u16(v: Int) { out.write(v and 0xFF); out.write((v ushr 8) and 0xFF) }
        fun i16(v: Int) { u16(v) }
        fun i32(v: Int) { u16(v); u16(v ushr 16) }

        val valid = ArrayList<OsmBuilding>(limit)
        for (i in 0 until limit) {
            val b = picked[i].b
            if (abs(b.minx - ox) > 32000 || abs(b.maxx - ox) > 32000 ||
                abs(b.miny - oy) > 32000 || abs(b.maxy - oy) > 32000) continue
            valid.add(b)
        }
        if (valid.isEmpty()) return null

        u16(frameId)
        i32(ox)
        i32(oy)
        u16(valid.size)
        for (b in valid) {
            i16(b.minx - ox)
            i16(b.miny - oy)
            i16(b.maxx - ox)
            i16(b.maxy - oy)
            out.write(b.heightM.coerceIn(1, 255))
            val nv = b.pts.size / 2
            out.write(nv)
            for (k in 0 until nv) {
                i16((b.pts[2 * k].roundToInt() - ox).coerceIn(-32000, 32000))
                i16((b.pts[2 * k + 1].roundToInt() - oy).coerceIn(-32000, 32000))
            }
        }
        val bytes = out.toByteArray()
        return if (bytes.size <= 32 * 1024) bytes else null
    }

    private fun distSqToRoute(px: Double, py: Double, routeXY: DoubleArray): Double {
        var best = Double.MAX_VALUE
        var i = 0
        while (i + 3 < routeXY.size) {
            val ax = routeXY[i]; val ay = routeXY[i + 1]
            val bx = routeXY[i + 2]; val by = routeXY[i + 3]
            val vx = bx - ax; val vy = by - ay
            val l2 = vx * vx + vy * vy
            val t = if (l2 > 0.0) (((px - ax) * vx + (py - ay) * vy) / l2).coerceIn(0.0, 1.0) else 0.0
            val dx = ax + vx * t - px
            val dy = ay + vy * t - py
            val d2 = dx * dx + dy * dy
            if (d2 < best) best = d2
            i += 2
        }
        return best
    }
}
