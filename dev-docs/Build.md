# 构建与依赖

> 硬性规则：**不在本地编译**。所有编译走 GitHub Actions（`.github/workflows/ci.yml`），
> 推送 `dev-*` 分支即触发。本地只做阅读、编辑、`git` 操作和日志查看。

---

## 1. CI 形态

- Runner：`ubuntu-latest` + 容器 `debian:trixie`（与目标系统 Debian 13 对齐，Qt 6.8）。
- 触发：`push` 到 `dev-*` 或 `main`、任意 `pull_request`、手动 `workflow_dispatch`。
- 查看：`gh run list --branch <dev-branch>` / `gh run watch`。
- 构建产物不发布（当前阶段只验证“能编译”）。

### 构建期依赖（CI 安装，本地不装）

| 包 | 用途 |
| --- | --- |
| `build-essential` `cmake` `ninja-build` `pkg-config` | 工具链 |
| `qt6-base-dev` `qt6-base-dev-tools` | Qt Core / Gui / Network / Widgets、moc |
| `libgl-dev` | Qt Gui 的头文件依赖 |
| `libmpv-dev` | `mpv/client.h`、`mpv.pc` |
| `nodejs` | 容器 job 内的 JS action（checkout） |
| `libgtkmm-4.0-dev` `libadwaita-1-dev` | 启用 GTK 目标时才需要 |

第三方 `QCloudMusicApi` 以 submodule 引入，静态编译；其 `cryptopp` 由
`cryptopp-cmake` 在 configure 阶段通过 FetchContent 拉取（首次较慢，CI 有
`build/_deps` 缓存）。测试套件关闭，因此不拉 `libqrencode`。

### 构建顺序

```sh
# CI 内部等价命令
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

---

## 2. 运行期依赖（本机）

| 包 | 状态 | 用途 |
| --- | --- | --- |
| `libmpv2` | **需安装** | 播放后端 `libmpv.so.2` |
| `libqt6core6t64` `libqt6gui6` `libqt6widgets6` `libqt6network6` | 已装 | Qt 主版 |
| `libqt6dbus6` | 已装 | MPRIS 桌面集成（后续） |
| `libgl1`、`libqxcb.so`、`qt6-wayland`、`qt6-gtk-platformtheme` | 已装 | Qt 平台插件 |
| `libgtkmm-4.0-0`、`libadwaita-1-0` | 已装 | GTK 辅版 |
| `libpulse0` | 已装 | 音频输出（PulseAudio / PipeWire 兼容层） |

```sh
sudo apt install libmpv2
```

注意：已安装的 `mpv` CLI 是内部静态链接的二进制，**不提供** `libmpv.so`；
必须单独装 `libmpv2`（运行时）与 `libmpv-dev`（编译时）。

---

## 3. 目录约定

```text
third_party/QCloudMusicApi   submodule，只编译库，不编译其 Test/
core/                        业务 + 播放实现（无 GUI 框架类型泄漏）
app-qt/                      Qt 主版
app-gtk/                     GTK 辅版（尚未创建）
tool-tui/                    FTXUI 后台（尚未创建）
dev-docs/                    开发文档（本目录）
docs/                        面向用户/发布的项目文档
```

---

## 4. 本地能做什么

- 改代码、`git commit`、`git push`；
- `gh run list` / `gh run view --log-failed` 看编译错误；
- **从 CI 下载构建产物直接运行**：

  ```sh
  gh run download --branch dev-core            # 解包到 nmp-<sha>/
  chmod +x nmp-*/app-qt/nmp-qt nmp-*/app-gtk/nmp-gtk
  ./nmp-*/app-qt/nmp-qt    # Qt 主版
  ./nmp-*/app-gtk/nmp-gtk   # GTK 辅版
  ```

  产物是 Debian trixie 下动态链接的二进制，依赖系统 Qt 6.8、libmpv2
  （本机已装）。无显示器时可先跑 `./nmp-qt --self-test` 验证 Core 与 libmpv。

### 为什么不在本地编译

- 主环境与 CI 容器（Debian trixie / Qt 6.8）一致，本地缺 dev 包，装齐会污染系统；
- 单机编译 `cryptopp` + `QCloudMusicApi` 耗时长，CI 有缓存与并行；
- 先用 CI 把“能否编译”固定成事实，再讨论本地调试。
