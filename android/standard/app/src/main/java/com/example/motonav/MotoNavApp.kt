package com.example.motonav

import android.app.Application
import android.content.Context
import androidx.appcompat.app.AppCompatDelegate

/**
 * 版本：跟随 App 版本，见 MainActivity.kt 里的 APP_VERSION（v6.2 新增）
 *
 * App 一启动（不管是从桌面图标、分享的高德路线，还是系统把后台服务拉起来）最先走这里：
 * 先把 App 里填的高德 key 交给高德各个 SDK，再声明隐私合规，之后才会用到任何高德功能。
 */
class MotoNavApp : Application() {
    override fun onCreate() {
        super.onCreate()
        // 界面外观手动白天/晚上：启动时先把系统栏/系统对话框也同步到偏好，避免只跟随系统
        applyAppearanceMode(this)
        CrashLog.install(this)
        PowerSaver.init(this)
        RideRecorder.init(this)
        MusicBridge.init(this)
        Keys.apply(this)
        NaviBridge.initPrivacy(this)
        AmapCaptureHost.install(this)
    }

}

/** 0 跟随系统 / 1 白天 / 2 晚上，写入 AppCompatDelegate 全局夜间模式（系统栏与系统对话框也一起跟随） */
fun applyAppearanceMode(ctx: Context) {
    val mode = try {
        ctx.getSharedPreferences("ui", Context.MODE_PRIVATE).getInt("appearance", 0)
    } catch (_: Exception) { 0 }
    AppCompatDelegate.setDefaultNightMode(when (mode) {
        1 -> AppCompatDelegate.MODE_NIGHT_NO
        2 -> AppCompatDelegate.MODE_NIGHT_YES
        else -> AppCompatDelegate.MODE_NIGHT_FOLLOW_SYSTEM
    })
}
