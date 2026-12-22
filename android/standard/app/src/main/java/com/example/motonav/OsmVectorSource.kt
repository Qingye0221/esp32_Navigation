package com.example.motonav

import android.content.Context
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.ln
import kotlin.math.tan

/**
 * OSM 真矢量数据源：拉取覆盖当前视野的 MVT 瓦片并打包为 TYPE_CHUNK (ZCHK) + 高精度 TYPE_BLD3D。
 */
object OsmVectorSource {
    data class VectorChunkResult(
        val chunkBytes: ByteArray,
        val bld3dBytes: ByteArray?,
        val tileCount: Int,
        val zoomLevel: Int
    )

    private fun latLngToTile(lat: Double, lng: Double, z: Int): Pair<Int, Int> {
        val n = 1 shl z
        val x = floor((lng + 180.0) / 360.0 * n).toInt().coerceIn(0, n - 1)
        val latRad = Math.toRadians(lat.coerceIn(-85.0511, 85.0511))
        val y = floor((1.0 - ln(tan(latRad) + 1.0 / cos(latRad)) / PI) / 2.0 * n).toInt().coerceIn(0, n - 1)
        return x to y
    }

    fun build(
        ctx: Context,
        frame: MapGeo.Frame,
        cx: Double,
        cy: Double,
        half: Double,
        includeBuildings: Boolean,
        routeXY: DoubleArray?,
        maxBytes: Int,
        maxFeat: Int,
        shouldCancel: () -> Boolean = { false }
    ): VectorChunkResult {
        val z = if (half > 1800.0) 11 else 14
        val pad = if (half > 1800.0) half else (half + 150.0)

        val wgsSW = MapGeo.gcjToWgs(frame.lat(cy - pad), frame.lng(cx - pad))
        val wgsNE = MapGeo.gcjToWgs(frame.lat(cy + pad), frame.lng(cx + pad))

        val (tx0, ty1) = latLngToTile(wgsSW[0], wgsSW[1], z)
        val (tx1, ty0) = latLngToTile(wgsNE[0], wgsNE[1], z)

        val xMin = minOf(tx0, tx1)
        val xMax = maxOf(tx0, tx1)
        val yMin = minOf(ty0, ty1)
        val yMax = maxOf(ty0, ty1)

        val allFeatures = ArrayList<MapGeo.Feature>(1024)
        val allBuildings = ArrayList<MvtDecoder.OsmBuilding>(512)
        var tileCount = 0

        val wantBld = includeBuildings && half <= 1800.0
        for (ty in yMin..yMax) {
            for (tx in xMin..xMax) {
                if (shouldCancel()) throw InterruptedException()
                val raw = OsmVectorTileClient.fetchTile(ctx, z, tx, ty, shouldCancel)
                val decoded = MvtDecoder.decode(raw, z, tx, ty, frame, wantBld)
                allFeatures.addAll(decoded.features)
                if (wantBld) allBuildings.addAll(decoded.buildings)
                tileCount++
            }
        }

        val chunkBytes = MapGeo.encodeChunkCompressed(frame.id, cx, cy, half, allFeatures, maxBytes, maxFeat)
        val bld3dBytes = if (wantBld) {
            MvtDecoder.encodeBld3D(allBuildings, frame.id, routeXY, cx, cy)
        } else null

        return VectorChunkResult(chunkBytes, bld3dBytes, tileCount, z)
    }
}
