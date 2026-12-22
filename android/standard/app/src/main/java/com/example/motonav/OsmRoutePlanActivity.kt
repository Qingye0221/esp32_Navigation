package com.example.motonav

import android.annotation.SuppressLint
import android.content.Intent
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.location.LocationManager
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import java.util.concurrent.Executors
import java.util.concurrent.Future
import kotlin.math.max

/**
 * 纯原生 OSM 路线规划与预览页（零高德 SDK、零高德水印）。
 */
class OsmRoutePlanActivity : AppCompatActivity() {

    companion object {
        const val EXTRA_NAME = "name"
        const val EXTRA_ADDR = "addr"
        const val EXTRA_LAT = "lat"
        const val EXTRA_LNG = "lng"
        const val EXTRA_MODE = "mode"
    }

    private fun withAlpha(c: Int, a: Int) = Color.argb(a, Color.red(c), Color.green(c), Color.blue(c))
    private val S = NavStyle
    private fun dp(v: Int) = S.dpi(this, v)
    private val main = Handler(Looper.getMainLooper())
    private val worker = Executors.newSingleThreadExecutor()
    private var task: Future<*>? = null
    private var generation = 0

    private lateinit var osmMap: OsmMapView
    private lateinit var statusText: TextView
    private lateinit var altRow: LinearLayout
    private lateinit var goBtn: TextView
    private lateinit var simBtn: TextView
    private val modeChips = ArrayList<Pair<Int, TextView>>()

    private var destName = "目的地"
    private var destAddr = ""
    private var destLat = 0.0
    private var destLng = 0.0
    private var travelMode = LocalRouting.DRIVE

    private var routes: List<WebMotorRoute> = emptyList()
    private var selectedIndex = 0
    private var topBar: LinearLayout? = null
    private var bottomCard: LinearLayout? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        S.updateNight(this)
        supportActionBar?.hide()
        WindowCompat.setDecorFitsSystemWindows(window, false)
        window.statusBarColor = Color.TRANSPARENT
        window.navigationBarColor = S.CARD

        destName = intent.getStringExtra(EXTRA_NAME)?.takeIf { it.isNotBlank() } ?: "目的地"
        destAddr = intent.getStringExtra(EXTRA_ADDR).orEmpty()
        destLat = intent.getDoubleExtra(EXTRA_LAT, 0.0)
        destLng = intent.getDoubleExtra(EXTRA_LNG, 0.0)
        travelMode = LocalRouting.normalize(intent.getIntExtra(EXTRA_MODE, LocalRouting.DRIVE))

        val root = FrameLayout(this).apply { setBackgroundColor(S.BG) }
        osmMap = OsmMapView(this).apply {
            nightMode = S.night
            setCenter(destLat, destLng, 14.5)
        }
        root.addView(osmMap, FrameLayout.LayoutParams(-1, -1))

