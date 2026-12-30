package com.example.motonav

import android.content.Context
import android.os.Handler
import android.os.Looper
import com.amap.api.navi.AMapNavi
import com.amap.api.navi.model.AMapNaviPath
import com.amap.api.navi.model.NaviLatLng
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.roundToInt

/**
 * 圆屏端独立算路与选路控制器：
 * 支持锁屏/后台状态下，用户在圆屏收藏列表或沿途/周边搜索结果中选择目的地后，
 * 自动按当前交通工具（驾车/骑行/步行）规划候选路线，同步给圆屏选择，并在圆屏一键开始导航。
 */
object ScreenRoutePlanner {
    private val handler = Handler(Looper.getMainLooper())

    private var activeNavi: AMapNavi? = null
    private var currentMode: Int = LocalRouting.DRIVE
    private var destName: String = ""
    private var destAddr: String = ""
    private var destLat: Double = Double.NaN
    private var destLng: Double = Double.NaN
    private var routeIds: IntArray = IntArray(0)
    private var calcSeq: Int = 0

    private fun clean(s: String, maxLen: Int = 20): String =
        s.trim().replace(",", " ").replace("\n", " ").replace("\r", " ").take(maxLen)

    private fun formatDist(meters: Int): String {
        return if (meters >= 1000) String.format("%.1fkm", meters / 1000.0) else "${meters}m"
    }

    /**
     * 圆屏端切换交通工具（0:驾车 1:骑行 2:步行）后立即按新模式重算
     */
    fun replanWithMode(context: Context, mode: Int) {
        val c = context.applicationContext
        val normalized = LocalRouting.normalize(mode)
        c.getSharedPreferences("motonav", Context.MODE_PRIVATE)
            .edit()
            .putInt("direct_route_mode", normalized)
            .apply()
        NaviBridge.directRouteMode = normalized
        NaviBridge.syncVehicleMode()
        if (!destLat.isFinite() || !destLng.isFinite() || (destLat == 0.0 && destLng == 0.0)) {
            BleLink.send("#RP,ERR,请先选择目的地")
            return
        }
        planForScreen(c, destName, destAddr, destLat, destLng)
    }

    /**
     * 后台按当前交通工具为圆屏规划路线
     */
    fun planForScreen(context: Context, name: String, addr: String, lat: Double, lng: Double) {
        val c = context.applicationContext
        if (!lat.isFinite() || !lng.isFinite() || (lat == 0.0 && lng == 0.0)) {
            BleLink.send("#RP,ERR,坐标无效")
            return
        }
        val prefs = c.getSharedPreferences("motonav", Context.MODE_PRIVATE)
        val mode = LocalRouting.normalize(prefs.getInt("direct_route_mode", LocalRouting.DRIVE))
        val avoidHw = prefs.getBoolean("avoid_hw", true)

        currentMode = mode
        destName = name.ifBlank { "目的地" }
        destAddr = addr
        destLat = lat
        destLng = lng
        routeIds = IntArray(0)
        val seq = ++calcSeq

        // 通知圆屏弹出选路卡片并进入“规划中”状态
        BleLink.send("#RP,CLR,${clean(destName, 22)},$mode")

        if (!NavService.running) {
            try { NavService.start(c) } catch (_: Throwable) {}
        }

        val n = NaviBridge.attach(c)
        if (n == null) {
            BleLink.send("#RP,ERR,导航引擎未就绪")
            return
        }
        activeNavi = n
        NaviBridge.directRouteMode = mode

        // 注册算路回调
        NaviBridge.routeCallback = { ok, res ->
            handler.post {
                if (seq != calcSeq) return@post
                if (!ok) {
                    val code = (Refl.call(res, "getErrorCode").second as? Int) ?: -1
                    BleLink.send("#RP,ERR,算路失败($code)")
                    return@post
                }
                handleRouteResult(n, res)
            }
        }

        val pos = NaviBridge.currentPosition()
        val from = if (!pos[0].isNaN() && !pos[1].isNaN() && (pos[0] != 0.0 || pos[1] != 0.0)) {
            NaviLatLng(pos[0], pos[1])
        } else null
        val to = NaviLatLng(lat, lng)

        val strategy = try {
            n.strategyConvert(true, avoidHw, false, false, true)
        } catch (_: Throwable) {
            12
        }

        val started = try {
            LocalRouting.calculate(n, mode, from, to, ArrayList(), strategy)
        } catch (e: Throwable) {
            android.util.Log.w("ScreenRoutePlanner", "calculate failed: ${e.message}")
            false
        }

        if (!started) {
            NaviBridge.routeCallback = null
            BleLink.send("#RP,ERR,无法启动算路")
        }
    }

