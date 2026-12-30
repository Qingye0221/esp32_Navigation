<p align="center">
  <img src="assets/logo.png" width="128" height="128" alt="esp32Nav Logo" style="border-radius: 28px; box-shadow: 0 8px 24px rgba(0,0,0,0.35);" />
</p>

<h1 align="center">esp32Nav</h1>

<p align="center">
  <b>全场景 ESP32 随行智能导航与互联副屏系统</b><br>
  <i>Modern, Minimal & Connected Riding Companion</i>
</p>

<p align="center">
  <b><a href="README.md">简体中文</a></b> | <b><a href="README_EN.md">English</a></b>
</p>

[![Platform](https://img.shields.io/badge/Platform-ESP32--S3-orange.svg)](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/)
[![License](https://img.shields.io/badge/License-AGPL%20v3-blue.svg)](LICENSE.md)
[![Screen](https://img.shields.io/badge/Display-466%C3%97466%20AMOLED%20Round-purple.svg)](https://m5stack.com/)

**esp32_Navigation** 是一个面向 **步行、自行车/骑行、摩托车、小汽车驾车通勤** 等全场景出行人群的便携式 ESP32 随行智能导航与互联副屏开源系统。

本项目脱离原 MotoNav 的单一摩托车叙事与像素风设计，全面转向**现代化、简洁实用、高质感**的现代交互风格（深度对齐现代音乐播放器、iOS 系统级毛玻璃与平滑抗锯齿矢量渲染引擎），旨在打造一个跨场景、通用、优雅的随行智能信息中心。

> **独立维护说明**：鉴于上游原项目已停止更新，本项目已在 GitHub 建立全新独立仓库 `esp32_Navigation` 进行独立演进与长期维护。  
> **多端与硬件对齐**：本项目固件以 **M5Stack Stopwatch**（1.75 英寸 466×466 AMOLED 圆屏）为首发主力硬件，同时向**微雪（Waveshare 1.75）圆屏固件**及 **iOS 端 App** 完成了代码与逻辑级的架构对齐。  
> ⚠️ **测试声明**：因维护者**缺乏微雪实机硬件与 iOS 编译/真机调试环境**，目前微雪 1.75 固件及 iOS 端 App 未进行实机路测，欢迎广大社区开发者参与测试与贡献 PR！

---

## 核心特性与设计革新

### 1. 全场景通用出行与双地图引擎
- **双地图引擎适配（国内+出海国际化）**：
  - **高德地图（AMap）**：国内首选，深度支持复杂车道线、电子眼限速与拥堵路况；
  - **OpenStreetMap / Mapbox**：基于全球开源 WGS-84 标准坐标，出海及海外出行无障碍，免商业 Key 限制；
- **多出行方式自由切换**：支持小汽车驾车通勤（多路线智能避堵/高速切换）、自行车/骑行直达、步行导航，以及摩托车专属算路与高德路线分享导入；
- **电子路牌与巡航模式**：无需设置目的地也可一键开启巡航，小地图实时随动、超速提醒、电子眼及安全路段提示；
- **全自动行程轨迹记录**：真实出行自动静默记录 GPS 轨迹并保存在手机本地，支持随时回放与导出标准 GPX 文件。

### 2. 现代简洁实用 UI 体系
- **平滑抗锯齿矢量渲染**：采用平滑矢量引擎与现代无衬线排版；
- **暗黑微光与现代卡片质感**：背景采用深邃曜石黑搭配程序化矢量道路网络，辅以 16~24dp 优雅圆角胶囊（Capsule）、磨砂玻璃质感底座与精细柔和边界；
- **手机 App 现代风格对齐**：Android 端与 iOS 端全新重塑为现代深色卡片布局与原生毛玻璃视觉，科技深空蓝与红宝石心形配色，与圆屏端高度统一。

### 3. 精致圆屏交互与功能矩阵
- **待机主页（Waiting Dashboard）**：
  - 微光矢量地图背景与大号平滑抗锯齿数字时钟/日期；
  - 常用地点抽屉（★）：轻触一键展开手机同步的常用收藏地与历史目的地，免掏手机即刻算路启程。
- **现代音乐播放器（Music Player）**：
  - 滑动封面飞出切歌与黑胶底托动效；
  - 轻触封面中心播放/暂停（内置 140ms 触控滤波防抖）；
  - 连续快速双击封面或轻触底座，点亮红宝石心形 Like 收藏（双向实时状态同步）；
  - iPhone 风格中央毛玻璃音量调节 HUD（侧边滑动调音，屏幕中央呈现精致半透明胶囊卡片、矢量喇叭与动态声波，1.5 秒自动淡出）。
- **车身姿态与 G-Meter 仪表**：
  - 适配板载 BMI270 姿态传感器，全矢量实时显示倾角与加减速/转向 G 矢量轨迹球；
  - 车规级奢华柔和配色（薄荷青绿安全区 / 落日暖金预警区 / 珊瑚红极限区），支持长按零点校准与双击重置极值。
- **独立圆屏专属设置（Settings Page）**：
  - 左滑即达，无需手机即可轻触调节屏幕亮度（25%/50%/75%/100%）、地图风格（VICE/DARK/CLEAN/RADAR）、屏幕旋转方向（0°/90°/180°/270°）及待机休眠策略。
- **伴侣模式与智能电源管理**：
  - 移植 KK 动态程序化表情角色，支持触控抚摸与震动反馈；
  - 硬件级真关机：无 BLE 连接满 2 分钟自动调用 M5PM1 芯片彻底断电关机，彻底杜绝离线待机跑电。

---

## 快速上手与固件获取

### 1. 固件烧录（推荐 M5Burner）
- **推荐方式**：本项目固件已发布至 **[M5Burner](https://burner.m5stack.com)**，在 M5Burner 中搜索 `esp32_Navigation` 或 `Stopwatch` 即可一键下载并烧录到 M5Stopwatch。
- **开发者源码编译**：本项目固件使用 PlatformIO 开发，环境为 ESP32-S3：
  ```bash
  pio run -e stopwatch -t upload
  ```

### 2. 手机端配套 App 说明

圆屏设备通过 BLE 低功耗蓝牙与手机 App 互联，由手机完成高德导航算路、媒体信息抓取并低延迟推流至圆屏。

#### 安卓端（Android）全场景 App

##### 🌟 方式一：极速免编译打包（小白用户强烈推荐，零环境、2秒出包）
无需下载几百兆编译环境，无需安装 Android Studio 或配置 SDK：
1. **下载小白发布包**：前往 [Releases 页面](https://github.com/nongxl/esp32_Navigation/releases) 下载 `esp32_Navigation-QuickPack-Windows.zip` 并解压；
2. **一键生成专属包**：双击运行解压目录下的 **`一键生成专属安装包.bat`**；
3. **极速完成**：工具将在 **2 秒钟** 内自动生成当前电脑专属的 `esp32_Navigation-personal.apk` 及 `高德Key申请信息.txt`；
4. **获取免费 Key**：按照文本指引前往[高德开放平台](https://console.amap.com/)粘贴包名与 SHA1 获取免费 Android Key，安装 App 后填入即可开箱使用！
5. **升级平滑**：后续升级新版本只需解压新包覆盖运行即可，签名密钥自动复用，**无需重新申请高德 Key**。

##### 🛠️ 方式二：全源码本地打包（面向开发者，包含最新未经测试的功能，可能有较多bug）
1. 双击根目录的 `一键打包-普通版.bat`（或在 PowerShell 中运行 `.\Build-Personal.ps1`）；
2. 脚本自动检测环境并完成 Gradle 编译，产物位于 `output/` 目录；
3. 开发者可运行 `导出小白极速发布包.bat` 一键生成供发布给小白用户的免编译分发包。

#### 苹果端（iOS）—— 开源共建中
- **现状说明**：iOS 端已完成现代深色卡片 UI、SwiftUI 全场景路线规划及多出行模式支持；
- **已知限制（专辑封面）**：受 iOS 系统权限与蓝牙 AMS 协议限制，第三方 App 无法直接读取网易云音乐、QQ 音乐等第三方播放器的专辑封面（系统 `MPMusicPlayerController` 仅支持 Apple Music / 系统音乐库，AMS 本身不传图片）；且当前仓库 iOS 代码尚未实现 `type: 6` 专辑封面推流与在线封面兜底拉取。后续适配可参考 Android 端的 `CoverFeeder.kt` / `CoverPacket.java` 与 iOS 端 `LyricsBridge.swift` 的在线匹配思路补充实现。
- **开源共建**：由于项目维护者缺乏日常 iOS 真机调试资源，iOS 端未做编译路测，非常欢迎熟悉 Swift / iOS 开发的社区朋友提交 PR 共同完善！

---

## 固件与 App 版本兼容对应表

为确保圆屏硬件与手机端各项功能（如硬件级防撕裂、平滑缩放、低延迟蓝牙推流）最佳匹配，请参考下表对应使用：

| 固件版本 (Firmware) | 适配硬件平台 | 配套 Android 标准版 (Standard) | 苹果 iOS 端 | 核心特性与兼容说明 |
| :--- | :--- | :--- | :--- | :--- |
| **v0.2** <br>*(最新稳定推荐)* | • M5Stack Stopwatch<br>• Waveshare 1.75 | **v8.3.26-ui.1**<br>(versionCode: 131) 及以上 | `v1.0-preview`<br>*(共建中)* | • **硬件 TE 垂直同步防撕裂**：彻底解决高速平移/旋转画面撕裂<br>• **渲染提速**：`-O3` 级底层编译调优与动态双缓冲优先级反转修复<br>• **缩放优化**：最小缩放锁定 0.2x 防白边，方形白色按键 + 10s 自动隐藏 + 贴合弧度倍率圆点<br>• **BLE 版本握手与持久化检测**：手机 App 自动探测固件版本 |
| **v0.1 / 历史版本** | 原版 MotoNav 硬件 / 历史测试包 | `v7.x` ~ `v8.3.25` 早期版本 | — | 基础导航推流。在配合新版 App 时会自动提示升级固件，旧固件缺少 TE 防撕裂与新版缩放交互。 |

### 💡 持久化固件版本检测与提示机制
1. **固件握手自报**：当圆屏与手机建立 BLE 连接并完成配对时，固件会主动通过数据通道向手机推送 `VER,<board>,<version>` 协议帧（例如 `VER,stopwatch,v0.2`）。
2. **App 智能校验与提醒**：
   - 手机 App 在连接成功后会自动识别固件版本；
   - 若检测到圆屏运行旧版固件，App 首页顶栏与圆屏连接卡片将以**琥珀色（Amber）**醒目提示：`“圆屏固件较旧(vx.x)，建议升级至 v0.2 获取防撕裂与新版缩放”`；
   - 当固件与 App 版本完全匹配时，卡片将显示圆屏型号与当前固件版本号（如 `（固件 v0.2）`）。
3. **长期可维护**：该握手协议已固化在底层通信规范中，后续固件迭代仅需递增版本号常量，无需更改底层协议。

---

## 实体双按键操作说明（以 M5Stopwatch 为例）

| 按键动作 | 主界面下行为 | 其他页面 / 导航中行为 |
| :--- | :--- | :--- |
| **短按左键 (KEY A)** | 向左滑入音乐播放页 | 快速返回主界面 |
| **短按右键 (KEY B)** | 向右滑入圆屏设置页 | 快速返回主界面 |
| **长按左键 (KEY A，≥500ms)** | 全局上一曲（带震动反馈） | 全局上一曲（带震动反馈） |
| **长按右键 (KEY B，≥500ms)** | 全局下一曲（带震动反馈） | 全局下一曲（带震动反馈） |
| **双键同时长按 (A + B，≥800ms)** | 切换【主导航】与【倾角/G值仪表】 | 伴侣模式下快速退出 |

---

## 车上安装方案推荐

M5Stack Stopwatch 机身自带强力磁吸底座，拆装非常便捷，以下是经过实车验证的两种主流安装方案：

### 1. 摩托车 / 自行车车把安装（感谢 [@Qingye0221](https://github.com/Qingye0221) 提供方案与实拍图）
- **推荐配件**：通用**佳明（Garmin）快拆硅胶表带底座 + 磁吸转接片**，配合 Stopwatch 机身自带的磁吸直接吸附固定，拆装一秒搞定，不伤车把。
- **防摔兜底建议**：骑行路况颠簸复杂，**强烈建议给圆屏再加一根手绳 / 防丢挂绳系在车把上兜底**，确保极端颠簸下也万无一失。

### 2. 汽车中控 / 仪表台安装
- **推荐配件**：使用普通**车载磁吸支架**或直接在仪表台合适位置粘贴**引磁铁片**，配合 Stopwatch 自带磁吸即可稳固吸附在视线余光处，随手取放充电也很方便。

<p align="center">
  <table>
    <tr>
      <td align="center" valign="top">
        <img src="assets/mount_garmin_strap.jpg" height="220" alt="磁吸佳明快拆表带配件" /><br/>
        <b>佳明表带底座 + 磁吸转接片</b>
      </td>
      <td align="center" valign="top">
        <img src="assets/mount_moto.jpg" height="220" alt="摩托车车把实装效果" /><br/>
        <b>摩托车实装效果（图源：Qingye0221）</b>
      </td>
      <td align="center" valign="top">
        <img src="assets/mount_car.jpg" height="220" alt="汽车仪表台实装效果" /><br/>
        <b>汽车磁吸实装效果</b>
      </td>
    </tr>
  </table>
</p>

---

## 远期规划与社区共建（技术方案归档）

- **高德猎鹰互联套件（车队组队骑行雷达 / 云端足迹热力图与年度骑行报告 / 电子围栏防盗分层方案）**：
  - 由于该套件需要额外申请高德开放平台「Web 服务 Key（猎鹰轨迹服务）」并依赖多人、多设备实车联调测试，当前版本**暂缓实现**，项目近期将优先聚焦现有导航流畅度、渲染性能与核心交互体验的打磨。
  - 完整的技术架构与端云/BLE/圆屏实现蓝图已归档至 **[docs/DESIGN-AMAP-TRACK-SUITE.md](docs/DESIGN-AMAP-TRACK-SUITE.md)**，欢迎有兴趣且具备多机测试条件的社区开发者查阅、讨论并提交 PR 共建实现！

---

## 交通安全与免责声明

1. **安全第一**：无论在骑行、步行还是驾车行驶过程中，请勿长时间注视或手动操作圆屏及手机，路线设定与查阅务必在安全停稳后进行；
2. **现场为准**：任何程序展示的道路、转弯箭头、限速与车道提示均不能替代现场实际交通标志、标线与交警指挥，请严格遵守交通法规；
3. **开源非商业**：本项目遵循开源协议免费提供，使用者已知悉并自愿承担出行使用过程中的一切软硬件与交通安全风险。

---

## 赞赏与支持（请作者吃顿肯德基 🍗）

本项目坚持**免费开源、持续打磨**，从固件底层渲染优化到手机端多版本适配均由作者利用业余时间独立维护。

如果 `esp32Nav` 在你的日常通勤或骑行旅途中帮到了你，并且希望支持项目继续保持开源与积极演进，欢迎扫一扫下方二维码请我吃顿肯德基（金额随意，心意无价）！你的每一份鼓励都是持续迭代的最大动力 ❤️

<p align="center">
  <table>
    <tr>
      <td align="center">
        <img src="assets/donate_wechat.png" width="220" alt="微信赞赏码" /><br/>
        <b>微信支付 (WeChat Pay)</b>
      </td>
      <td align="center">
        <img src="assets/donate_alipay.jpg" width="220" alt="支付宝赞赏码" /><br/>
        <b>支付宝 (Alipay)</b>
      </td>
    </tr>
  </table>
</p>

---

## 鸣谢与开源许可证合规说明

### 核心项目与第三方依赖致谢
- **[zyn950929/MotoNav](https://github.com/zyn950929/MotoNav)**：奠定了原项目的骑行导航基础；
- **[Trentct/m5stack-stopwatch-avatar](https://github.com/Trentct/m5stack-stopwatch-avatar)**：提供了出色的 KK 60fps 动态表情引擎；
- **[icochi/The-Marauders-Map](https://github.com/icochi/The-Marauders-Map)**：为「活点地图」导航主题提供了羊皮纸纹理、4 帧踩踏脚印与云雾浮现动画设计参考及素材（MIT 许可）；
- **[M5Stack](https://m5stack.com/)**：提供了 M5Stopwatch 硬件及驱动生态支持；
- **[vanddccd](https://github.com/vanddccd)**：为 Stopwatch 贡献了硬件级真关机电源管理优化；
- **[Qingye0221](https://github.com/Qingye0221)**：热情参与实车道路路测，针对转弯响应、缩放手势与视觉交互提出了宝贵实测建议。

### 开源许可证合规
1. **本项目自研代码与文档**：本仓库中权利人自研的导航逻辑、通讯协议、现代 UI、自动化打包脚本遵循根目录 [LICENSE.md](LICENSE.md)，仅供个人非商业学习交流使用；
2. **角色表情引擎组件**：固件中的 `AvatarEngine.h` 与 `AvatarEngine.cpp` 源自开源项目，遵循 **[GNU Affero General Public License v3.0 (AGPL-3.0-or-later)](licenses/LICENSE-AGPL-3.0.txt)** 许可；
3. **其他第三方库**：项目引用的 Arduino GFX、SensorLib 等分别遵循其原作者的开源许可证协议（详见 `licenses/` 目录）。
