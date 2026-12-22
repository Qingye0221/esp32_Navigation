package com.example.motonav

import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import org.json.JSONArray
import org.json.JSONObject
import java.io.BufferedReader
import java.io.InputStreamReader
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import java.util.concurrent.Executors

/**
 * 实时歌词同步桥接模块：
 * 1. 优先从网易云音乐公开接口秒级检索同步 LRC 歌词时间轴；
 * 2. 备用全球开源 LRCLIB 数据库；
 * 3. 智能识别“车载蓝牙歌词模式”（播放器将实时歌词写入 Title 字段），同一首歌内绝不误判切歌或清空闪断；
 * 4. 使用递增序号 fetchSeq 替代互斥锁，连续切歌永不丢弃最新曲目歌词请求；
 * 5. 动态渲染为 4-bit 灰度位图（严格限制字节数与分片数防丢包），分发至圆屏槽位 12~16。
 */
object LyricsBridge {
    data class LyricCue(val timeMs: Long, val text: String)

    private const val MAX_IMG_BYTES = 7600

    private val handler = Handler(Looper.getMainLooper())
    private val executor = Executors.newSingleThreadExecutor()

    private val lyricsCache = HashMap<String, List<LyricCue>>()

    private var currentStableKey = ""
    private var currentTrackKey = ""
    private var currentRawTitle = ""
    private var activeCues: List<LyricCue> = emptyList()
    private val liveHistory = ArrayDeque<String>()
    private var isPlaying = false
    private var basePosMs = 0L
    private var baseTimeMs = 0L
    private var lastCueIdx = -2
    private var lyricLineActive = false
    @Volatile private var fetchSeq = 0

    private val ticker = object : Runnable {
        override fun run() {
            try {
                tick()
                if (isPlaying && activeCues.isNotEmpty()) {
                    handler.postDelayed(this, 250)
                }
            } catch (_: Throwable) {}
        }
    }

    fun update(
        title: String,
        artist: String,
        durationSec: Int,
        posMs: Long,
        playing: Boolean,
        album: String = "",
        mediaId: String = ""
    ) {
        if (Looper.myLooper() != Looper.getMainLooper()) {
            handler.post { update(title, artist, durationSec, posMs, playing, album, mediaId) }
            return
        }

        try {
            val cleanTitle = cleanTrackName(title)
            val cleanArtist = cleanArtistName(artist)
            val cleanAlbum = album.trim()
            val trackKey = "$cleanTitle - $cleanArtist"

            // 用稳定指纹识别“同一首歌”，防止车载蓝牙歌词修改 Title 时被误判为切歌
            val stableKey = when {
                mediaId.isNotBlank() -> "id:$mediaId"
                (cleanArtist.isNotBlank() || cleanAlbum.isNotBlank()) && durationSec > 0 ->
                    "meta:$cleanArtist|$cleanAlbum|$durationSec"
                else -> ""
            }

            val trackChanged = if (stableKey.isNotBlank() && currentStableKey.isNotBlank()) {
                stableKey != currentStableKey
            } else {
                trackKey != currentTrackKey
            }

            isPlaying = playing
            basePosMs = if (posMs >= 0) posMs else 0L
            baseTimeMs = SystemClock.elapsedRealtime()

            if (trackChanged) {
                currentStableKey = stableKey
                currentTrackKey = trackKey
                currentRawTitle = title
                lastCueIdx = -2
                activeCues = emptyList()
                liveHistory.clear()
                clearScreenLyrics()

                val cached = lyricsCache[trackKey]
                if (cached != null) {
                    activeCues = cached
                } else if (cleanTitle.isNotBlank() && cleanTitle != "未知歌曲" && cleanTitle != "暂无音乐播放" && !cleanTitle.startsWith("请开启")) {
                    fetchLyrics(cleanTitle, cleanArtist, durationSec, trackKey, stableKey)
                }
            } else if (title != currentRawTitle) {
                // 同一首歌内 Title 实时变化 -> 播放器开启了【车载蓝牙歌词】！
                val prevLine = currentRawTitle
                currentRawTitle = title
                if (activeCues.isEmpty() && title.isNotBlank()) {
                    if (prevLine.isNotBlank() && prevLine != title) {
                        liveHistory.addLast(prevLine)
                        while (liveHistory.size > 2) liveHistory.removeFirst()
                    }
                    dispatchLiveLyrics(title)
                }
            }

            handler.removeCallbacks(ticker)
            tick()
            if (isPlaying && activeCues.isNotEmpty()) {
                handler.postDelayed(ticker, 250)
            }
        } catch (_: Throwable) {}
    }