    private fun handleRouteResult(n: AMapNavi, res: Any?) {
        val isTravel = (currentMode == LocalRouting.BICYCLE || currentMode == LocalRouting.WALK)
        val pathsMap = LinkedHashMap<Int, AMapNaviPath>()
        if (isTravel) {
            n.naviPath?.let { pathsMap[0] = it }
        } else {
            val map = try { n.naviPaths } catch (_: Throwable) { null }
            if (map != null && map.isNotEmpty()) {
                val fromRes = (Refl.call(res, "getRouteid").second as? IntArray)?.filter { map.containsKey(it) }
                val ids = (if (!fromRes.isNullOrEmpty()) fromRes else map.keys.sorted()).take(3)
                for (id in ids) {
                    map[id]?.let { pathsMap[id] = it }
                }
            } else {
                n.naviPath?.let { pathsMap[0] = it }
            }
        }

        if (pathsMap.isEmpty()) {
            BleLink.send("#RP,ERR,未找到可用路线")
            return
        }

        val ids = pathsMap.keys.toList()
        routeIds = ids.toIntArray()

        // 找出最快/最短/红绿灯最少标签
        val minTimeId = ids.minByOrNull { pathsMap[it]?.allTime ?: Int.MAX_VALUE }
        val minDistId = ids.minByOrNull { pathsMap[it]?.allLength ?: Int.MAX_VALUE }

        for ((idx, id) in ids.withIndex()) {
            val p = pathsMap[id] ?: continue
            val mins = max(1, (p.allTime / 60.0).roundToInt())
            val distStr = formatDist(p.allLength)
            val lights = try { p.lightList?.size ?: 0 } catch (_: Throwable) { 0 }

            val rawLabel = try { p.labels?.split(",")?.firstOrNull()?.trim().orEmpty() } catch (_: Throwable) { "" }
            val tag = when {
                rawLabel.isNotBlank() -> clean(rawLabel, 10)
                isTravel && currentMode == LocalRouting.BICYCLE -> "骑行路线"
                isTravel && currentMode == LocalRouting.WALK -> "步行路线"
                id == minTimeId -> "时间最快"
                id == minDistId -> "距离最短"
                else -> "备选${idx + 1}"
            }

            val trafficStatus = evalTrafficStatus(p)
            BleLink.send("#RP,ADD,$idx,$tag,$mins,$distStr,$lights,$trafficStatus")
        }

        // 将所有候选路线按联合包围盒等比投影到 0..255，抽稀后作为纯矢量形状下发给圆屏预览对比
        val geoPackets = encodeRouteGeometries(ids.mapNotNull { pathsMap[it] })
        for ((idx, hex) in geoPackets.withIndex()) {
            if (hex.isNotEmpty()) {
                BleLink.send("#RP,GEO,$idx,$hex")
            }
        }
        BleLink.send("#RP,SHOW")
    }

    /**
     * 将多条候选路线的经纬度坐标统一等比例投影到 [12..243] 整数空间，
     * 并按累积弧长均匀采样为最多 24 个点，编码为连续 2 位十六进制 xxyy 字符串（单条 <= 96 字符）。
     */
    private fun encodeRouteGeometries(paths: List<AMapNaviPath>, maxPts: Int = 24): List<String> {
        if (paths.isEmpty()) return emptyList()
        var minLat = Double.POSITIVE_INFINITY
        var maxLat = Double.NEGATIVE_INFINITY
        var minLng = Double.POSITIVE_INFINITY
        var maxLng = Double.NEGATIVE_INFINITY

        val rawLists = paths.map { p ->
            val list = try { p.coordList } catch (_: Throwable) { null }
            list?.filter { it.latitude.isFinite() && it.longitude.isFinite() } ?: emptyList()
        }
        for (pts in rawLists) {
            for (pt in pts) {
                if (pt.latitude < minLat) minLat = pt.latitude
                if (pt.latitude > maxLat) maxLat = pt.latitude
                if (pt.longitude < minLng) minLng = pt.longitude
                if (pt.longitude > maxLng) maxLng = pt.longitude
            }
        }
        if (!minLat.isFinite() || !maxLat.isFinite() || !minLng.isFinite() || !maxLng.isFinite()) {
            return paths.map { "" }
        }

        val midLatRad = Math.toRadians((minLat + maxLat) * 0.5)
        val lngScale = cos(midLatRad).coerceAtLeast(0.2)
        val spanLng = max(1e-6, (maxLng - minLng) * lngScale)
        val spanLat = max(1e-6, maxLat - minLat)
        val maxSpan = max(spanLng, spanLat)

        // 投影到 [12..243]，四周保留安全边距并居中
        val box = 231.0
        val pad = 12.0
        val offX = pad + (box - spanLng / maxSpan * box) * 0.5
        val offY = pad + (box - spanLat / maxSpan * box) * 0.5

        fun projX(lng: Double): Int =
            (offX + (lng - minLng) * lngScale / maxSpan * box).roundToInt().coerceIn(0, 255)
        fun projY(lat: Double): Int =
            (offY + (maxLat - lat) / maxSpan * box).roundToInt().coerceIn(0, 255)

        return rawLists.map { pts ->
            if (pts.size < 2) {
                ""
            } else {
                val sampled = resampleByArcLength(pts, maxPts)
                val sb = StringBuilder(sampled.size * 4)
                for (pt in sampled) {
                    val x = projX(pt.longitude)
                    val y = projY(pt.latitude)
                    sb.append(String.format("%02X%02X", x, y))
                }
                sb.toString()
            }
        }
    }

