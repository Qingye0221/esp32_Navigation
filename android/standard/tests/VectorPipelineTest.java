package com.example.motonav;

import java.io.ByteArrayOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.zip.Inflater;

public final class VectorPipelineTest {
    private static int checks = 0;

    private static void check(boolean cond, String msg) {
        if (!cond) throw new AssertionError(msg);
        checks++;
    }

    private static int u16(byte[] b, int o) {
        return (b[o] & 0xFF) | ((b[o + 1] & 0xFF) << 8);
    }

    private static int i32(byte[] b, int o) {
        return (b[o] & 0xFF) | ((b[o + 1] & 0xFF) << 8) |
            ((b[o + 2] & 0xFF) << 16) | ((b[o + 3] & 0xFF) << 24);
    }

    private static byte[] decompressZchkIfNeeded(byte[] raw) throws Exception {
        if (raw.length >= 8 && raw[0] == 'Z' && raw[1] == 'C' && raw[2] == 'H' && raw[3] == 'K') {
            int rawLen = i32(raw, 4);
            Inflater inf = new Inflater();
            inf.setInput(raw, 8, raw.length - 8);
            byte[] out = new byte[rawLen];
            int got = inf.inflate(out);
            inf.end();
            check(got == rawLen, "ZCHK inflate length mismatch");
            return out;
        }
        return raw;
    }

    // ---- 轻量 Protobuf 构造辅助（用于生成标准 MVT v2 PBF 测试样本） ----
    private static void writeVarint(ByteArrayOutputStream o, long v) {
        while ((v & ~0x7FL) != 0L) {
            o.write((int) ((v & 0x7FL) | 0x80L));
            v >>>= 7;
        }
        o.write((int) v);
    }

    private static void writeTag(ByteArrayOutputStream o, int field, int wire) {
        writeVarint(o, ((long) field << 3) | wire);
    }

    private static void writeBytesField(ByteArrayOutputStream o, int field, byte[] data) {
        writeTag(o, field, 2);
        writeVarint(o, data.length);
        o.write(data, 0, data.length);
    }

    private static long zigZag(int v) {
        return ((long) v << 1) ^ (v >> 31);
    }

    private static byte[] buildSampleMvt() {
        ByteArrayOutputStream tile = new ByteArrayOutputStream();

        // Layer 1: transportation (motorway LineString)
        {
            ByteArrayOutputStream layer = new ByteArrayOutputStream();
            writeBytesField(layer, 1, "transportation".getBytes(StandardCharsets.UTF_8));
            writeBytesField(layer, 3, "class".getBytes(StandardCharsets.UTF_8));
            ByteArrayOutputStream val = new ByteArrayOutputStream();
            writeBytesField(val, 1, "motorway".getBytes(StandardCharsets.UTF_8));
            writeBytesField(layer, 4, val.toByteArray());

            ByteArrayOutputStream feat = new ByteArrayOutputStream();
            ByteArrayOutputStream tags = new ByteArrayOutputStream();
            writeVarint(tags, 0); writeVarint(tags, 0);
            writeBytesField(feat, 2, tags.toByteArray());
            writeTag(feat, 3, 0); writeVarint(feat, 2); // LINESTRING
            ByteArrayOutputStream geom = new ByteArrayOutputStream();
            writeVarint(geom, (1 << 3) | 1); // MoveTo(1)
            writeVarint(geom, zigZag(100)); writeVarint(geom, zigZag(100));
            writeVarint(geom, (1 << 3) | 2); // LineTo(1)
            writeVarint(geom, zigZag(2000)); writeVarint(geom, zigZag(0));
            writeBytesField(feat, 4, geom.toByteArray());
            writeBytesField(layer, 2, feat.toByteArray());

            writeTag(layer, 5, 0); writeVarint(layer, 4096);
            writeBytesField(tile, 3, layer.toByteArray());
        }

        // Layer 2: building (Polygon with render_height = 48.0)
        {
            ByteArrayOutputStream layer = new ByteArrayOutputStream();
            writeBytesField(layer, 1, "building".getBytes(StandardCharsets.UTF_8));
            writeBytesField(layer, 3, "render_height".getBytes(StandardCharsets.UTF_8));
            ByteArrayOutputStream val = new ByteArrayOutputStream();
            writeTag(val, 3, 1); // double_value
            long bits = Double.doubleToLongBits(48.0);
            for (int i = 0; i < 8; i++) val.write((int) ((bits >>> (8 * i)) & 0xFF));
            writeBytesField(layer, 4, val.toByteArray());

            ByteArrayOutputStream feat = new ByteArrayOutputStream();
            ByteArrayOutputStream tags = new ByteArrayOutputStream();
            writeVarint(tags, 0); writeVarint(tags, 0);
            writeBytesField(feat, 2, tags.toByteArray());
            writeTag(feat, 3, 0); writeVarint(feat, 3); // POLYGON
            ByteArrayOutputStream geom = new ByteArrayOutputStream();
            writeVarint(geom, (1 << 3) | 1); // MoveTo(1)
            writeVarint(geom, zigZag(500)); writeVarint(geom, zigZag(500));
            writeVarint(geom, (3 << 3) | 2); // LineTo(3)
            writeVarint(geom, zigZag(200)); writeVarint(geom, zigZag(0));
            writeVarint(geom, zigZag(0));   writeVarint(geom, zigZag(200));
            writeVarint(geom, zigZag(-200)); writeVarint(geom, zigZag(0));
            writeVarint(geom, (1 << 3) | 7); // ClosePath(1)
            writeBytesField(feat, 4, geom.toByteArray());
            writeBytesField(layer, 2, feat.toByteArray());

            writeTag(layer, 5, 0); writeVarint(layer, 4096);
            writeBytesField(tile, 3, layer.toByteArray());
        }

        return tile.toByteArray();
    }