        val top = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            background = GradientDrawable().apply {
                setColor(withAlpha(S.CARD, 235))
                cornerRadius = dp(16).toFloat()
                setStroke(1, S.STROKE)
            }
            setPadding(dp(12), dp(10), dp(12), dp(10))
        }
        topBar = top

        val titleRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        titleRow.addView(TextView(this).apply {
            text = "‹ 返回"
            setTextColor(S.CYAN)
            setTextSize(TypedValue.COMPLEX_UNIT_DIP, 15f)
            setPadding(dp(4), dp(4), dp(12), dp(4))
            setOnClickListener { finish() }
        })
        titleRow.addView(TextView(this).apply {
            text = destName
            setTextColor(S.TEXT)
            setTextSize(TypedValue.COMPLEX_UNIT_DIP, 16f)
            paint.isFakeBoldText = true
            isSingleLine = true
            ellipsize = TextUtils.TruncateAt.END
        }, LinearLayout.LayoutParams(0, -2, 1f))
        top.addView(titleRow)

        val modeRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setPadding(0, dp(8), 0, 0)
        }
        val modes = listOf(
            LocalRouting.DRIVE to "驾车",
            LocalRouting.BICYCLE to "骑行",
            LocalRouting.WALK to "步行"
        )
        for ((m, label) in modes) {
            val chip = TextView(this).apply {
                text = label
                gravity = Gravity.CENTER
                setTextSize(TypedValue.COMPLEX_UNIT_DIP, 13f)
                setPadding(0, dp(7), 0, dp(7))
                setOnClickListener {
                    if (travelMode != m) {
                        travelMode = m
                        styleModeChips()
                        calculateRoute()
                    }
                }
            }
            modeChips.add(m to chip)
            modeRow.addView(chip, LinearLayout.LayoutParams(0, -2, 1f).apply {
                if (m != LocalRouting.WALK) rightMargin = dp(6)
            })
        }
        top.addView(modeRow)
        styleModeChips()

        root.addView(top, FrameLayout.LayoutParams(-1, -2, Gravity.TOP).apply {
            setMargins(dp(12), dp(12), dp(12), 0)
        })

        val bot = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            background = GradientDrawable().apply {
                setColor(withAlpha(S.CARD, 242))
                cornerRadii = floatArrayOf(dp(20).toFloat(), dp(20).toFloat(), dp(20).toFloat(), dp(20).toFloat(), 0f, 0f, 0f, 0f)
                setStroke(1, S.STROKE)
            }
            setPadding(dp(16), dp(14), dp(16), dp(16))
        }
        bottomCard = bot

        statusText = TextView(this).apply {
            text = "正在规划 OSM 路线…"
            setTextColor(S.SUB)
            setTextSize(TypedValue.COMPLEX_UNIT_DIP, 13f)
        }
        bot.addView(statusText)

        altRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setPadding(0, dp(10), 0, dp(12))
        }
        bot.addView(altRow)

        val btnRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        simBtn = TextView(this).apply {
            text = "模拟导航"
            gravity = Gravity.CENTER
            setTextColor(S.TEXT)
            setTextSize(TypedValue.COMPLEX_UNIT_DIP, 15f)
            paint.isFakeBoldText = true
            background = GradientDrawable().apply {
                setColor(S.CARD2)
                cornerRadius = dp(12).toFloat()
                setStroke(1, S.STROKE)
            }
            setOnClickListener { startNav(emulate = true) }
        }
        goBtn = TextView(this).apply {
            text = "开始导航"
            gravity = Gravity.CENTER
            setTextColor(Color.WHITE)
            setTextSize(TypedValue.COMPLEX_UNIT_DIP, 15f)
            paint.isFakeBoldText = true
            background = GradientDrawable().apply {
                setColor(S.CYAN_BTN)
                cornerRadius = dp(12).toFloat()
            }
            setOnClickListener { startNav(emulate = false) }
        }
        btnRow.addView(simBtn, LinearLayout.LayoutParams(0, dp(46), 1f).apply { rightMargin = dp(10) })
        btnRow.addView(goBtn, LinearLayout.LayoutParams(0, dp(46), 2f))
        bot.addView(btnRow)

        root.addView(bot, FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM))
        setContentView(root)

        ViewCompat.setOnApplyWindowInsetsListener(root) { _, ins ->
            val bars = ins.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
            (top.layoutParams as FrameLayout.LayoutParams).topMargin = bars.top + dp(10)
            bot.setPadding(dp(16), dp(14), dp(16), dp(16) + bars.bottom)
            top.requestLayout()
            bot.requestLayout()
            ins
        }

        calculateRoute()
    }

    private fun styleModeChips() {
        for ((m, chip) in modeChips) {
            val active = (m == travelMode)
            chip.setTextColor(if (active) Color.WHITE else S.SUB)
            chip.background = GradientDrawable().apply {
                setColor(if (active) S.CYAN_BTN else S.CARD2)
                cornerRadius = dp(10).toFloat()
            }
        }
    }

    @SuppressLint("MissingPermission")
    private fun currentStartGcj(): DoubleArray? = runCatching {
        val lm = getSystemService(LOCATION_SERVICE) as LocationManager
        lm.getProviders(true).mapNotNull { lm.getLastKnownLocation(it) }.maxByOrNull { it.time }
            ?.let { MapGeo.wgsToGcj(it.latitude, it.longitude) }
    }.getOrNull()

    private fun calculateRoute() {
        val start = currentStartGcj()
        if (start == null) {
            statusText.text = "暂未获取到当前位置，请打开手机 GPS 后重试"
            statusText.setTextColor(S.RED)
            return
        }
        val gen = ++generation
        task?.cancel(true)
        routes = emptyList()
        selectedIndex = 0
        altRow.removeAllViews()
        statusText.text = "正在规划 OSM 路线…"
        statusText.setTextColor(S.SUB)
        osmMap.setRoutes(emptyList(), 0)

        task = worker.submit {
            val res = runCatching {
                OsmRoutingClient.route(start[0], start[1], destLat, destLng, destName, travelMode)
            }
            main.post {
                if (isFinishing || isDestroyed || gen != generation) return@post
                res.onSuccess { list ->
                    routes = list
                    selectedIndex = 0
                    renderRoutes()
                }.onFailure { e ->
                    statusText.text = "OSM 算路失败：${e.message ?: "请检查网络"}"
                    statusText.setTextColor(S.RED)
                }
            }
        }
    }

    private fun renderRoutes() {
        altRow.removeAllViews()
        if (routes.isEmpty()) return
        val chosen = routes[selectedIndex]
        val kmStr = "%.1f 公里".format(chosen.distance / 1000.0)
        val minStr = "${max(1, chosen.seconds / 60)} 分钟"
        statusText.text = "共 ${routes.size} 条路线 · 已选：$kmStr · 约 $minStr"
        statusText.setTextColor(S.TEXT)

        for (i in routes.indices.take(3)) {
            val r = routes[i]
            val active = (i == selectedIndex)
            val card = LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL
                setPadding(dp(10), dp(8), dp(10), dp(8))
                background = GradientDrawable().apply {
                    setColor(if (active) withAlpha(S.CYAN, 36) else S.CARD2)
                    cornerRadius = dp(10).toFloat()
                    setStroke(if (active) dp(2) else 1, if (active) S.CYAN else S.STROKE)
                }
                setOnClickListener {
                    selectedIndex = i
                    renderRoutes()
                }
            }
            card.addView(TextView(this).apply {
                text = if (i == 0) "推荐路线" else "备选 ${i + 1}"
                setTextColor(if (active) S.CYAN else S.SUB)
                setTextSize(TypedValue.COMPLEX_UNIT_DIP, 11f)
            })
            card.addView(TextView(this).apply {
                text = "${max(1, r.seconds / 60)} 分钟"
                setTextColor(S.TEXT)
                setTextSize(TypedValue.COMPLEX_UNIT_DIP, 15f)
                paint.isFakeBoldText = true
            })
            card.addView(TextView(this).apply {
                text = "%.1f km".format(r.distance / 1000.0)
                setTextColor(S.SUB)
                setTextSize(TypedValue.COMPLEX_UNIT_DIP, 12f)
            })
            altRow.addView(card, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f).apply {
                if (i + 1 < minOf(3, routes.size)) rightMargin = dp(8)
            })
        }

        osmMap.setRoutes(routes, selectedIndex)
        osmMap.post {
            val padTop = (topBar?.bottom ?: dp(110)) + dp(12)
            val padBot = (bottomCard?.height ?: dp(210)) + dp(12)
            osmMap.fitBounds(chosen.points, padTop, padBot)
        }
    }

    private fun startNav(emulate: Boolean) {
        val chosen = routes.getOrNull(selectedIndex)
        if (chosen == null) {
            Toast.makeText(this, "请等待路线规划完成", Toast.LENGTH_SHORT).show()
            return
        }
        if (!NavService.running) NavService.start(this)
        WebMotorGuide.startOsm(this, chosen, travelMode, emulate)
        startActivity(Intent(this, MotorWebNavActivity::class.java))
        finish()
    }

    override fun onDestroy() {
        task?.cancel(true)
        worker.shutdownNow()
        super.onDestroy()
    }
}