    private fun resampleByArcLength(pts: List<NaviLatLng>, maxPts: Int): List<NaviLatLng> {
        if (pts.size <= maxPts) return pts
        val cum = DoubleArray(pts.size)
        for (i in 1 until pts.size) {
            val dLat = pts[i].latitude - pts[i - 1].latitude
            val dLng = pts[i].longitude - pts[i - 1].longitude
            cum[i] = cum[i - 1] + hypot(dLat, dLng)
        }
        val total = cum.last()
        if (total <= 1e-9) return listOf(pts.first(), pts.last())

        val out = ArrayList<NaviLatLng>(maxPts)
        var j = 1
        for (k in 0 until maxPts) {
            val target = total * k / (maxPts - 1)
            while (j < pts.size - 1 && cum[j] < target) j++
            out.add(pts[j])
        }
        out[0] = pts.first()
        out[out.lastIndex] = pts.last()
        return out
    }

    private fun evalTrafficStatus(p: AMapNaviPath): Int {
        return try {
            val totalLen = max(1, p.allLength)
            var jamLen = 0
            var slowLen = 0
            val steps = p.steps ?: return 0
            for (step in steps) {
                val links = step.links ?: continue
                for (link in links) {
                    val st = link.trafficStatus
                    val len = link.length
                    if (st >= 3) jamLen += len
                    else if (st == 2) slowLen += len
                }
            }
            val jamRatio = jamLen.toFloat() / totalLen
            val slowRatio = (jamLen + slowLen).toFloat() / totalLen
            when {
                jamRatio >= 0.15f -> 2
                slowRatio >= 0.28f -> 1
                else -> 0
            }
        } catch (_: Throwable) {
            0
        }
    }

    /**
     * 圆屏确认开始导航指定索引的路线
     */
    fun startSelectedRoute(context: Context, idx: Int) {
        val c = context.applicationContext
        val n = activeNavi ?: try { AMapNavi.getInstance(c) } catch (_: Throwable) { null } ?: return
        val routeId = routeIds.getOrNull(idx) ?: routeIds.firstOrNull() ?: 0
        val isTravel = (currentMode == LocalRouting.BICYCLE || currentMode == LocalRouting.WALK)

        try {
            if (!isTravel && routeIds.isNotEmpty()) {
                n.selectRouteId(routeId)
            }
            Refl.call(n, "setMultipleRouteNaviMode", !isTravel)
            NaviBridge.directRouteMode = currentMode
            NaviBridge.routeCallback = null

            if (!NavService.running) {
                try { NavService.start(c) } catch (_: Throwable) {}
            }

            if (NaviBridge.beginNavigation(false)) {
                if (n.startNavi(1)) {
                    try { RideRecorder.start("导航", destName, false) } catch (_: Throwable) {}
                } else {
                    NaviBridge.navigationStartFailed()
                    BleLink.send("#RP,ERR,启动导航失败")
                }
            } else {
                BleLink.send("#RP,ERR,导航会话未就绪")
            }
        } catch (e: Throwable) {
            android.util.Log.e("ScreenRoutePlanner", "startSelectedRoute failed: ${e.message}")
            BleLink.send("#RP,ERR,启动异常")
        }
    }

    fun cancel() {
        calcSeq++
        NaviBridge.routeCallback = null
        routeIds = IntArray(0)
    }
}
