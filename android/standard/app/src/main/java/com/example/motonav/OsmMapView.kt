package com.example.motonav

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.os.SystemClock
import android.util.LruCache
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.View
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.util.Collections
import java.util.concurrent.Executors
import kotlin.math.PI
import kotlin.math.atan
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.ln
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt
import kotlin.math.sinh
import kotlin.math.tan

/**
 * 纯原生 Android Canvas OSM 地图视图（零高德 SDK 依赖、零高德水印）：
 * - 支持日间 (Carto Voyager / OSM) 与夜间 (Carto Dark) 256px 瓦片与内存/磁盘两级缓存
 * - 支持多备选路线绘制、起终点标记、路线全览 fitBounds
 * - 支持 60fps 指数平滑位置/航向跟随与多出行模式动态图标
 */
class OsmMapView(context: Context) : View(context) {

    var onUserPan: (() -> Unit)? = null
    var nightMode: Boolean = false
        set(value) {
            if (field != value) {
                field = value
                invalidate()
            }
        }

    // 地图视口中心（WGS-84 经纬度，内部平滑插值）
    private var centerLat = 31.2304
    private var centerLng = 121.4737
    private var zoom = 15.5
    private var targetLat = centerLat
    private var targetLng = centerLng
    private var targetZoom = zoom
    private var animatingView = false

    // 车辆状态（传入 GCJ-02 坐标，绘制时自动转 WGS-84 与 OSM 瓦片严丝合缝）
    private var vehLat = Double.NaN
    private var vehLng = Double.NaN
    private var vehBearing = 0f
    private var dispVehLat = Double.NaN
    private var dispVehLng = Double.NaN
    private var dispBearing = 0f
    private var vehMode = PlayerIconAnimator.MODE_CAR
    private var vehSpeed = 0
    private var followVehicle = false
    private var lastFrameMs = 0L

    private var routes: List<WebMotorRoute> = emptyList()
    private var selectedRouteIndex = 0
    private var wgsRouteCache: List<List<DoubleArray>> = emptyList()

    private val density = resources.displayMetrics.density
    private val tileExecutor = Executors.newFixedThreadPool(4)
    private val inflight = Collections.synchronizedSet(HashSet<String>())
    private val cacheDir = File(context.cacheDir, "osm_raster_tiles").apply { mkdirs() }
    private val memCache = object : LruCache<String, Bitmap>(160) {}

