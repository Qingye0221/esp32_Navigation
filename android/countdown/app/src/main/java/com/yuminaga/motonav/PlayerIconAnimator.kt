package com.yuminaga.motonav

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.os.SystemClock
import java.util.concurrent.ConcurrentHashMap

/**
 * 多出行模式动态位置图标控制器（汽车 / 摩托车 / 自行车 / 步行）。
 * 依据当前模式、车速、加速度趋势及航向角变化率选择对应的动画精灵帧。
 */
object PlayerIconAnimator {
    const val MODE_CAR = 0
    const val MODE_MOTO = 1
    const val MODE_BIKE = 2
    const val MODE_WALK = 3

    private val cache = ConcurrentHashMap<String, Bitmap>()
    private var lastSpeed = -1f
    private var lastSpeedMs = 0L
    private var smoothAccelG = 0f

    private var lastBearing = Float.NaN
    private var lastBearingMs = 0L
    private var smoothTurnRate = 0f

    fun reset() {
        lastSpeed = -1f
        lastSpeedMs = 0L
        smoothAccelG = 0f
        lastBearing = Float.NaN
        lastBearingMs = 0L
        smoothTurnRate = 0f
    }

    fun defaultKey(mode: Int): String = when (mode) {
        MODE_MOTO -> "ic_player_moto_c"
        MODE_BIKE -> "ic_player_bike_idle"
        MODE_WALK -> "ic_player_walk_idle"
        else -> "ic_player_car_idle"
    }

    fun selectFrameKey(mode: Int, speedKmh: Int, bearingDeg: Float, nowMs: Long = SystemClock.elapsedRealtime()): String {
        if (speedKmh >= 0) {
            if (lastSpeedMs > 0L && nowMs > lastSpeedMs) {
                val dt = (nowMs - lastSpeedMs) / 1000f
                if (dt in 0.15f..3.0f) {
                    val instG = (speedKmh - lastSpeed) / (3.6f * 9.8f * dt)
                    smoothAccelG = smoothAccelG * 0.65f + instG * 0.35f
                    lastSpeed = speedKmh.toFloat()
                    lastSpeedMs = nowMs
                } else if (dt >= 3.0f) {
                    smoothAccelG = 0f
                    lastSpeed = speedKmh.toFloat()
                    lastSpeedMs = nowMs
                }
            } else {
                lastSpeed = speedKmh.toFloat()
                lastSpeedMs = nowMs
            }
        }

        if (!bearingDeg.isNaN()) {
            if (!lastBearing.isNaN() && lastBearingMs > 0L && nowMs > lastBearingMs) {
                val dt = (nowMs - lastBearingMs) / 1000f
                if (dt in 0.08f..2.5f) {
                    var dh = bearingDeg - lastBearing
                    while (dh > 180f) dh -= 360f
                    while (dh < -180f) dh += 360f
                    smoothTurnRate = smoothTurnRate * 0.65f + (dh / dt) * 0.35f
                    lastBearing = bearingDeg
                    lastBearingMs = nowMs
                } else if (dt >= 2.5f) {
                    smoothTurnRate = 0f
                    lastBearing = bearingDeg
                    lastBearingMs = nowMs
                }
            } else {
                lastBearing = bearingDeg
                lastBearingMs = nowMs
            }
        }

        return when (mode) {
            MODE_MOTO -> {
                val lean = smoothTurnRate * 0.85f
                when {
                    lean <= -15f -> "ic_player_moto_l2"
                    lean <= -5f -> "ic_player_moto_l1"
                    lean >= 15f -> "ic_player_moto_r2"
                    lean >= 5f -> "ic_player_moto_r1"
                    else -> "ic_player_moto_c"
                }
            }
            MODE_BIKE -> {
                if (speedKmh <= 1) "ic_player_bike_idle"
                else {
                    val periodMs = (420 - speedKmh * 8).coerceIn(130, 360)
                    val seq = arrayOf("ic_player_bike_l", "ic_player_bike_m", "ic_player_bike_r", "ic_player_bike_m")
                    seq[((nowMs / periodMs) % 4L).toInt()]
                }
            }
            MODE_WALK -> {
                if (speedKmh <= 0) "ic_player_walk_idle"
                else {
                    val periodMs = (340 - speedKmh * 20).coerceIn(120, 280)
                    val seq = arrayOf("ic_player_walk_1", "ic_player_walk_2", "ic_player_walk_3", "ic_player_walk_4")
                    seq[((nowMs / periodMs) % 4L).toInt()]
                }
            }
            else -> when {
                smoothAccelG >= 0.07f -> "ic_player_car_accel"
                smoothAccelG <= -0.07f -> "ic_player_car_brake"
                else -> "ic_player_car_idle"
            }
        }
    }

    fun bitmapFor(context: Context, mode: Int, keyOverride: String? = null, sizeDp: Int = 46): Bitmap {
        val key = keyOverride ?: defaultKey(mode)
        val cacheKey = "$key@$sizeDp"
        cache[cacheKey]?.let { return it }
        val app = context.applicationContext
        val resId = app.resources.getIdentifier(key, "drawable", app.packageName)
        val raw = if (resId != 0) BitmapFactory.decodeResource(app.resources, resId) else null
        val targetPx = (sizeDp * app.resources.displayMetrics.density).toInt().coerceAtLeast(36)
        val bmp = if (raw != null) {
            if (raw.width == targetPx && raw.height == targetPx) raw
            else Bitmap.createScaledBitmap(raw, targetPx, targetPx, true)
        } else {
            Bitmap.createBitmap(targetPx, targetPx, Bitmap.Config.ARGB_8888)
        }
        cache[cacheKey] = bmp
        return bmp
    }
}