    private fun tick() {
        if (activeCues.isEmpty()) return

        val curPos = if (isPlaying) {
            basePosMs + (SystemClock.elapsedRealtime() - baseTimeMs)
        } else {
            basePosMs
        }

        var curIdx = -1
        for (i in activeCues.indices) {
            if (curPos >= activeCues[i].timeMs) {
                curIdx = i
            } else {
                break
            }
        }

        if (curIdx != lastCueIdx) {
            lastCueIdx = curIdx
            dispatchLyrics(curIdx)
        }
    }

    /** 严格限制渲染后的位图大小 <= MAX_IMG_BYTES，防止超过固件 IMG_MAX(8192) 或 32 分片上限被静默丢弃 */
    private fun renderLyricSafe(text: String, maxW: Int, sizePx: Float, minSizePx: Float): TextImage.Img? {
        if (text.isBlank()) return null
        var curMaxW = maxW
        var curSize = sizePx
        var img = TextImage.render(text, curMaxW, curSize, minSizePx)
        var tries = 0
        while (img != null && img.data.size > MAX_IMG_BYTES && tries < 5) {
            curMaxW = (curMaxW * 0.82f).toInt().coerceAtLeast(240)
            curSize = (curSize - 4f).coerceAtLeast(minSizePx)
            img = TextImage.render(text, curMaxW, curSize, minSizePx)
            tries++
        }
        return img
    }

    /** 通知音乐桥接：普通播放页当前是否有歌词行（槽 12）在显示，用于切换槽 6 文案 */
    private fun setLyricLineActive(active: Boolean) {
        if (lyricLineActive == active) return
        lyricLineActive = active
        MusicBridge.setLyricLineActive(active)
    }

    private fun dispatchLyrics(curIdx: Int) {
        try {
            val prev2Text = if (curIdx > 1 && curIdx - 2 < activeCues.size) activeCues[curIdx - 2].text else ""
            val prevText = if (curIdx > 0 && curIdx - 1 < activeCues.size) activeCues[curIdx - 1].text else ""
            val curText = if (curIdx >= 0 && curIdx < activeCues.size) activeCues[curIdx].text else "♪ · · · ♪"
            val nextText = if (curIdx + 1 < activeCues.size) activeCues[curIdx + 1].text else ""
            val next2Text = if (curIdx + 2 < activeCues.size) activeCues[curIdx + 2].text else ""

            // 槽位 12：当前在唱高亮放大聚焦行 (支持圆屏跑马灯滚动，同时确保字节数不越界)
            val curImg = renderLyricSafe(curText.take(100), 620, 36f, 24f)
            BleLink.sendImage(12, curImg?.w ?: 0, curImg?.h ?: 0, curImg?.data ?: byteArrayOf())
            setLyricLineActive(curImg != null)

            // 槽位 13：上一句歌词
            val prevImg = renderLyricSafe(prevText.take(60), 340, 26f, 18f)
            BleLink.sendImage(13, prevImg?.w ?: 0, prevImg?.h ?: 0, prevImg?.data ?: byteArrayOf())

            // 槽位 15：上上句歌词
            val prev2Img = renderLyricSafe(prev2Text.take(60), 290, 22f, 16f)
            BleLink.sendImage(15, prev2Img?.w ?: 0, prev2Img?.h ?: 0, prev2Img?.data ?: byteArrayOf())

            // 槽位 14：下一句歌词
            val nextImg = renderLyricSafe(nextText.take(60), 340, 26f, 18f)
            BleLink.sendImage(14, nextImg?.w ?: 0, nextImg?.h ?: 0, nextImg?.data ?: byteArrayOf())

            // 槽位 16：下下句歌词
            val next2Img = renderLyricSafe(next2Text.take(60), 290, 22f, 16f)
            BleLink.sendImage(16, next2Img?.w ?: 0, next2Img?.h ?: 0, next2Img?.data ?: byteArrayOf())
        } catch (_: Throwable) {}
    }

