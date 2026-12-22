package com.example.motonav

import android.content.Context
import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.ConcurrentHashMap

/**
 * OSM MVT (.pbf) 矢量瓦片下载与磁盘/内存两级缓存客户端。
 * 默认使用 OpenFreeMap TileJSON（零商业 Key），也支持自定义 MVT URL 模板。
 */
object OsmVectorTileClient {
    private const val TILEJSON_URL = "https://tiles.openfreemap.org/planet"
    private const val CACHE_DIR = "osm_mvt"
    private const val MAX_CACHE_BYTES = 128L * 1024L * 1024L
    private const val MAX_AGE_MS = 7L * 24L * 3600L * 1000L

    @Volatile
    var customUrlTemplate: String = ""

    @Volatile
    private var discoveredTemplate: String? = null

    @Volatile
    private var discoveredAt: Long = 0L

    private val memCache = object : LinkedHashMap<String, ByteArray>(32, 0.75f, true) {
        override fun removeEldestEntry(eldest: MutableMap.MutableEntry<String, ByteArray>?) = size > 32
    }
    private val inflight = ConcurrentHashMap<String, Any>()

    @Synchronized
    fun clearMemoryCache() {
        memCache.clear()
    }

    private fun resolveTemplate(shouldCancel: () -> Boolean): String {
        val custom = customUrlTemplate.trim()
        if (custom.contains("{z}") && custom.contains("{x}") && custom.contains("{y}")) {
            return custom
        }
        val now = System.currentTimeMillis()
        val cached = discoveredTemplate
        if (cached != null && now - discoveredAt < 6L * 3600L * 1000L) {
            return cached
        }
        if (shouldCancel()) throw InterruptedException()
        val jsonText = httpGetString(TILEJSON_URL, 8000)
        val arr = JSONObject(jsonText).optJSONArray("tiles")
        val tmpl = arr?.optString(0)?.takeIf { it.contains("{z}") && it.contains("{x}") && it.contains("{y}") }
            ?: throw IOException("OpenFreeMap TileJSON 未返回有效瓦片模板")
        discoveredTemplate = tmpl
        discoveredAt = now
        return tmpl
    }

    fun fetchTile(ctx: Context, z: Int, tx: Int, ty: Int, shouldCancel: () -> Boolean = { false }): ByteArray {
        val key = "${z}_${tx}_${ty}"
        synchronized(memCache) {
            memCache[key]?.let { return it }
        }

        val dir = File(ctx.cacheDir, CACHE_DIR).apply { mkdirs() }
        val custom = customUrlTemplate.trim()
        val prefix = if (custom.isNotEmpty()) "c${custom.hashCode() and 0xFFFF}_" else "ofm_"
        val cacheFile = File(dir, "${prefix}${key}.pbf")
        if (cacheFile.isFile && cacheFile.length() > 0) {
            val age = System.currentTimeMillis() - cacheFile.lastModified()
            if (age in 0..MAX_AGE_MS) {
                val bytes = cacheFile.readBytes()
                synchronized(memCache) { memCache[key] = bytes }
                return bytes
            }
        }

        val lock = inflight.computeIfAbsent(key) { Any() }
        synchronized(lock) {
            try {
                synchronized(memCache) {
                    memCache[key]?.let { return it }
                }
                if (shouldCancel()) throw InterruptedException()
                val tmpl = resolveTemplate(shouldCancel)
                val url = tmpl
                    .replace("{z}", z.toString())
                    .replace("{x}", tx.toString())
                    .replace("{y}", ty.toString())
                val bytes = httpGetBytes(url, 12000, shouldCancel)
                if (bytes.isEmpty()) throw IOException("OSM 瓦片为空 ($z/$tx/$ty)")

                try {
                    trimCacheIfNeeded(dir)
                    val tmp = File.createTempFile("mvt-", ".tmp", dir)
                    tmp.writeBytes(bytes)
                    if (!tmp.renameTo(cacheFile)) tmp.delete()
                } catch (_: Exception) {
                }

                synchronized(memCache) { memCache[key] = bytes }
                return bytes
            } finally {
                inflight.remove(key, lock)
            }
        }
    }

    private fun trimCacheIfNeeded(dir: File) {
        val files = dir.listFiles() ?: return
        var total = files.sumOf { it.length() }
        if (total <= MAX_CACHE_BYTES) return
        val sorted = files.sortedBy { it.lastModified() }
        for (f in sorted) {
            if (total <= MAX_CACHE_BYTES * 3 / 4) break
            val len = f.length()
            if (f.delete()) total -= len
        }
    }

    private fun httpGetString(urlStr: String, timeoutMs: Int): String {
        return String(httpGetBytes(urlStr, timeoutMs) { false }, Charsets.UTF_8)
    }

    private fun httpGetBytes(urlStr: String, timeoutMs: Int, shouldCancel: () -> Boolean): ByteArray {
        if (shouldCancel()) throw InterruptedException()
        val conn = (URL(urlStr).openConnection() as HttpURLConnection).apply {
            requestMethod = "GET"
            connectTimeout = timeoutMs
            readTimeout = timeoutMs
            setRequestProperty("User-Agent", "esp32Nav-Android/1.0")
            setRequestProperty("Accept", "application/x-protobuf,application/vnd.mapbox-vector-tile,*/*")
        }
        try {
            val code = conn.responseCode
            if (code !in 200..299) {
                throw IOException("OSM 服务返回 HTTP $code")
            }
            conn.inputStream.use { ins ->
                return ins.readBytes()
            }
        } finally {
            conn.disconnect()
        }
    }
}
