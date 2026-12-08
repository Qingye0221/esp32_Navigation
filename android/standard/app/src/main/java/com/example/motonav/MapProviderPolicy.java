package com.example.motonav;

/** 地图数据源策略：支持高德（默认）与 OSM 矢量瓦片，两者严格隔离。 */
public final class MapProviderPolicy {
    public static final int SOURCE_AMAP = 3;
    public static final int SOURCE_OSM = 4;

    private MapProviderPolicy() {}

    public static int normalize(int source) {
        return source == SOURCE_OSM ? SOURCE_OSM : SOURCE_AMAP;
    }

    public static boolean usesAmap(int source, int theme) {
        return MapStylePolicy.usesBasemap(theme) && normalize(source) == SOURCE_AMAP;
    }

    public static boolean usesOsm(int source, int theme) {
        return MapStylePolicy.usesBasemap(theme) &&
            theme != 10 /* THEME_SAT */ &&
            normalize(source) == SOURCE_OSM;
    }
}