    /** 车载蓝牙歌词模式：直接推送当前句 + 最近两句历史，不闪烁清空 */
    private fun dispatchLiveLyrics(curText: String) {
        try {
            val prevText = liveHistory.lastOrNull() ?: ""
            val prev2Text = if (liveHistory.size >= 2) liveHistory.first() else ""

            val curImg = renderLyricSafe(curText.take(100), 620, 36f, 24f)
            BleLink.sendImage(12, curImg?.w ?: 0, curImg?.h ?: 0, curImg?.data ?: byteArrayOf())
            // 车载蓝牙歌词模式下 Title 本身就是歌词行，槽 6 保持歌手，避免与槽 12 重复显示歌词
            setLyricLineActive(false)

            val prevImg = renderLyricSafe(prevText.take(60), 340, 26f, 18f)
            BleLink.sendImage(13, prevImg?.w ?: 0, prevImg?.h ?: 0, prevImg?.data ?: byteArrayOf())

            val prev2Img = renderLyricSafe(prev2Text.take(60), 290, 22f, 16f)
            BleLink.sendImage(15, prev2Img?.w ?: 0, prev2Img?.h ?: 0, prev2Img?.data ?: byteArrayOf())

            BleLink.sendImage(14, 0, 0, byteArrayOf())
            BleLink.sendImage(16, 0, 0, byteArrayOf())
        } catch (_: Throwable) {}
    }

    private fun clearScreenLyrics() {
        setLyricLineActive(false)
        try {
            BleLink.sendImage(12, 0, 0, byteArrayOf())
            BleLink.sendImage(13, 0, 0, byteArrayOf())
            BleLink.sendImage(14, 0, 0, byteArrayOf())
            BleLink.sendImage(15, 0, 0, byteArrayOf())
            BleLink.sendImage(16, 0, 0, byteArrayOf())
        } catch (_: Throwable) {}
    }

    private fun fetchLyrics(title: String, artist: String, durationSec: Int, trackKey: String, stableKey: String) {
        val seq = ++fetchSeq

        executor.execute {
            if (seq != fetchSeq) return@execute
            try {
                // 1. 优先从国内网易云音乐接口秒级获取 LRC (覆盖率最高、速度最快)
                var lrcText = queryNeteaseLyrics(title, artist)
                if (seq != fetchSeq) return@execute

                // 2. 备用从 LRCLIB 获取
                if (lrcText.isNullOrBlank()) {
                    lrcText = queryLrcLibGet(title, artist, durationSec)
                }
                if (seq != fetchSeq) return@execute
                if (lrcText.isNullOrBlank()) {
                    lrcText = queryLrcLibSearch(title, artist)
                }
                if (seq != fetchSeq) return@execute

                if (!lrcText.isNullOrBlank()) {
                    val parsed = parseLrc(lrcText)
                    if (parsed.isNotEmpty()) {
                        handler.post {
                            try {
                                if (lyricsCache.size > 50) {
                                    val firstKey = lyricsCache.keys.firstOrNull()
                                    if (firstKey != null) lyricsCache.remove(firstKey)
                                }
                                lyricsCache[trackKey] = parsed
                                val stillSame = (seq == fetchSeq) &&
                                    ((stableKey.isNotBlank() && currentStableKey == stableKey) || currentTrackKey == trackKey)
                                if (stillSame) {
                                    activeCues = parsed
                                    lastCueIdx = -2
                                    tick()
                                    if (isPlaying) {
                                        handler.removeCallbacks(ticker)
                                        handler.postDelayed(ticker, 250)
                                    }
                                }
                            } catch (_: Throwable) {}
                        }
                    }
                }
            } catch (_: Throwable) {}
        }
    }

    /**
     * 网易云音乐公开歌词接口 (国内毫秒级响应，华语歌词极全)
     */
    private fun queryNeteaseLyrics(title: String, artist: String): String? {
        return try {
            val query = if (artist.isNotBlank() && artist != "未知") "$title $artist" else title
            val encQ = URLEncoder.encode(query.trim(), "UTF-8")
            val searchUrl = "https://music.163.com/api/search/get/web?s=$encQ&type=1&limit=1"
            val searchJson = httpGet(searchUrl) ?: return null
            val sObj = JSONObject(searchJson)
            val songs = sObj.optJSONObject("result")?.optJSONArray("songs") ?: return null
            if (songs.length() == 0) return null
            val songId = songs.getJSONObject(0).optLong("id")
            if (songId <= 0) return null

            val lrcUrl = "https://music.163.com/api/song/lyric?os=pc&id=$songId&lv=-1&kv=-1&tv=-1"
            val lrcJson = httpGet(lrcUrl) ?: return null
            val lyric = JSONObject(lrcJson).optJSONObject("lrc")?.optString("lyric")
            if (!lyric.isNullOrBlank() && lyric != "null") lyric else null
        } catch (_: Throwable) {
            null
        }
    }

