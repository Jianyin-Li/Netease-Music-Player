# Simple NE Music — 架构方向（草案）

> 原项目名 Netease Music Player，现统一为 **Simple NE Music**（包名 `simple-ne-music` / `simple-ne-music-gtk`，二进制与 App ID 同步）。

> 状态：设计草案，未开始编码
> 日期：2026-12-12
> 文档分工：`dev-docs/` 放开发文档（本目录），`docs/` 放面向用户/发布的项目文档。本文件属于前者，可以随意改动、推翻、重写。

---

## 1. 结论先行

采用 **Qt 主版 + GTK 辅版 + 共享 Core + libmpv 播放后端 + FTXUI 后台工具** 的形态：

| 部分 | 定位 | 技术栈 | 目标 |
| --- | --- | --- | --- |
| app-qt | 主力，全功能 | Qt Widgets / Qt Quick | 跨平台一致，优先完成 |
| app-gtk | GNOME 系覆盖 | GTK4 + libadwaita（C API） | 视觉与交互贴合 GNOME HIG，核心链路可用 |
| Core | 与 GUI 框架无关 | C++ / QCloudMusicApi / libmpv | 唯一业务实现，被三个前端共享 |
| tool-tui | 后台/诊断工具 | FTXUI | 配置、连通性、登录态、后端切换、缓存，不做播放 |

`docs/` 与 `dev-docs/` 分离：本文件只讨论“怎么做”，不承担用户可读的说明职责。

---

## 2. 为什么是「Qt 主 + GTK 辅」

### 2.1 Qt 主版成立的理由

- QCloudMusicApi 本身就是 Qt C++ 库，依赖 `QtCore` / `QtNetwork`；`ApiHelper` 通过 Qt 元对象系统反射调用接口，Cookie 管理也内建在 `ApiHelper` 中。Qt 主版直接链接这层 Core，**零跨语言、零事件循环桥接**，是阻力最小的路径。
- 跨 Windows / KDE / LXQt 时，Qt 的平台抽象足够统一，一套代码覆盖大部分桌面。

### 2.2 GTK 辅版成立的理由

- 主环境是 Debian 13 + GNOME，GNOME 默认技术栈是 **GTK4 + libadwaita**。
- Qt 应用在 GNOME 下“能跑”，但视觉一致性和 HIG 贴合度有硬伤：GTK4 应用若不用 libadwaita 会和系统主题割裂；而 Qt 应用要“看起来像 GNOME 原生应用”目前没有成熟兼容层。
- 反向看，**GTK4 + libadwaita** 是 GNOME 官方技术栈，控件库直接由 GNOME 维护，HIG 一致性最有保障。

### 2.3 GTK 辅版的边界

GTK 辅版**不是功能对等**的实现，而是「GNOME 用户有一个视觉与交互不违和的选择」。

- 核心业务能力（搜索、歌单、播放控制、登录、配置）全部复用 Core；
- GTK 层只负责展示与交互，不复制任何业务逻辑；
- 不追求与 Qt 版逐项对齐，但核心链路必须可用。

---

## 3. 总体分层

```text
┌─────────────────────────────────────────────┐
│ GUI 层                                       │
│   Qt 主版 (Qt Widgets/QML)  ← 全功能         │
│   GTK 辅版 (GTK4 + libadwaita C API)        │
├─────────────────────────────────────────────┤
│ App Core（与 GUI 框架无关）                   │
│   IMusicService / IPlayerService / IConfig   │
│   内部：QCloudMusicApi 封装 + 线程池          │
│   内部：libmpv 封装                          │
│   内部：配置 + 登录态 + 缓存路径              │
├─────────────────────────────────────────────┤
│ 平台层：文件系统 / 媒体键 / SNI / 缓存目录    │
└─────────────────────────────────────────────┘

FTXUI 后台：独立进程，读写同一配置文件，不做播放
```

**关键边界**：`IMusicService` / `IPlayerService` 是 Core 暴露的抽象类，**不是** HTTP API，**不是** Qt 信号槽接口。GUI 只依赖这层抽象，不直接见 `ApiHelper`，也不直接见 `mpv_handle`。

---

## 4. Core 层接口设计要点

### 4.1 对外接口形态

```text
IMusicService
  search(keyword, offset, limit, callback)
  songUrl(songId, level, callback)
  playlistDetail(id, callback)
  lyric(songId, callback)
  loginStatus(callback)
  qrLoginCreate(callback) / qrLoginCheck(key, callback)   // 二维码：801/802/803
  loginCellphone(phone, password, callback)               // 手机号 + 密码
  loginWithCookie(cookie, callback)                       // 浏览器 Cookie 导入
  logout(callback)
  userPlaylists(callback) / dailySongs(callback)
  // 返回统一 Result<T>，错误码与 QCloudMusicApi 的原生返回解耦

IPlayerService
  play(url)
  pause() / resume()
  seek(seconds)
  setVolume(0-100)
  state() / position()
  onStateChanged(callback)
  onPositionChanged(callback)

IConfigService
  get/set（同步即可）
  配置文件路径、Player 后端选择、缓存目录、登录态查看/清除
```