    private val tilePaint = Paint(Paint.FILTER_BITMAP_FLAG)
    private val gridPaint = Paint().apply {
        color = Color.parseColor("#22FFFFFF")
        strokeWidth = 1f
    }
    private val altRoutePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
        color = Color.parseColor("#886E7891")
        strokeWidth = 6f * density
    }
    private val routeBorderPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
        color = Color.parseColor("#0B5E42")
        strokeWidth = 11f * density
    }
    private val routeFillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
        color = Color.parseColor("#2EE6A0")
        strokeWidth = 7f * density
    }
    private val dotPaint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val iconMatrix = Matrix()

    private var lastTouchX = 0f
    private var lastTouchY = 0f
    private var dragging = false
    private val scaleDetector = ScaleGestureDetector(context, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
        override fun onScale(detector: ScaleGestureDetector): Boolean {
            val factor = detector.scaleFactor
            if (factor.isFinite() && factor > 0.5f && factor < 2.0f) {
                zoom = (zoom + ln(factor.toDouble()) / ln(2.0)).coerceIn(3.0, 18.5)
                targetZoom = zoom
                invalidate()
            }
            return true
        }
    })

    fun setRoutes(list: List<WebMotorRoute>, selected: Int) {
        routes = list
        selectedRouteIndex = selected.coerceIn(0, max(0, list.lastIndex))
        wgsRouteCache = list.map { r ->
            r.points.map { pt -> MapGeo.gcjToWgs(pt[0], pt[1]) }
        }
        invalidate()
    }

    fun setCenter(latGcj: Double, lngGcj: Double, zoomLevel: Double? = null) {
        val wgs = MapGeo.gcjToWgs(latGcj, lngGcj)
        centerLat = wgs[0]
        centerLng = wgs[1]
        targetLat = wgs[0]
        targetLng = wgs[1]
        if (zoomLevel != null) {
            zoom = zoomLevel.coerceIn(3.0, 18.5)
            targetZoom = zoom
        }
        animatingView = false
        invalidate()
    }

    fun fitBounds(pointsGcj: List<DoubleArray>, padTopPx: Int, padBotPx: Int) {
        if (pointsGcj.isEmpty()) return
        val w = width.takeIf { it > 0 } ?: resources.displayMetrics.widthPixels
        val h = height.takeIf { it > 0 } ?: resources.displayMetrics.heightPixels
        val usableW = max(120, w - (64 * density).roundToInt()).toDouble()
        val usableH = max(120, h - padTopPx - padBotPx - (40 * density).roundToInt()).toDouble()

        var minX = Double.MAX_VALUE; var maxX = -Double.MAX_VALUE
        var minY = Double.MAX_VALUE; var maxY = -Double.MAX_VALUE
        for (pt in pointsGcj) {
            val wgs = MapGeo.gcjToWgs(pt[0], pt[1])
            val nx = normX(wgs[1])
            val ny = normY(wgs[0])
            minX = min(minX, nx); maxX = max(maxX, nx)
            minY = min(minY, ny); maxY = max(maxY, ny)
        }
        val spanX = max(1e-6, maxX - minX)
        val spanY = max(1e-6, maxY - minY)
        val zx = ln(usableW / (256.0 * spanX)) / ln(2.0)
        val zy = ln(usableH / (256.0 * spanY)) / ln(2.0)
        zoom = min(zx, zy).coerceIn(3.0, 17.0)
        targetZoom = zoom

        val midX = 0.5 * (minX + maxX)
        val midY = 0.5 * (minY + maxY)
        val worldSize = 256.0 * 2.0.pow(zoom)
        val shiftPx = (padTopPx - padBotPx) * 0.5
        val adjY = (midY - shiftPx / worldSize).coerceIn(0.001, 0.999)
        centerLng = midX * 360.0 - 180.0
        centerLat = invNormY(adjY)
        targetLat = centerLat
        targetLng = centerLng
        animatingView = false
        invalidate()
    }

    fun updateVehicle(
        latGcj: Double,
        lngGcj: Double,
        bearingDeg: Float,
        mode: Int,
        speedKmh: Int,
        follow: Boolean
    ) {
        if (!latGcj.isFinite() || !lngGcj.isFinite()) return
        val wgs = MapGeo.gcjToWgs(latGcj, lngGcj)
        vehLat = wgs[0]
        vehLng = wgs[1]
        vehBearing = bearingDeg
        vehMode = mode
        vehSpeed = speedKmh
        followVehicle = follow

        if (dispVehLat.isNaN() || dispVehLng.isNaN()) {
            dispVehLat = vehLat
            dispVehLng = vehLng
            dispBearing = vehBearing
        }
        if (follow) {
            targetLat = vehLat
            targetLng = vehLng
            targetZoom = 16.5
            animatingView = true
        }
        postInvalidateOnAnimation()
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        scaleDetector.onTouchEvent(event)
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                lastTouchX = event.x
                lastTouchY = event.y
                dragging = true
            }
            MotionEvent.ACTION_MOVE -> {
                if (dragging && !scaleDetector.isInProgress && event.pointerCount == 1) {
                    val dx = event.x - lastTouchX
                    val dy = event.y - lastTouchY
                    if (dx * dx + dy * dy > 4f) {
                        lastTouchX = event.x
                        lastTouchY = event.y
                        val worldSize = 256.0 * 2.0.pow(zoom)
                        val nx = normX(centerLng) - dx / worldSize
                        val ny = (normY(centerLat) - dy / worldSize).coerceIn(0.001, 0.999)
                        centerLng = ((nx * 360.0 - 180.0) + 540.0) % 360.0 - 180.0
                        centerLat = invNormY(ny)
                        targetLat = centerLat
                        targetLng = centerLng
                        if (followVehicle) {
                            followVehicle = false
                            onUserPan?.invoke()
                        }
                        invalidate()
                    }
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> dragging = false
        }
        return true
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val now = SystemClock.elapsedRealtime()
        val dt = if (lastFrameMs == 0L) 0.016 else ((now - lastFrameMs) / 1000.0).coerceIn(0.001, 0.1)
        lastFrameMs = now

        canvas.drawColor(if (nightMode) Color.parseColor("#12151C") else Color.parseColor("#EAECEF"))

        var needMoreAnim = false
        if (!vehLat.isNaN() && !dispVehLat.isNaN()) {
            val alpha = 1.0 - kotlin.math.exp(-dt / 0.12)
            val dLat = vehLat - dispVehLat
            val dLng = vehLng - dispVehLng
            dispVehLat += dLat * alpha
            dispVehLng += dLng * alpha
            var dh = vehBearing - dispBearing
            while (dh > 180f) dh -= 360f
            while (dh < -180f) dh += 360f
            dispBearing += (dh * alpha).toFloat()
            if (kotlin.math.abs(dLat) > 1e-6 || kotlin.math.abs(dLng) > 1e-6 || kotlin.math.abs(dh) > 0.3f) {
                needMoreAnim = true
            }
        }
        if (followVehicle && animatingView) {
            val alpha = 1.0 - kotlin.math.exp(-dt / 0.12)
            centerLat += (targetLat - centerLat) * alpha
            centerLng += (targetLng - centerLng) * alpha
            zoom += (targetZoom - zoom) * alpha
            if (kotlin.math.abs(targetLat - centerLat) > 1e-6 || kotlin.math.abs(targetLng - centerLng) > 1e-6 ||
                kotlin.math.abs(targetZoom - zoom) > 0.01) {
                needMoreAnim = true
            }
        }

        val w = width.toFloat()
        val h = height.toFloat()
        if (w <= 0f || h <= 0f) return

        val zInt = floor(zoom).toInt().coerceIn(2, 18)
        val scale = 2.0.pow(zoom - zInt).toFloat()
        val tilePx = 256f * scale
        val numTiles = 1 shl zInt
        val cxTile = normX(centerLng) * numTiles
        val cyTile = normY(centerLat) * numTiles

        val txMin = floor(cxTile - (w * 0.5f) / tilePx).toInt()
        val txMax = floor(cxTile + (w * 0.5f) / tilePx).toInt()
        val tyMin = max(0, floor(cyTile - (h * 0.5f) / tilePx).toInt())
        val tyMax = min(numTiles - 1, floor(cyTile + (h * 0.5f) / tilePx).toInt())

        for (ty in tyMin..tyMax) {
            for (txRaw in txMin..txMax) {
                val tx = ((txRaw % numTiles) + numTiles) % numTiles
                val left = w * 0.5f + (txRaw - cxTile.toFloat()) * tilePx
                val top = h * 0.5f + (ty - cyTile.toFloat()) * tilePx
                val bmp = obtainTile(zInt, tx, ty)
                if (bmp != null) {
                    val dst = android.graphics.RectF(left, top, left + tilePx + 0.5f, top + tilePx + 0.5f)
                    canvas.drawBitmap(bmp, null, dst, tilePaint)
                } else {
                    canvas.drawLine(left, top, left + tilePx, top, gridPaint)
                    canvas.drawLine(left, top, left, top + tilePx, gridPaint)
                }
            }
        }

        val worldSize = 256.0 * 2.0.pow(zoom)
        val cWorldX = normX(centerLng) * worldSize
        val cWorldY = normY(centerLat) * worldSize

        fun toScreenX(lng: Double) = (w * 0.5 + (normX(lng) * worldSize - cWorldX)).toFloat()
        fun toScreenY(lat: Double) = (h * 0.5 + (normY(lat) * worldSize - cWorldY)).toFloat()

        // 绘制备选路线
        for (i in wgsRouteCache.indices) {
            if (i == selectedRouteIndex) continue
            drawRoutePath(canvas, wgsRouteCache[i], altRoutePaint, ::toScreenX, ::toScreenY)
        }
        // 绘制主选路线
        val mainPts = wgsRouteCache.getOrNull(selectedRouteIndex)
        if (mainPts != null && mainPts.size >= 2) {
            drawRoutePath(canvas, mainPts, routeBorderPaint, ::toScreenX, ::toScreenY)
            drawRoutePath(canvas, mainPts, routeFillPaint, ::toScreenX, ::toScreenY)

            val sPt = mainPts.first()
            val ePt = mainPts.last()
            dotPaint.color = Color.parseColor("#22C55E")
            canvas.drawCircle(toScreenX(sPt[1]), toScreenY(sPt[0]), 7f * density, dotPaint)
            dotPaint.color = Color.parseColor("#EF4444")
            canvas.drawCircle(toScreenX(ePt[1]), toScreenY(ePt[0]), 8f * density, dotPaint)
            dotPaint.color = Color.WHITE
            canvas.drawCircle(toScreenX(ePt[1]), toScreenY(ePt[0]), 3.5f * density, dotPaint)
        }

        // 绘制车辆/行人动态图标
        if (!dispVehLat.isNaN() && !dispVehLng.isNaN()) {
            val sx = toScreenX(dispVehLng)
            val sy = toScreenY(dispVehLat)
            val key = PlayerIconAnimator.selectFrameKey(vehMode, vehSpeed, dispBearing)
            val bmp = PlayerIconAnimator.bitmapFor(context, vehMode, key, 44)
            iconMatrix.reset()
            iconMatrix.postTranslate(-bmp.width * 0.5f, -bmp.height * 0.5f)
            iconMatrix.postRotate(dispBearing)
            iconMatrix.postTranslate(sx, sy)
            canvas.drawBitmap(bmp, iconMatrix, tilePaint)
        }

        if (needMoreAnim) {
            postInvalidateOnAnimation()
        }
    }

    private fun drawRoutePath(
        canvas: Canvas,
        pts: List<DoubleArray>,
        paint: Paint,
        sxFn: (Double) -> Float,
        syFn: (Double) -> Float
    ) {
        if (pts.size < 2) return
        val path = Path()
        var prevX = sxFn(pts[0][1])
        var prevY = syFn(pts[0][0])
        path.moveTo(prevX, prevY)
        for (i in 1 until pts.size) {
            val x = sxFn(pts[i][1])
            val y = syFn(pts[i][0])
            if (i == pts.lastIndex || (x - prevX) * (x - prevX) + (y - prevY) * (y - prevY) >= 9f) {
                path.lineTo(x, y)
                prevX = x
                prevY = y
            }
        }
        canvas.drawPath(path, paint)
    }

    private fun obtainTile(z: Int, x: Int, y: Int): Bitmap? {
        val styleKey = if (nightMode) "dark" else "day"
        val key = "${styleKey}_${z}_${x}_${y}"
        memCache.get(key)?.let { return it }

        val f = File(cacheDir, "$key.png")
        if (f.isFile && f.length() > 0) {
            BitmapFactory.decodeFile(f.absolutePath)?.let { bmp ->
                memCache.put(key, bmp)
                return bmp
            }
        }

        if (!inflight.add(key)) return null
        tileExecutor.execute {
            try {
                val primaryUrl = if (nightMode) {
                    "https://a.basemaps.cartocdn.com/dark_all/$z/$x/$y.png"
                } else {
                    "https://a.basemaps.cartocdn.com/rastertiles/voyager/$z/$x/$y.png"
                }
                val bytes = downloadTile(primaryUrl) ?: downloadTile("https://tile.openstreetmap.org/$z/$x/$y.png")
                if (bytes != null) {
                    val bmp = BitmapFactory.decodeByteArray(bytes, 0, bytes.size)
                    if (bmp != null) {
                        memCache.put(key, bmp)
                        runCatching {
                            val tmp = File.createTempFile("tile-", ".tmp", cacheDir)
                            tmp.writeBytes(bytes)
                            if (!tmp.renameTo(f)) tmp.delete()
                        }
                        postInvalidate()
                    }
                }
            } finally {
                inflight.remove(key)
            }
        }
        return null
    }

    private fun downloadTile(urlStr: String): ByteArray? = runCatching {
        val conn = (URL(urlStr).openConnection() as HttpURLConnection).apply {
            connectTimeout = 6000
            readTimeout = 6000
            setRequestProperty("User-Agent", "esp32Nav-Android/1.0")
        }
        try {
            if (conn.responseCode in 200..299) conn.inputStream.use { it.readBytes() } else null
        } finally {
            conn.disconnect()
        }
    }.getOrNull()

    private fun normX(lng: Double) = (lng + 180.0) / 360.0

    private fun normY(lat: Double): Double {
        val rad = Math.toRadians(lat.coerceIn(-85.0511, 85.0511))
        return (1.0 - ln(tan(rad) + 1.0 / cos(rad)) / PI) / 2.0
    }

    private fun invNormY(ny: Double): Double {
        val n = PI - 2.0 * PI * ny
        return Math.toDegrees(atan(sinh(n)))
    }
}