    private fun queryLrcLibGet(title: String, artist: String, durationSec: Int): String? {
        return try {
            val encTitle = URLEncoder.encode(title, "UTF-8")
            val encArtist = URLEncoder.encode(artist, "UTF-8")
            val urlStr = "https://lrclib.net/api/get?track_name=$encTitle&artist_name=$encArtist" +
                    (if (durationSec > 0) "&duration=$durationSec" else "")
            httpGetJsonField(urlStr, "syncedLyrics")
        } catch (_: Throwable) {
            null
        }
    }

    private fun queryLrcLibSearch(title: String, artist: String): String? {
        return try {
            val query = "$title $artist".trim()
            val encQ = URLEncoder.encode(query, "UTF-8")
            val urlStr = "https://lrclib.net/api/search?q=$encQ"
            val raw = httpGet(urlStr) ?: return null
            val arr = JSONArray(raw)
            for (i in 0 until arr.length()) {
                val item = arr.getJSONObject(i)
                val synced = item.optString("syncedLyrics", "")
                if (synced.isNotBlank() && synced != "null") {
                    return synced
                }
            }
            null
        } catch (_: Throwable) {
            null
        }
    }

    private fun httpGetJsonField(urlStr: String, field: String): String? {
        val raw = httpGet(urlStr) ?: return null
        return try {
            val obj = JSONObject(raw)
            val v = obj.optString(field, "")
            if (v.isNotBlank() && v != "null") v else null
        } catch (_: Throwable) {
            null
        }
    }

    private fun httpGet(urlStr: String): String? {
        var conn: HttpURLConnection? = null
        return try {
            val url = URL(urlStr)
            conn = (url.openConnection() as HttpURLConnection).apply {
                connectTimeout = 4000
                readTimeout = 4000
                requestMethod = "GET"
                setRequestProperty("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64)")
            }
            if (conn.responseCode == 200) {
                BufferedReader(InputStreamReader(conn.inputStream, Charsets.UTF_8)).use { it.readText() }
            } else {
                null
            }
        } catch (_: Throwable) {
            null
        } finally {
            try { conn?.disconnect() } catch (_: Throwable) {}
        }
    }

    private fun parseLrc(lrcContent: String): List<LyricCue> {
        val list = mutableListOf<LyricCue>()
        val tagRegex = Regex("\\[(\\d{1,2}):(\\d{2}(?:\\.\\d+)?)\\]")
        for (rawLine in lrcContent.lines()) {
            val line = rawLine.trim()
            if (line.isEmpty() || line.startsWith("[ti:") || line.startsWith("[ar:") ||
                line.startsWith("[al:") || line.startsWith("[by:") || line.startsWith("[offset:")) continue

            val matches = tagRegex.findAll(line).toList()
            if (matches.isEmpty()) continue
            val text = line.substring(matches.last().range.last + 1).trim()
            if (text.isEmpty()) continue

            for (match in matches) {
                val min = match.groupValues[1].toLongOrNull() ?: 0L
                val secFloat = match.groupValues[2].toDoubleOrNull() ?: 0.0
                val timeMs = (min * 60 * 1000) + (secFloat * 1000).toLong()
                list.add(LyricCue(timeMs, text))
            }
        }
        return list.sortedBy { it.timeMs }
    }

    private fun cleanTrackName(name: String): String {
        return name.replace(Regex("\\s*[\\(\\[（【].*?[\\)\\]）】]"), "")
            .replace(Regex("(?i)\\s*-\\s*(remastered|live|instrumental|伴奏).*"), "")
            .trim()
    }

    private fun cleanArtistName(artist: String): String {
        return artist.split('/', '&', ',', ';').firstOrNull()?.trim() ?: artist.trim()
    }
}
