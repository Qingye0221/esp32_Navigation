package com.example.motonav

import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import kotlin.math.hypot
import kotlin.math.roundToInt

/**
 * 海外 / 全球 OSM 免 Key 搜地点与算路客户端：
 * - 搜索：优先 Photon (komoot)，失败自动回退 Nominatim
 * - 算路：OSRM (router.project-osrm.org) 支持驾车/骑行/步行，输出标准 WebMotorRoute
 * - 坐标：自动通过 MapGeo.wgsToGcj / gcjToWgs 与当前坐标系对齐（海外自动零偏移）
 */
object OsmRoutingClient {
    data class OsmPlace(val name: String, val address: String, val lat: Double, val lng: Double)

    fun search(query: String, nearLat: Double? = null, nearLng: Double? = null): List<OsmPlace> {
        val q = query.trim()
        if (q.isEmpty()) return emptyList()
        val enc = URLEncoder.encode(q, "UTF-8")

        // 1. Photon (支持附近位置加权)
        runCatching {
            val locParam = if (nearLat != null && nearLng != null) {
                val wgs = MapGeo.gcjToWgs(nearLat, nearLng)
                "&lat=${wgs[0]}&lon=${wgs[1]}"
            } else ""
            val url = "https://photon.komoot.io/api/?q=$enc&limit=8$locParam"
            val json = JSONObject(httpGet(url, 8000))
            val features = json.optJSONArray("features") ?: JSONArray()
            val out = ArrayList<OsmPlace>(features.length())
            for (i in 0 until features.length()) {
                val f = features.optJSONObject(i) ?: continue
                val geom = f.optJSONObject("geometry") ?: continue
                val coords = geom.optJSONArray("coordinates") ?: continue
                if (coords.length() < 2) continue
                val wLng = coords.optDouble(0)
                val wLat = coords.optDouble(1)
                if (!MotorTrack.valid(wLat, wLng)) continue
                val props = f.optJSONObject("properties") ?: JSONObject()
                val name = props.optString("name").ifBlank {
                    props.optString("street").ifBlank { props.optString("city").ifBlank { q } }
                }
                val addr = listOf(
                    props.optString("country"),
                    props.optString("state"),
                    props.optString("city"),
                    props.optString("district"),
                    props.optString("street")
                ).filter { it.isNotBlank() && it != name }.distinct().joinToString(" ")
                val gcj = MapGeo.wgsToGcj(wLat, wLng)
                out.add(OsmPlace(name, addr, gcj[0], gcj[1]))
            }
            if (out.isNotEmpty()) return out
        }

        // 2. Nominatim 回退
        val nomUrl = "https://nominatim.openstreetmap.org/search?format=json&limit=8&addressdetails=1&q=$enc"
        val arr = JSONArray(httpGet(nomUrl, 8000))
        val out = ArrayList<OsmPlace>(arr.length())
        for (i in 0 until arr.length()) {
            val o = arr.optJSONObject(i) ?: continue
            val wLat = o.optString("lat").toDoubleOrNull() ?: continue
            val wLng = o.optString("lon").toDoubleOrNull() ?: continue
            if (!MotorTrack.valid(wLat, wLng)) continue
            val display = o.optString("display_name")
            val parts = display.split(",").map { it.trim() }.filter { it.isNotEmpty() }
            val name = o.optString("name").ifBlank { parts.firstOrNull() ?: q }
            val addr = parts.drop(1).take(3).joinToString(" ")
            val gcj = MapGeo.wgsToGcj(wLat, wLng)
            out.add(OsmPlace(name, addr, gcj[0], gcj[1]))
        }
        return out
    }

