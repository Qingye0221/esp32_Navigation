#pragma once
#include <Arduino.h>

// 处理文字类消息
void handleText(const String &m) {
  if (m.startsWith("#LY,")) {
    unsigned long gen = 0; unsigned title = 0, artist = 0;
    if (sscanf(m.c_str(), "#LY,%lu,%u,%u", &gen, &title, &artist) == 3 && gen == appleMedia.generation &&
        title == appleMedia.values[0].revision && artist == appleMedia.values[1].revision) {
      lyricImageGeneration = gen; lyricImageTitleRevision = title; lyricImageArtistRevision = artist;
    } else { lyricImageGeneration = 0; imgs[12].showW = 0; imgs[12].showH = 0; imgs[12].recvId = -1; }
    return;
  }
  if (m == "#ML,0" || m == "#ML,1") {
    bool wasEnabled = musicLyrics;
    musicLyrics = m == "#ML,1";
    if (!musicLyrics) {
      lyricImageGeneration = 0; imgs[12].showW = 0; imgs[12].showH = 0; imgs[12].recvId = -1; imgs[12].recvMask = 0; imgs[12].recvParts = 0;
      // Older companion renderers may have put lyrics in the artist bitmap.
      // Ask for a fresh title/artist once per connection or on an actual OFF transition.
      static uint32_t refreshedEpoch = 0xffffffff;
      if (wasEnabled || refreshedEpoch != mediaConnectionEpoch) {
        refreshedEpoch = mediaConnectionEpoch;
        imgs[6].showW = 0; imgs[6].showH = 0; imgs[6].recvId = -1; pendingEvt = "T,M,Q";
      }
    }
    pendingLyricsStatus = String("ML,") + (musicLyrics ? 1 : 0);
    Serial.printf("MEDIA LYRICS enabled=%d\n", musicLyrics);
    musicDirty = true; return;
  }
  if (m == "#HM,0" || m == "#HM,1") {
    bool enabled = m == "#HM,1";
    if (enabled != hidMusicMode) {
      hidMusicMode = enabled; hidPulses.cancelQueued();
      Preferences pr; pr.begin("motonav", false); pr.putBool("mediahid", enabled); pr.end();
    }
    if (!hidMusicMode) { musicLyrics = false; imgs[12].showW = 0; imgs[12].showH = 0; imgs[12].recvId = -1; }
    musicAck = 0; musicAckUntil = 0; musicDirty = true;
    pendingHidStatus = String("HID,") + (hidMusicMode ? 1 : 0) + "," + (hidMediaReady() ? 1 : 0);
    return;
  }
  // A dedicated command: no navigation state or screen invalidation.
  if (m.startsWith("#BOOT,")) {
    int id = BootAnimation::parse(m.c_str() + 6);
    if (id < 0) return;
    bool saved = true;
    if (id != bootBrand) {
      Preferences pr;
      saved = pr.begin("motonav", false);
      if (saved) {
        saved = pr.putInt("bootbrand", id) == sizeof(int32_t);
        pr.end();
      }
      if (saved) bootBrand = id;
    }
    pendingBootAck = "BOOT," + String(saved ? bootBrand : -1);
    return;
  }
  if (m == "#AMS?") { appleMedia.resend(); return; }
  if (m == "#GB?") { pendingBuildingCapability=true; return; }
  if (m.startsWith("#ZACK,")) {
    if (hidMusicMode) return;
    musicAck = constrain(m.substring(6).toInt(), 0, 5);
    musicAckUntil = millis() + 2500; musicDirty = true; return;
  }
  if (m.startsWith("#Z,")) {
    int have = 0, play = 0, actions = 0;
    int dur = 0, pos = 0;
    int count = sscanf(m.c_str(), "#Z,%d,%d,%d,%d,%d", &have, &play, &actions, &dur, &pos);
    if (count >= 3) {
      if (!hidMusicMode) {
        musicHave = have != 0;
        bool incomingPlaying = (play != 0);
        if (musicPlayLockUntil && (int32_t)(millis() - musicPlayLockUntil) < 0) {
          if (incomingPlaying == musicPlaying) musicPlayLockUntil = 0;
        } else {
          musicPlayLockUntil = 0;
          musicPlaying = incomingPlaying;
        }
        musicActions = actions & 7;
      }
      if (count >= 5) {
        musicDuration = (uint32_t)max(0, dur);
        musicPos = (uint32_t)max(0, pos);
        musicPosAt = millis();
      }
      musicDirty = true;
    }
    return;
  }
  if (m.startsWith("#MV,")) {
    musicVolume = constrain(m.substring(4).toInt(), 0, 100);
    musicDirty = true;
    return;
  }
  if (m.startsWith("#MLK,")) {
    bool incomingLiked = (m.charAt(5) == '1');
    if (musicLikePending) {
      if (incomingLiked == musicLikeTarget) {
        musicLikePending = false;
        musicLikePendingUntil = 0;
        musicLiked = incomingLiked;
        musicDirty = true;
      }
      return;
    }
    if (musicLikeLockUntil && (int32_t)(millis() - musicLikeLockUntil) < 0) {
      if (incomingLiked == musicLiked) {
        musicLikeLockUntil = 0;
      }
    } else {
      musicLikeLockUntil = 0;
      musicLiked = incomingLiked;
      musicDirty = true;
    }
    return;
  }
  if (m.startsWith("#MRP,")) {
    musicRepeatMode = constrain(m.substring(5).toInt(), 0, 2);
    musicDirty = true;
    return;
  }
  if (m.startsWith("#LANG,")) {
    String l = m.substring(6);
    l.toLowerCase();
    isChineseLang = (l == "zh" || l.startsWith("zh"));
    Preferences pr;
    if (pr.begin("motonav", false)) {
      pr.putBool("chinese", isChineseLang);
      pr.end();
    }
    needFlush = true;
    return;
  }
  if (m == "#DEST,CLR") {
    destItemsClear();
    needFlush = true;
    return;
  }
  if (m.startsWith("#DEST,ADD,")) {
    // Format: #DEST,ADD,<type>,<name>,<addr>
    int firstComma = m.indexOf(',', 10);
    if (firstComma > 0) {
      uint8_t type = m.substring(10, firstComma).toInt();
      int secondComma = m.indexOf(',', firstComma + 1);
      String name = (secondComma > 0) ? m.substring(firstComma + 1, secondComma) : m.substring(firstComma + 1);
      String addr = (secondComma > 0) ? m.substring(secondComma + 1) : "";
      destItemAdd(type, name.c_str(), addr.c_str());
      destSaveToNvs();
      needFlush = true;
    }
    return;
  }
  if (m == "P") {
    // 手机发送心跳，说明链路已就绪。若已通过验证，确保向手机确认 U,1（解决手机端订阅较慢错过初始广播的问题）
    if (bleAuthed && txChar && (authNotifies < 10 || millis() - lastAuthNotifyAt > 3000)) {
      authNotifies++;
      lastAuthNotifyAt = millis();
      txChar->setValue((uint8_t *)"U,1", 3);
      txChar->notify();
    }
    return;                                 // 心跳
  }
  if (m == "C") {
    arrivedBannerOn = false;
    alongPoi.active = false;
    alongSearching = false;
    alongSearchRequested = false;
    if (fxOn && !fxWp) {
      // 目的地到达结算进行中：保留结算画面显示，仅重置底层导航后台数据，等待用户手动点击屏幕或按键退出！
      progReset();
      resetNavState();
    } else {
      stopArriveFx();
      progReset();
      resetNavState();
      drawWaiting(WAIT_READY);
    }
    return;
  }

  if (m.startsWith("#v,")) { speedKmh = m.substring(3).toInt(); navDirty = true; return; }
  if (m.startsWith("#M,")) {
    navVehicleMode = (uint8_t)constrain(m.substring(3).toInt(), 0, 3);
    navDirty = true;
    return;
  }
  if (m.startsWith("#a,")) {
    int alt = 0, slp = 0, clm = 0;
    int parsed = sscanf(m.c_str(), "#a,%d,%d,%d", &alt, &slp, &clm);
    if (parsed >= 1) {
      altitudeM = alt;
      if (parsed >= 2) slopePct = slp;
      if (parsed >= 3) climbAccumM = clm;
      altValid = true;
      leanDirty = true;
    }
    return;
  }
  if (m.startsWith("#QA,")) {
    if (!alongSearchRequested && !alongSearching) {
      return; // 用户未主动发起沿途查找，忽略任何被动/重放结果
    }
    alongSearching = false;
    alongSearchRequested = false;
    int c1 = m.indexOf(',');
    int c2 = m.indexOf(',', c1 + 1);
    int c3 = m.indexOf(',', c2 + 1);
    int c4 = m.indexOf(',', c3 + 1);
    if (c1 > 0 && c2 > c1) {
      alongPoi.status = m.substring(c1 + 1, c2).toInt();
      if (c3 > c2 && c4 > c3) {
        String n = m.substring(c2 + 1, c3);
        strncpy(alongPoi.name, n.c_str(), sizeof(alongPoi.name) - 1);
        alongPoi.name[sizeof(alongPoi.name) - 1] = '\0';
        alongPoi.detourM = m.substring(c3 + 1, c4).toInt();
        alongPoi.distM = m.substring(c4 + 1).toInt();
      } else {
        String n = m.substring(c2 + 1);
        strncpy(alongPoi.name, n.c_str(), sizeof(alongPoi.name) - 1);
        alongPoi.name[sizeof(alongPoi.name) - 1] = '\0';
        alongPoi.detourM = 0;
        alongPoi.distM = 0;
      }
      alongPoi.active = true;
      alongPoi.expireAt = millis() + 7500;
      navDirty = true;
      leanDirty = true;
    }
    return;
  }
  if (m.startsWith("#WT")) {
    routeWeatherCount = 0;
    for (int i = 0; i < MAX_WEATHER_POINTS; i++) routeWeatherPts[i].valid = false;
    if (m.length() > 3 && m.charAt(3) == ',') {
      int start = 4;
      while (start < m.length() && routeWeatherCount < MAX_WEATHER_POINTS) {
        int c1 = m.indexOf(',', start);
        if (c1 < 0) break;
        int c2 = m.indexOf(',', c1 + 1);
        int mVal = m.substring(start, c1).toInt();
        int tVal = (c2 < 0) ? m.substring(c1 + 1).toInt() : m.substring(c1 + 1, c2).toInt();
        if (mVal > 0 && tVal > 0) {
          routeWeatherPts[routeWeatherCount].meterOnRoute = mVal;
          routeWeatherPts[routeWeatherCount].type = (uint8_t)tVal;
          routeWeatherPts[routeWeatherCount].valid = true;
          routeWeatherCount++;
        }
        if (c2 < 0) break;
        start = c2 + 1;
      }
    }
    navDirty = true;
    return;
  }
  if (m.startsWith("#TC,")) {
    int id = 0, mins = 0, st = 0;
    if (sscanf(m.c_str(), "#TC,%d,%d,%d", &id, &mins, &st) >= 3) {
      if (id >= 0 && id < MAX_DEST_ITEMS) {
        destItems[id].commuteMin = mins;
        destItems[id].trafficStatus = (uint8_t)st;
        destItems[id].commuteAt = millis();
      }
      navDirty = true;
      if (page == 0 && !inNav) drawWaiting(waitSt);
    }
    return;
  }
  if (m.startsWith("#PKB,")) {
    String sub = m.substring(5);
    if (sub == "0") {
      pkBeaconDisarm();
    } else if (sub == "PING") {
      pkBeaconStartPing();
    } else if (sub.startsWith("1")) {
      int maxMin = 360;
      int comma = sub.indexOf(',');
      if (comma > 0) maxMin = sub.substring(comma + 1).toInt();
      if (maxMin <= 0) maxMin = 360;
      pkBeaconArm(maxMin, true);
    }
    return;
  }
  if (m.startsWith("#RP,")) {
    String sub = m.substring(4);
    if (sub.startsWith("CLR,")) {
      String rest = sub.substring(4);
      int c1 = rest.indexOf(',');
      String dname = (c1 > 0) ? rest.substring(0, c1) : rest;
      int mode = (c1 > 0) ? rest.substring(c1 + 1).toInt() : 0;
      strncpy(rpDestName, dname.c_str(), sizeof(rpDestName) - 1);
      rpDestName[sizeof(rpDestName) - 1] = 0;
      rpMode = mode;
      rpOptCount = 0;
      rpSelected = 0;
      for (int i = 0; i < MAX_ROUTE_PLAN_OPTS; i++) rpOpts[i].ptCount = 0;
      rpErrMsg[0] = 0;
      routePickerErrUntil = 0;
      routePickerOpen = true;
      routePickerLoading = true;
      destSheetOpen = false;
      navStarUntil = 0;
      navDirty = true;
      if (page == 0 && !inNav) drawWaiting(waitSt);
    } else if (sub.startsWith("ADD,")) {
      // #RP,ADD,idx,tag,mins,dist,lights,traffic
      String rest = sub.substring(4);
      int p1 = rest.indexOf(',');
      int p2 = (p1 > 0) ? rest.indexOf(',', p1 + 1) : -1;
      int p3 = (p2 > 0) ? rest.indexOf(',', p2 + 1) : -1;
      int p4 = (p3 > 0) ? rest.indexOf(',', p3 + 1) : -1;
      int p5 = (p4 > 0) ? rest.indexOf(',', p4 + 1) : -1;
      if (p1 > 0 && p2 > p1 && p3 > p2 && p4 > p3 && p5 > p4) {
        int idx = rest.substring(0, p1).toInt();
        if (idx >= 0 && idx < MAX_ROUTE_PLAN_OPTS) {
          String tag = rest.substring(p1 + 1, p2);
          int mins = rest.substring(p2 + 1, p3).toInt();
          String dist = rest.substring(p3 + 1, p4);
          int lights = rest.substring(p4 + 1, p5).toInt();
          int traf = rest.substring(p5 + 1).toInt();
          strncpy(rpOpts[idx].tag, tag.c_str(), sizeof(rpOpts[idx].tag) - 1);
          rpOpts[idx].tag[sizeof(rpOpts[idx].tag) - 1] = 0;
          rpOpts[idx].mins = mins;
          strncpy(rpOpts[idx].dist, dist.c_str(), sizeof(rpOpts[idx].dist) - 1);
          rpOpts[idx].dist[sizeof(rpOpts[idx].dist) - 1] = 0;
          rpOpts[idx].lights = lights;
          rpOpts[idx].trafficStatus = traf;
          if (idx + 1 > rpOptCount) rpOptCount = idx + 1;
        }
      }
    } else if (sub.startsWith("GEO,")) {
      // #RP,GEO,idx,xxyy... (2位十六进制归一化坐标对，最多 MAX_RP_PTS 点)
      String rest = sub.substring(4);
      int p1 = rest.indexOf(',');
      if (p1 > 0) {
        int idx = rest.substring(0, p1).toInt();
        if (idx >= 0 && idx < MAX_ROUTE_PLAN_OPTS) {
          const char *hex = rest.c_str() + p1 + 1;
          int hlen = strlen(hex);
          auto hv = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
          };
          int cnt = 0;
          for (int i = 0; i + 3 < hlen && cnt < MAX_RP_PTS; i += 4) {
            int xh = hv(hex[i]), xl = hv(hex[i + 1]);
            int yh = hv(hex[i + 2]), yl = hv(hex[i + 3]);
            if (xh < 0 || xl < 0 || yh < 0 || yl < 0) break;
            rpOpts[idx].pts[cnt][0] = (uint8_t)((xh << 4) | xl);
            rpOpts[idx].pts[cnt][1] = (uint8_t)((yh << 4) | yl);
            cnt++;
          }
          rpOpts[idx].ptCount = (uint8_t)cnt;
        }
      }
    } else if (sub.startsWith("SHOW")) {
      routePickerLoading = false;
      routePickerOpen = true;
      rpSelected = 0;
      navDirty = true;
      if (page == 0 && !inNav) drawWaiting(waitSt);
    } else if (sub.startsWith("ERR,")) {
      String err = sub.substring(4);
      strncpy(rpErrMsg, err.c_str(), sizeof(rpErrMsg) - 1);
      rpErrMsg[sizeof(rpErrMsg) - 1] = 0;
      routePickerLoading = false;
      routePickerOpen = true;
      routePickerErrUntil = millis() + 3000;
      navDirty = true;
      if (page == 0 && !inNav) drawWaiting(waitSt);
    }
    return;
  }
  if (m.startsWith("#k")) {
    int c1 = m.indexOf(','), c2 = m.indexOf(',', c1 + 1);
    if (c1 > 0 && c2 > c1) {
      hasCam = true;
      camLimit = m.substring(c1 + 1, c2).toInt();
      camDist = m.substring(c2 + 1).toInt();
    } else {
      hasCam = false;
    }
    navDirty = true;
    return;
  }
  if (m.startsWith("#j")) {
    laneN = 0;
    if (m.length() > 3) {
      String s = m.substring(3);
      int n = s.length() / 2;
      if (n > 8) n = 8;
      for (int i = 0; i < n; i++) { laneBg[i] = hexVal(s[2 * i]); laneFr[i] = hexVal(s[2 * i + 1]); }
      laneN = n;
    }
    navDirty = true;
    return;
  }
  if (m.startsWith("#p,")) {                             // v2.0 位置
    int fr = 0, hd = 0, kmh = 0; long xd = 0, yd = 0;
    if (sscanf(m.c_str(), "#p,%d,%ld,%ld,%d,%d", &fr, &xd, &yd, &hd, &kmh) == 5) {
      // v2.6 记下“按旧数据推算的当前位置”和新位置的偏差，画面在 0.4 秒内平滑修正过去
      unsigned long nowMs = millis();
      // v6.7 转弯速度：按 ≥0.3 秒的观察窗口计算（#p 可能很密：模拟导航约 10Hz，朝向取整到 1°，
      // 逐包相减噪声很大且旧门限 fdt>0.3 永远不满足）。窗口没满时保持上次转速，不衰减。
      static unsigned long hdgRefAt = 0; static int hdgRefVal = 0;
      bool rateUpdated = false; float newRate = 0;
      if (fr != posFrame || !posAt || !hdgRefAt) { hdgRefAt = nowMs; hdgRefVal = hd; }
      else {
        float el = (nowMs - hdgRefAt) / 1000.0f;
        if (el >= 0.3f) {
          float dhd = hd - hdgRefVal;
          while (dhd > 180) dhd -= 360;
          while (dhd < -180) dhd += 360;
          if (el < 2.5f && kmh >= 6 && fabsf(dhd) < 120) newRate = constrain(dhd / el, -120.0f, 120.0f);
          rateUpdated = true;                            // 车速太低/隔太久/变化离谱：当没在转（newRate=0）
          hdgRefAt = nowMs; hdgRefVal = hd;
        }
      }
      if (fr == posFrame && posAt) {
        float px, py, ph;
        predictPose(nowMs, 0, px, py, ph);              // v6.7 按旧数据（含转弯）推算的现在位置
        float ex = px - xd / 10.0f, ey = py - yd / 10.0f;
        float rem = corrAt ? fmaxf(0, 1 - (nowMs - corrAt) / 400.0f) : 0;   // 上一次还没修正完的部分
        ex += corrX * rem; ey += corrY * rem;
        if (ex * ex + ey * ey < 60 * 60) { corrX = ex; corrY = ey; corrAt = nowMs; }
        else { corrX = corrY = 0; corrAt = 0; }
      }
#if PERF_LOG
      if (posAt) {                                      // 统计 #p 到达间隔
        uint32_t g = (uint32_t)(nowMs - posAt);
        perf.pCnt++; perf.pGapSumMs += g; if (g > perf.pGapMaxMs) perf.pGapMaxMs = g;
      }
#endif
      posFrame = fr; posX = xd / 10.0f; posY = yd / 10.0f; posHdg = hd; posKmh = kmh; posAt = nowMs;
      if (rateUpdated) hdgRate = hdgRate * 0.3f + newRate * 0.7f;   // v6.7 稍微平滑一下，GPS 朝向偶尔抖一下不至于乱转
      if (inNav) navDirty = true;
    }
    return;
  }
  if (m.startsWith("#q,")) {                             // v2.3 屏幕数据线速度：保存并重启
    int q = m.substring(3).toInt();
    if ((q == 40 || q == 60 || q == 80) && q != qspiMHz) {
      Preferences pr;
      pr.begin("motonav", false);
      pr.putInt("qspi", q);
      pr.end();
      delay(100);
      ESP.restart();
    }
    return;
  }
  if (m.startsWith("#f,")) {                             // v2.6 快速刷屏开关：保存并重启
    bool on = m.substring(3).toInt() != 0;
    if (on != fastFlushOn) {
      Preferences pr;
      pr.begin("motonav", false);
      pr.putBool("fastf", on);
      pr.end();
      delay(100);
      ESP.restart();
    }
    return;
  }
  if (m.startsWith("#t,")) {                             // v2.9 地图配色主题
    int t = m.substring(3).toInt();
    if (t >= 0 && t < THEME_N) {
      // App 8.3.23 adds a third field: each style now owns its map data.
      // Old Android/iOS #t,t commands keep their legacy recoloring behavior.
      if (t != themeIdx && m.indexOf(',',3)>=0) {
        rasterValid=false; rasterBackValid=false; mapValid=false;
        for(int kind : {1,3}) {
          Bulk &b=bulks[kind];b.id=-1;b.total=0;b.got=0;b.done=false;
          memset(b.mask,0,sizeof(b.mask));
        }
      }
      themeIdx = t; navDirty = true;
      mapOn = (t != ST_ARROW);   // 箭头指引：只显示大箭头，其余风格显示小地图
      if (t == ST_MARAUDER) {
        MarauderMap::resetFootprints();
        MarauderMap::onEnterTheme(millis());
        MarauderMap::triggerRouteReveal(millis());
      }
      if (page == 1) settingsDirty = true;
      if (page == 0 && !inNav) drawWaiting(waitSt);
      Preferences pr;
      if (pr.begin("motonav", false)) {
        pr.putInt("maptheme", themeIdx);
        pr.end();
      }
    }   // v7.8.11 0~11
    return;
  }
  if (m.startsWith("#Q,")) { curveOn = m.substring(3).toInt() != 0; navDirty = true; return; }   // v6.2 弯道上色
  if (m.startsWith("#R,") || m.startsWith("#D")) {
    // iOS sends #R,nearestQuarter,exactDegrees; Android sends #R then #Ddegrees.
    // Preserve legacy #R,quarter while applying the exact angle when supplied.
    int d;
    if (ScreenRotationCommand::parse(m.c_str(), d) && d != screenDeg) {
      setScreenDeg(d, true);
      if (inNav) navDirty = true;
      renderPage(page);
      needFlush = true;
    }
    return;
  }
  if (m.startsWith("#L")) {                              // v6.7 预判提前量："#L300"
    leadMs = constrain(m.substring(2).toInt(), 0, 800);
    return;
  }
  if (m == "#UNPAIR") {                                  // v6.5 忘掉配对过的手机；v6.6 只忘“别的”手机，正在用的这台保留
#if defined(CONFIG_NIMBLE_ENABLED)
    ble_addr_t keep;
    bool haveKeep = false;
    ble_gap_conn_desc d;
    if (bleConnHandle != 0xFFFF && ble_gap_conn_find(bleConnHandle, &d) == 0) { keep = d.peer_id_addr; haveKeep = true; }
    ble_addr_t peers[8];
    int n = 0;
    if (ble_store_util_bonded_peers(peers, &n, 8) == 0) {
      for (int i = 0; i < n; i++) {
        if (haveKeep && ble_addr_cmp(&peers[i], &keep) == 0) continue;
        ble_gap_unpair(&peers[i]);
      }
    }
#endif
    return;
  }
  if (m.startsWith("#e")) {                              // v3.1 行程信息：剩余米,到达时间HHMM,红绿灯数[,总米数]
    int rm = 0, eta = 0, lt = 0, tot = 0;
    int n = sscanf(m.c_str(), "#e,%d,%d,%d,%d", &rm, &eta, &lt, &tot);
    if (n >= 3) {
      unsigned long nowMs = millis();
      tripRemainM = rm; tripEta = eta; tripLights = lt; tripOn = true;
      if (n >= 4 && tot > 0) {
        // App 提供了精确路线总长度，进度完全按高德真实路线推进，零漂移
        progDone = (tot > rm) ? (tot - rm) : 0;
        progLastRm = rm; progLastAt = nowMs;
        tripProgress.sample((float)progDone / (float)tot, nowMs);
      } else {
        // 兼容未提供总长度的旧版本
        if (progLastRm >= 0) {
          long d = (long)progLastRm - rm;
          long cap = 200 + (long)((nowMs - progLastAt) / 1000) * 60;     // 最快按 60 米/秒算
          if (d > 0 && d <= cap) progDone += d;
        }
        progLastRm = rm; progLastAt = nowMs;
        long total = progDone + tripRemainM;
        if (total > 0) tripProgress.sample(progDone / (float)total, nowMs);
      }
    }
    else tripOn = false;
    navDirty = true;
    return;
  }
  if (m.startsWith("#c")) {                              // v3.5 小地图上的电子眼位置；只有 #c 表示清空
    int oldN = mapCamN;
    int32_t oldX[MCAM_MAX], oldY[MCAM_MAX]; int oldT[MCAM_MAX]; int8_t oldP[MCAM_MAX], oldK[MCAM_MAX]; float oldH[MCAM_MAX], oldA[MCAM_MAX];
    for (int k = 0; k < oldN; k++) { oldX[k] = mapCamX[k]; oldY[k] = mapCamY[k]; oldT[k] = mapCamTyp[k]; oldP[k] = mapCamPref[k]; oldH[k] = mapCamLockH[k]; oldA[k] = mapCamPrefA[k]; oldK[k] = mapCamPrefK[k]; }
    mapCamN = 0;
    const char *q = m.c_str() + 2;
    if (*q == ',') {
      char *e;
      mapCamFrame = strtol(q + 1, &e, 10); q = e;
      while (*q == ',' && mapCamN < MCAM_MAX) {
        long v[4]; bool ok = true;
        for (int k = 0; k < 4; k++) {
          if (*q != ',') { ok = false; break; }
          v[k] = strtol(q + 1, &e, 10); q = e;
        }
        if (!ok) break;
        mapCamX[mapCamN] = v[0]; mapCamY[mapCamN] = v[1]; mapCamSpd[mapCamN] = v[2]; mapCamTyp[mapCamN] = v[3];
        // v3.8 同一个电子眼（坐标一样）沿用上次的图标位置和锁定朝向（v4.0）
        int8_t pref = -1;
        float lockH = 0, prefA = 0; int8_t prefK = 0;
        for (int k = 0; k < oldN; k++)
          if (oldX[k] == v[0] && oldY[k] == v[1] && oldT[k] == v[3]) { pref = oldP[k]; lockH = oldH[k]; prefA = oldA[k]; prefK = oldK[k]; break; }
        mapCamPref[mapCamN] = pref; mapCamLockH[mapCamN] = lockH; mapCamPrefA[mapCamN] = prefA; mapCamPrefK[mapCamN] = prefK;
        mapCamN++;
      }
    }
    navDirty = true;
    return;
  }
  if (m.startsWith("#g")) {                              // v3.1 前方红绿灯距离；只有 #g 表示隐藏
    int d = -1;
    lightDist = (sscanf(m.c_str(), "#g,%d", &d) == 1) ? d : -1;
    navDirty = true;
    return;
  }
  if (m.startsWith("#TLA,")) {
    const int previous = trafficLightFrame.key;
    const bool accepted = trafficLightFrame.receive(m.c_str(), millis());
    if (!accepted || !trafficLightFrame.valid(millis()) || previous != trafficLightFrame.key) trafficLightLab.clear();
    return;
  }
  if (m == "#TLP,1") {
    trafficLightPreviewUntil = millis() + 5000;
    Serial.println("TL LAYOUT PREVIEW placeholders-only duration=5000");
    return;
  }
  if (m.startsWith("#TL,") || m.startsWith("#TLS,")) {
    Serial.printf("TL WIRE at=%lu %s\n", millis(), m.c_str());
    bool accepted = trafficLightLab.receive(m.c_str(), millis());
    Serial.printf("TL JUNCTION RX accepted=%d source=%d count=%u left=%d straight=%d right=%d other=%d\n",
      accepted, trafficLightLab.source, trafficLightLab.count(millis()), trafficLightLab.phases[0].valid(millis()),
      trafficLightLab.phases[1].valid(millis()), trafficLightLab.phases[2].valid(millis()), trafficLightLab.phases[3].valid(millis()));
    return;
  }
  if (m.startsWith("#ZCOV,")) {
    if (m.charAt(6) == '0') {
      coverValid = false;
      coverW = 0; coverH = 0;
      coverBgDirty = true;
      musicDirty = true;
    }
    return;
  }
  if (m.startsWith("#X,")) {
    bool on = m.charAt(3) == '1';
    setCrossActive(on);
    navDirty = true;
    return;
  }
  if (m.startsWith("#n,")) { nightOn = m.substring(3).toInt() != 0; navDirty = true; return; }   // v3.0 夜间配色
  if (m == "#o") { ghostN = 0; navDirty = true; return; }   // v4.4 不显示原路线
  if (m == "#WXRESET" || m.startsWith("#WX,") || m.startsWith("#W,")) { return; }   // v5.3 天气
  if (m.startsWith("#BAT,")) {
    // #BAT,<phoneBatPct>,<charging>,<sig1>,<sig2>
    const char *p = m.c_str() + 5;
    phoneBatPct = (int8_t)atoi(p);
    const char *p2 = strchr(p, ',');
    if (p2) {
      phoneBatChg = (atoi(p2 + 1) != 0);
      const char *p3 = strchr(p2 + 1, ',');
      if (p3) {
        phoneSig1 = (int8_t)atoi(p3 + 1);
        const char *p4 = strchr(p3 + 1, ',');
        if (p4) phoneSig2 = (int8_t)atoi(p4 + 1);
        else phoneSig2 = -1;
      }
    }
    if (page == 1 && !inNav && !sliding) drawSettingsPage();
    else if (page == 0 && !inNav && !sliding) drawWaiting(waitSt);
    return;
  }
  if (m.startsWith("#TIME,")) {
    const char *p = m.c_str() + 6;
    time_t ep = (time_t)strtoul(p, NULL, 10);
    long offsetSec = 28800; // 默认东八区 +8小时 (中国当地时间)
    const char *comma = strchr(p, ',');
    if (comma) {
      offsetSec = strtol(comma + 1, NULL, 10);
      applyTimezone(offsetSec);
      Preferences pr;
      if (pr.begin("motonav", false)) {
        pr.putLong("tz_offset", offsetSec);
        pr.end();
      }
    } else {
      applyTimezone(28800);
    }

    if (ep <= 1700000000) {
      const char* dt = strchr(p, '-');
      if (dt) {
        int y = 0, mon = 0, d = 0, h = 0, min = 0, s = 0;
        if (sscanf(p, "%d-%d-%d %d:%d:%d", &y, &mon, &d, &h, &min, &s) >= 3) {
          struct tm t = {0};
          t.tm_year = y - 1900;
          t.tm_mon = mon - 1;
          t.tm_mday = d;
          t.tm_hour = h;
          t.tm_min = min;
          t.tm_sec = s;
          ep = RtcRX8130::timegmUtc(&t) - offsetSec;
        }
      }
    }
    if (ep > 1700000000) {
      struct timeval tv = { .tv_sec = ep, .tv_usec = 0 };
      settimeofday(&tv, NULL);
      RtcRX8130::syncFromSystemTime();
      if (page == 0 && !inNav) {
        drawWaiting(waitSt);
      }
    }
    return;
  }
  if (m.startsWith("#i,")) {                             // v5.1 来电："#i,1,号码" / "#i,0"
    bool on = m.charAt(3) == '1';
    if (on) {
      if (!callOn) { callAt = millis(); callAnswerSent = false; touchHoldAt = millis(); touchHold = 0; }
      callSeenAt = millis();
      int c2 = m.indexOf(',', 4);
      callNum = c2 > 0 ? m.substring(c2 + 1) : "";
      if (callNum.length() > 16) callNum = callNum.substring(0, 16);
    }
    callOn = on;
    if (!on) navDirty = true;
    return;
  }
  if (m.startsWith("#y,")) {                             // v5.0 重新规划中
    rerouteAt = m.substring(3).toInt() ? max(1UL, millis()) : 0;
    if (rerouteAt) fasterAt = 0;
    navDirty = true; return;
  }
  if (m.startsWith("#h")) {                              // v5.0 更快路线：省几分钟；只有 #h 表示收起
    if (m.length() > 3) { fasterMin = m.substring(3).toInt(); fasterAt = max(1UL, millis()); } else fasterAt = 0;
    navDirty = true; return;
  }
  if (m.startsWith("#x,")) { gpsWeak = m.substring(3).toInt() != 0; navDirty = true; return; }   // v5.0 GPS 信号弱
  if (m.startsWith("#u")) {                              // v5.0 路况：起,止,状态,...；只有 #u 表示清空
    trafN = 0;
    const char *q = m.c_str() + 2;
    while (*q == ',' && trafN < TRAF_MAX) {
      char *e; long a = strtol(q + 1, &e, 10); q = e; if (*q != ',') break;
      long b = strtol(q + 1, &e, 10); q = e; if (*q != ',') break;
      long st = strtol(q + 1, &e, 10); q = e;
      trafA[trafN] = a; trafB[trafN] = b; trafS[trafN] = (uint8_t)st; trafN++;
    }
    navDirty = true; return;
  }
  if (m.startsWith("#w,")) { cleanOn = m.substring(3).toInt() != 0; navDirty = true; return; }   // v4.9 清爽模式
  if (m.startsWith("#z,")) {                             // v4.8 巡航模式开关
    cruiseOn = m.substring(3).toInt() != 0;
    if (cruiseOn) { inNav = true; navDir = "S"; navDist = 0; ringActive = false; tripOn = false; laneN = 0; }
    navDirty = true;
    return;
  }
  if (m.startsWith("#r,")) {                             // v3.0 走过的路线：1 变灰，2 擦除
    int r = m.substring(3).toInt();
    if (r == 1 || r == 2) { trailMode = r; navDirty = true; }
    return;
  }
  if (m.startsWith("#m,")) { mapOn = m.substring(3).toInt() != 0; navDirty = true; if (mapOn && bleConnected && pendingEvt.length() == 0) pendingEvt = "T,ZOOM," + String((int)lroundf(userMapScale * 100.0f)); return; }
  if (m.startsWith("#b,")) {
    int b = constrain(m.substring(3).toInt(), 5, 255);
    if (flushDone) {                                    // v2.2 刷屏任务在用总线时先等它推完
      xSemaphoreTake(flushDone, portMAX_DELAY);
      panel->setBrightness(b);
      xSemaphoreGive(flushDone);
    } else {
      panel->setBrightness(b);
    }
    syncBrightnessFromPhone(b);
    return;
  }

  if (m.startsWith("#O")) {                              // v7.1 行程统计 "#O米/分钟/最高车速"
    long a = -1; int b = -1, c = -1;
    if (sscanf(m.c_str() + 2, "%ld/%d/%d", &a, &b, &c) >= 2) { tripM = a; tripMin = b; tripMaxKmh = c; tripAt = millis(); }
    return;
  }
  if (m == "#M1" || m == "#M0") { progOn = m[2] == '1'; navDirty = true; return; }   // v7.3 路程进度开关
  if (m == "#J") { if (page == 0) startArriveFx(true); return; }   // v7.1 到达途经点
  if (m.startsWith("#")) return;                        // v6.7 不认识的 "#..." 指令：忽略（别当成导航方向）
  int comma = m.indexOf(',');                           // 导航：方向,距离
  if (comma > 0) {
    String prevDir = navDir;
    navDir = m.substring(0, comma);
    // 导航中 → 到达：不再使用遮挡地图的全屏黑色动画，改为顶部提示卡片，保持地图运转并支持缩放
    if (navDir == "A" && prevDir.length() && prevDir != "A") {
      if (page != 0) page = 0;
      arrivedBannerOn = true;
      arrivedBannerAt = millis();
    }
    if (prevDir == "A" && navDir != "A") progReset();       // v7.3 到达后又开始新的导航：进度从头算
    else if (navDir != "A" && fxOn) {
      // 途经点提示(fxWp)在收到新方向时可结束；目的地结算(!fxWp)绝不被普通方向数据冲刷，只等待用户点击或按键退出
      if (fxWp) stopArriveFx();
    }
    int comma2 = m.indexOf(',', comma + 1);
    if (comma2 > 0) {
      navDist = m.substring(comma + 1, comma2).toInt();
      navAngle = m.substring(comma2 + 1).toFloat();
    } else {
      navDist = m.substring(comma + 1).toInt();
      navAngle = NAN;
    }
    bool wasNav = inNav;
    inNav = true;
    if (!wasNav) mapZoomBtnUntil = millis() + 10000;
    if (navDir != "A") idlePowerOffReset(&idlePowerOffTimer, millis());
    updateRingTarget();
    navDirty = true;
  }
}

void handleMessage(const uint8_t *d, int n) {
  lastRxMs = millis();
  if (!bleAuthed) {
    bleAuthed = true;
    bleAuthAt = millis();
    authNotifies = 0;
  }
  if (staleShown) { staleShown = false; navDirty = true; }   // 收到任何消息，清掉数据中断提示
  if (d[0] == 'B') { handleBitmap(d, n); return; }
  if (d[0] == 'M') { handleBulk(d, n); return; }     // v2.0 地图块 / 路线
  char buf[512];                                      // v4.8 64 → 512：电子眼列表长了会被截断
  int len = n < 511 ? n : 511;
  memcpy(buf, d, len);
  buf[len] = 0;
  String m = String(buf);
  m.trim();
#if DEBUG_SERIAL
  Serial.println("recv: " + m);
#endif
  handleText(m);
}