设计原则：

- **统一结果类型**：Core 的 `Result<T>` 屏蔽 `QCloudMusicApi` 原生返回结构，避免 GUI 直接依赖上游库的数据形态。
- **回调而非信号**：接口层用 `std::function` 回调，Qt 版再包装成信号槽，GTK 版包装成 `g_idle_add`，避免把 Qt 类型泄漏到抽象层。
- **不暴露 Qt 类型**：`IMusicService` / `IPlayerService` 头文件里不应出现 `QString`、`QVariant` 等；用 `std::string` / 自有 struct。这一点会在实现时反复校验。

### 4.2 Core 内部必须处理的一件事：QCoreApplication 与线程

`QCloudMusicApi` 的 `Request` 类通过事件循环实现同步网络调用，**调用前需要存在 `QCoreApplication` 单例**。这意味着：

- Core 的 `init()` 负责保证 `QCoreApplication` 存在：
  - Qt 主版由 Qt 自己创建；
  - GTK 辅版和 FTXUI 由 Core 在 `init()` 中创建（若不存在）。
- 所有 API 调用走 Core 内部工作线程池，**不要让 GTK / FTXUI 主线程直接同步调用 `ApiHelper::invoke()`**。工作线程中局部 `QEventLoop` 可以正常工作，不依赖 GUI 主循环的 Qt 事件处理。
- 回调投递方式按前端区分：

| 前端 | 回调投递 |
| --- | --- |
| Qt 主版 | Core 回调 → Qt 信号槽（`QMetaObject::invokeMethod` 排队） |
| GTK 辅版 | Core 回调 → `g_idle_add` / `Glib::Dispatcher` |
| FTXUI | Core 回调 → 线程安全队列，主循环轮询 |

这样 Core 就把 Qt 事件循环的细节完全屏蔽在 GUI 之下。

---

## 5. Player 层：libmpv 为主

### 5.1 不用 QMediaPlayer 作为核心

`QMediaPlayer` 是一个“壳”，本身不含解码能力，底层依赖系统多媒体框架（Linux 通常是 GStreamer，Windows 是 Media Foundation / DirectShow）。对音乐播放器不够：

- 格式兼容性受用户系统 GStreamer 插件安装情况影响，不适合作为分发软件的核心播放路径；
- Qt 版和 GTK 版不该各自维护一套播放后端。

### 5.2 正确做法

Player 层封装 **libmpv**，Qt 主版与 GTK 辅版共用：

- libmpv 自带 ffmpeg 解码，输出可走 PulseAudio / PipeWire / ALSA / WASAPI，跨平台一致；
- mpv IPC / MPD 可作为 `IPlayerService` 的可选实现（`LibMpvBackend` 为默认）；
- GUI 只发命令、收状态事件，**不碰解码线程和输出设备**。

---

## 6. 构建与依赖策略

> 构建形态已确定：**不在本地编译**，全部走 GitHub Actions（容器 `debian:trixie`），
> 推送 `dev-*` 分支触发。细节见 `dev-docs/Build.md`。

### 6.1 Qt 主版

- CMake 目标 `app-qt` 链接 Core + `Qt6::Widgets`（或 `Qt6::Quick`）。
- Core 作为静态库或对象库，内部链接 `QCloudMusicApi` + `Qt6::Core` + `Qt6::Network` + `libmpv`。
- 这是最省事的目标，**优先保证其完整可用**。

### 6.2 GTK 辅版

- CMake 目标 `app-gtk` 链接 Core + `gtk4` + `libadwaita-1`，**全部使用 C API**（不用 gtkmm4）。
- 原因：libadwaita 没有成熟的 C++ 绑定，gtkmm4 与 `adw_*` 混用时 GTK 容器的所有权语义会打架，
  早期 MVP 的 gtkmm4 版本在 GNOME 下既不像原生应用也难维护。纯 C API 是 libadwaita 的官方主路径，
  GNOME HIG 的全部控件（AdwHeaderBar / AdwToolbarView / AdwActionRow / AdwToast / AdwDialog）
  都可直接使用。
- 一个 CMake 目标不能链接多个 Qt 版本，但 Qt 与 GTK 可以在同一构建系统中作为不同目标共存。
  `app-gtk` 链接 Core 时会传递引入 `QtCore` / `QtNetwork`，这是已接受的前提。

### 6.3 FTXUI 后台

- CMake 目标 `tool-tui` 链接 Core，不链接任何 GUI 框架。
- 与 GUI 共用同一份配置（TOML/JSON），通过 `IConfigService` 读写，保证 GUI 改了配置 FTXUI 能看到，反之亦然。

### 6.4 目录布局（提案）

```text
.
├── CMakeLists.txt
├── dev-docs/          # 开发文档（本文件所在）
├── docs/              # 项目/用户文档
├── core/              # 与 GUI 无关的业务 + 播放实现
├── app-qt/            # Qt 主版
├── app-gtk/           # GTK 辅版
├── tool-tui/          # FTXUI 后台
└── third_party/       # QCloudMusicApi、libmpv 等
```