    fun route(
        startLat: Double, startLng: Double,
        endLat: Double, endLng: Double,
        endName: String,
        travelMode: Int = 0
    ): List<WebMotorRoute> {
        val wStart = MapGeo.gcjToWgs(startLat, startLng)
        val wEnd = MapGeo.gcjToWgs(endLat, endLng)
        val profile = when (travelMode) {
            LocalRouting.BICYCLE -> "cycling"
            LocalRouting.WALK -> "foot"
            else -> "driving"
        }
        val url = "https://router.project-osrm.org/route/v1/$profile/" +
            "${wStart[1]},${wStart[0]};${wEnd[1]},${wEnd[0]}" +
            "?overview=full&geometries=geojson&steps=true&alternatives=true"

        val root = JSONObject(httpGet(url, 12000))
        val code = root.optString("code")
        if (!code.equals("Ok", ignoreCase = true)) {
            throw IOException("OSRM 算路失败: ${root.optString("message").ifBlank { code }}")
        }
        val routes = root.optJSONArray("routes") ?: throw IOException("OSRM 未返回路线")
        if (routes.length() == 0) throw IOException("未找到可用路线")

        val req = MotorRequest(
            MotorPoint(startLat, startLng, "当前位置"),
            MotorPoint(endLat, endLng, endName)
        )
        val result = ArrayList<WebMotorRoute>(routes.length())
        for (ri in 0 until routes.length()) {
            val r = routes.optJSONObject(ri) ?: continue
            val coords = r.optJSONObject("geometry")?.optJSONArray("coordinates") ?: continue
            if (coords.length() < 2) continue
            val pts = ArrayList<DoubleArray>(coords.length())
            for (i in 0 until coords.length()) {
                val c = coords.optJSONArray(i) ?: continue
                if (c.length() < 2) continue
                val gcj = MapGeo.wgsToGcj(c.optDouble(1), c.optDouble(0))
                pts.add(doubleArrayOf(gcj[0], gcj[1]))
            }
            if (pts.size < 2) continue

            val legs = r.optJSONArray("legs") ?: JSONArray()
            val rawSteps = ArrayList<MotorStep>()
            val anchorIndices = ArrayList<Int>()
            for (li in 0 until legs.length()) {
                val legSteps = legs.optJSONObject(li)?.optJSONArray("steps") ?: continue
                for (si in 0 until legSteps.length()) {
                    val st = legSteps.optJSONObject(si) ?: continue
                    val man = st.optJSONObject("maneuver") ?: JSONObject()
                    val mType = man.optString("type")
                    val mMod = man.optString("modifier")
                    val action = mapManeuverAction(mType, mMod)
                    val road = st.optString("name").ifBlank { st.optString("ref") }
                    val dist = st.optDouble("distance", 0.0).roundToInt()
                    val dur = st.optDouble("duration", 0.0).roundToInt()
                    val loc = man.optJSONArray("location")
                    val idx = if (loc != null && loc.length() >= 2) {
                        val gcj = MapGeo.wgsToGcj(loc.optDouble(1), loc.optDouble(0))
                        nearestPointIndex(pts, gcj[0], gcj[1], anchorIndices.lastOrNull() ?: 0)
                    } else {
                        anchorIndices.lastOrNull() ?: 0
                    }
                    anchorIndices.add(idx)
                    val instr = if (road.isNotBlank()) "$action 进入$road" else action
                    rawSteps.add(MotorStep(instr, road, action, dist, dur, 0, idx, idx))
                }
            }

            val fixedSteps = ArrayList<MotorStep>(rawSteps.size)
            for (i in rawSteps.indices) {
                val s = rawSteps[i]
                val nextStart = if (i + 1 < rawSteps.size) rawSteps[i + 1].startIndex else pts.lastIndex
                val endIdx = maxOf(s.startIndex, nextStart).coerceAtMost(pts.lastIndex)
                fixedSteps.add(s.copy(endIndex = endIdx))
            }
            if (fixedSteps.isEmpty()) {
                fixedSteps.add(MotorStep("沿当前道路行驶", "", "直行",
                    r.optDouble("distance", 0.0).roundToInt(),
                    r.optDouble("duration", 0.0).roundToInt(),
                    0, 0, pts.lastIndex))
            }
            result.add(
                WebMotorRoute(
                    req,
                    pts,
                    fixedSteps,
                    r.optDouble("distance", 0.0).roundToInt(),
                    r.optDouble("duration", 0.0).roundToInt(),
                    0
                )
            )
        }
        return result
    }

    fun mapManeuverAction(type: String, modifier: String): String {
        val t = type.lowercase()
        val m = modifier.lowercase()
        return when {
            t == "arrive" -> "到达目的地"
            m == "uturn" -> "掉头"
            m == "sharp left" || m == "left" -> "左转"
            m == "slight left" -> "靠左前方行驶"
            m == "sharp right" || m == "right" -> "右转"
            m == "slight right" -> "靠右前方行驶"
            t == "roundabout" || t == "rotary" -> "进入环岛"
            else -> "直行"
        }
    }

    private fun nearestPointIndex(pts: List<DoubleArray>, lat: Double, lng: Double, fromIdx: Int): Int {
        var bestIdx = fromIdx.coerceIn(0, pts.lastIndex)
        var bestD = Double.MAX_VALUE
        for (i in bestIdx until pts.size) {
            val d = hypot(pts[i][0] - lat, pts[i][1] - lng)
            if (d < bestD) {
                bestD = d
                bestIdx = i
            }
        }
        return bestIdx
    }

    private fun httpGet(urlStr: String, timeoutMs: Int): String {
        val conn = (URL(urlStr).openConnection() as HttpURLConnection).apply {
            requestMethod = "GET"
            connectTimeout = timeoutMs
            readTimeout = timeoutMs
            setRequestProperty("User-Agent", "esp32Nav-Android/1.0")
            setRequestProperty("Accept", "application/json")
        }
        try {
            val code = conn.responseCode
            if (code !in 200..299) throw IOException("HTTP $code")
            return conn.inputStream.bufferedReader(Charsets.UTF_8).use { it.readText() }
        } finally {
            conn.disconnect()
        }
    }
}