    public static void main(String[] args) throws Exception {
        // 1. 数据源隔离策略检查
        check(MapProviderPolicy.usesAmap(MapProviderPolicy.SOURCE_AMAP, 1), "AMap uses AMap");
        check(!MapProviderPolicy.usesOsm(MapProviderPolicy.SOURCE_AMAP, 1), "AMap never uses OSM");
        check(MapProviderPolicy.usesOsm(MapProviderPolicy.SOURCE_OSM, 1), "OSM uses OSM");
        check(!MapProviderPolicy.usesAmap(MapProviderPolicy.SOURCE_OSM, 1), "OSM never uses AMap");

        // 2. MVT 解码 + 精确楼高 BLD3D 检查
        MapGeo.Frame frame = new MapGeo.Frame(31.2304, 121.4737, 12);
        byte[] mvt = buildSampleMvt();
        MvtDecoder.TileResult res = MvtDecoder.INSTANCE.decode(mvt, 14, 13720, 6685, frame, true);
        check(res.getFeatures().size() == 1, "MVT decoded 1 road feature");
        check(res.getFeatures().get(0).getCls() == 1 && !res.getFeatures().get(0).getPoly(), "Motorway mapped to cls=1");
        check(res.getBuildings().size() == 1, "MVT decoded 1 building");
        check(res.getBuildings().get(0).getHeightM() == 48, "Building heightM == 48m");

        MvtDecoder.OsmBuilding b = res.getBuildings().get(0);
        double cx = 0.5 * (b.getMinx() + b.getMaxx());
        double cy = 0.5 * (b.getMiny() + b.getMaxy());
        byte[] bld3dRaw = MvtDecoder.INSTANCE.encodeBld3D(res.getBuildings(), 12, null, cx, cy);
        check(bld3dRaw != null && bld3dRaw.length >= 22, "BLD3D packet encoded");
        byte[] bld3d = bld3dRaw;
        if (bld3dRaw.length >= 8 && bld3dRaw[0] == 'Z' && bld3dRaw[1] == 'B' && bld3dRaw[2] == 'L' && bld3dRaw[3] == 'D') {
            int rawLen = i32(bld3dRaw, 4);
            Inflater inf = new Inflater();
            inf.setInput(bld3dRaw, 8, bld3dRaw.length - 8);
            bld3d = new byte[rawLen];
            check(inf.inflate(bld3d) == rawLen, "ZBLD inflate length match");
            inf.end();
        }
        check(u16(bld3d, 0) == 12 && u16(bld3d, 10) == 1, "BLD3D header frame & count");
        check((bld3d[20] & 0xFF) == 48, "BLD3D wire height == 48m");

        // 3. 高德端侧矢量化 + ZCHK 压缩检查
        int w = 200, h = 200;
        byte[] grid = new byte[w * h];
        // 矩形水系 (idx=3)
        for (int y = 20; y < 60; y++) for (int x = 20; x < 70; x++) grid[y * w + x] = 3;
        // 十字道路 (idx=1, 宽度 6px)
        for (int y = 100; y < 106; y++) for (int x = 10; x < 190; x++) grid[y * w + x] = 1;
        for (int y = 10; y < 190; y++) for (int x = 100; x < 106; x++) grid[y * w + x] = 1;

        byte[] zchk = RasterVectorizer.INSTANCE.vectorizeGrid(
            12, -200, 200, w, h, 2.0, grid, 0.0, 0.0, 200.0, 190000, 7000, () -> false);
        byte[] plain = decompressZchkIfNeeded(zchk);
        check(u16(plain, 0) == 12, "Vector chunk frameId == 12");
        int featCount = u16(plain, 10);
        check(featCount >= 2, "RasterVectorizer produced water polygon + road skeletons: " + featCount);

        // 4. 面排序验证：CLS_PARK(10) 必须先于 CLS_WATER(11) 绘制，避免绿地遮盖水系
        java.util.List<MapGeo.Feature> orderFeats = java.util.Arrays.asList(
            new MapGeo.Feature(MapGeo.CLS_WATER, true, new double[]{0, 0, 20, 0, 20, 20}),
            new MapGeo.Feature(MapGeo.CLS_PARK, true, new double[]{0, 0, 50, 0, 50, 50})
        );
        byte[] ordered = MapGeo.INSTANCE.encodeChunk(12, 0.0, 0.0, 100.0, orderFeats, 190000, 7000);
        check(u16(ordered, 10) == 2, "Encoded 2 polygons");
        int firstCls = ordered[12] & 0x7F;
        int firstNp = u16(ordered, 13);
        int secondCls = ordered[15 + firstNp * 4] & 0x7F;
        check(firstCls == MapGeo.CLS_PARK && secondCls == MapGeo.CLS_WATER,
            "Polygon draw order: park(10) before water(11)");

        // 5. OSRM maneuver 映射验证
        check("左转".equals(OsmRoutingClient.INSTANCE.mapManeuverAction("turn", "left")), "OSRM left");
        check("掉头".equals(OsmRoutingClient.INSTANCE.mapManeuverAction("turn", "uturn")), "OSRM uturn");
        check("到达目的地".equals(OsmRoutingClient.INSTANCE.mapManeuverAction("arrive", "")), "OSRM arrive");

        System.out.println("PASS: " + checks + " checks; source isolation, MVT decode + height BLD3D, RasterVectorizer + ZCHK, poly order & OSRM");
    }
}