---

## 7. GUI 层职责

### 7.1 Qt 主版

- UI 框架：Qt Widgets 或 Qt Quick，按界面灵活度需求选择；Core 的异步回调适配为 Qt 信号槽。
- 桌面集成：`app-qt/src/Mpris.{h,cpp}` 用 QtDBus 实现 MPRIS v2（`org.mpris.MediaPlayer2.simplene`），暴露 `org.mpris.MediaPlayer2` 与 `.Player` 两个接口。
- 目标：全功能、跨平台一致、优先完成。

### 7.2 GTK 辅版

- UI 框架：GTK4 + libadwaita（C API），`AdwApplication` 负责初始化主题与 HIG 样式。
- 结构：`AdwApplicationWindow` → `AdwToolbarView`（`AdwHeaderBar` + 底部播放条）→ `GtkListBox` 中的 `AdwActionRow`；登录用 `AdwDialog` + `AdwViewStack`，提示用 `AdwToastOverlay`。
- 与 Core 对接：Core 回调通过 `g_idle_add` 回到 GTK 主循环；GTK 只发命令、刷新界面。
- 桌面集成：`app-gtk/src/Mpris.{h,cpp}` 用 GDBus 实现同款 MPRIS v2，总线名 `org.mpris.MediaPlayer2.simplene.gtk`，与 Qt 版并存不冲突。
- 视觉：使用 libadwaita 控件，保证在 GNOME 下符合 HIG —— 这正是 Qt 版在 GNOME 下难以做到的。
- 定位：覆盖 GNOME 默认桌面用户；核心链路（搜索、歌单、每日推荐、登录、播放、配置）必须可用，不追求与 Qt 版 100% 功能对齐。

### 7.3 功能对照（参考 go-musicfox）

已落地：二维码 / 手机号 / Cookie 登录与 Cookie 持久化、搜索、我的歌单、每日推荐、播放 / 暂停 / 上一曲 / 下一曲（以当前列表为队列）、拖动与音量持久化、LRC 歌词（含翻译）、音质配置（`music.level`）、MPRIS v2。

登录说明：网易对扫码登录有设备风控，手机端可能提示「检测到当前设备环境异常 本次操作已拦截」。这不是客户端 bug，推荐在浏览器登录 `music.163.com` 后导出含 `MUSIC_U` 的 Cookie 导入。

后续按价值排序：播放模式（单曲 / 随机）、喜欢与收藏、缓存 / 离线、评论与 DJ 节目。

---

## 8. FTXUI 后台的边界

FTXUI 工具**不做播放**。职责：

- 查看 / 编辑配置文件；
- 测试 API 连通性（调 `IMusicService` 的轻量接口）；
- 查看登录态、清除 Cookie；
- 切换 Player 后端（libmpv / mpv IPC / MPD）；
- 查看缓存占用、清理缓存。

与 GUI 共用同一份配置 schema，不做第二套配置逻辑。

---

## 9. 推进顺序

1. **Core 层骨架**：`IMusicService` / `IPlayerService` / `IConfigService` 三个抽象类 + 线程池 + `QCoreApplication` 初始化逻辑。
2. **Qt 主版 MVP**：搜索 → 歌单 → 获取 URL → libmpv 播放 → 播放状态刷新。先跑通这条链路，它验证 Core 与 Player 的全部关键接口。
   已补齐登录（二维码 / 手机号密码 / Cookie 导入）、每日推荐、我的歌单与滚动歌词。
3. **GTK 辅版 MVP**：复用 Core，GTK4 + libadwaita 实现同样的核心链路，验证 `g_idle_add` 回主循环的线程模型。
4. **FTXUI 后台**：Core 稳定后加入，成本很低。
5. **可选后端**：mpv IPC / MPD 作为 `IPlayerService` 的替代实现，按需加入。

---

## 10. 待定问题（写代码前需要拍板）

- [ ] Qt 主版用 **Widgets** 还是 **Quick/QML**？（影响主题、动画、后续媒体键集成的复杂度）
- [ ] Core 内线程模型：固定线程池 vs 单 IO 线程 + 任务队列？（决定并发上限与取消语义）
- [ ] `Result<T>` 的错误模型：错误码枚举 + message，还是 `std::expected`（C++23）？
- [ ] 配置格式：TOML 还是 JSON？决定第三方面库依赖。
- [x] 登录方式：三条都做，共用 `music.cookie` 持久化；二维码用自带的 `third_party/qrcodegen` 渲染，Core 不依赖 GUI。
- [ ] `app-gtk` 是否需要在 Core 之上做一层轻量「GTK 适配器」（`Glib::Dispatcher` 封装），还是各处直接 `g_idle_add`？

---

## 11. 一句话总结

Qt 主版是效率与跨平台一致性的主力；GTK 辅版不是重复劳动，而是 GNOME 系（Debian/Ubuntu 默认桌面）用户视觉与交互一致性的必要覆盖。Core 用抽象接口屏蔽 Qt 事件循环与 libmpv 的细节，两个 GUI 都只是「控制与展示层」。
