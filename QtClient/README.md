# 🎬 B站下载器 · Qt 重构版

> 目录：`QtClient/`。这是 2.0 起的新架构（Qt 6.8 C++ + QML 一套代码多端），
> 根目录的 WPF / Avalonia 版本（1.x）保留作为历史版本。

![License](https://img.shields.io/badge/license-GPLv3-blue.svg)

---

## ✨ 功能

- **解析**：BV 号、av 号、完整链接、`b23.tv` 短链、带中文标题的分享文本都能识别
- **微信视频号**：粘贴 `weixin.qq.com/sph/xxx` 链接即可解析并下载视频（需登录腾讯元宝换取直链）
- **下载内容可多选**：视频 / 音频 / AI 字幕 / 合集打包，一次勾选
- **画质**：360P ~ 4K（VIP 画质未登录时置灰并提示，已选的自动回落）
- **多 P 与合集**：列表 / 宫格两种视图，支持搜索定位、长按预览、宫格滑动多选
- **任务队列**：暂停 / 继续 / 重试 / 删除、失败自动重试、按视频分组统计
- **断点续传与完整性校验**：按期望大小校验，被 CDN 截断会自动重下
- **进程重启恢复**：没下完的任务在下次启动时恢复成「已暂停」，可一键续传
- **应用内更新**：静默下载安装包 → 弹窗手动安装；支持 `[force]` 强制更新
- **下载浮窗**（Android）：屏幕上浮动显示进度，可拖动、点击回到应用
- **后台保活**（Android）：前台服务 + 常驻通知 + CPU 唤醒锁
- **登录**：扫码登录 / 应用内网页登录 / 粘贴 Cookie
- **视觉**：亚克力卡片、跟随系统 / 深色 / 浅色三主题
- **平台**：Windows（安装包）、Android（arm64），Linux / macOS 同一套代码可编

---

## 📦 环境要求

| 用途 | 依赖 |
|------|------|
| Windows / Linux / macOS 构建 | Qt 6.6+、CMake 3.21+、C++20 编译器 |
| Android 构建 | Qt 6.6+ for Android、Android SDK (platform 34)、NDK r26、JDK 17 |

---

## 🚀 构建

版本号只有一个来源：`CMakeLists.txt` 里的 `project(BiliDownloader VERSION x.y.z)`，
C++、QML、Android versionName / versionCode、安装器全部跟着它走。

### Windows

```powershell
cmake -S QtClient -B build-win -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release `
      -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/mingw_64
cmake --build build-win -j 8
windeployqt --qmldir QtClient/qml --release build-win/BiliDownloader.exe
```

安装包用 Inno Setup 编译 `QtClient/installer/BiliDownloader.iss`，
输出到 `dist/BiliDownloader-<version>-setup.exe`。

### Android

> 源码放在 UNC 网络盘上时，Gradle 的 `cmd.exe` 无法工作，请先把 `QtClient/` 复制到本地磁盘。

```powershell
$env:JAVA_HOME      = "C:\path\to\jdk-17"
$env:ANDROID_SDK_ROOT = "C:\Users\<you>\android-sdk"
$env:ANDROID_NDK_ROOT = "C:\path\to\android-ndk-r26d"

cmake -S QtClient -B build-android -G Ninja `
      -DCMAKE_TOOLCHAIN_FILE=C:/Qt/6.8.3/android_arm64_v8a/lib/cmake/Qt6/qt.toolchain.cmake `
      -DQT_HOST_PATH=C:/Qt/6.8.3/mingw_64 `
      -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-23 `
      -DCMAKE_BUILD_TYPE=Release
cmake --build build-android --target apk -j 4
```

产物：`build-android/android-build/build/outputs/apk/release/android-build-release-signed.apk`

> Gradle 至少需要约 2GB 空闲内存，内存不足时会长时间卡住不报错。

---

## 🗂️ 代码结构

```
QtClient/
├── CMakeLists.txt              # 版本号唯一来源；Android versionCode 自动推导
├── qml/Main.qml                # 全部界面与交互
├── src/
│   ├── main.cpp                # 入口、QML 引擎、B站图片防盗链 Referer
│   ├── appversion.h.in         # 版本号宏（由 CMake 生成）
│   ├── biliclient.*            # B站 API：解析、wbi 签名、登录、字幕、更新检查
│   ├── sphclient.*             # 微信视频号解析：短链、feed 详情、元宝换 token
│   ├── downloadmanager.*       # 任务队列、下载、续传、合流、队列持久化
│   ├── appsettings.*           # QSettings 配置（主题、目录、浮窗开关等）
│   ├── androidutils.*          # JNI 封装：保存、通知、浮窗、安装器、保活
│   └── appversion.h.in
├── android/
│   ├── AndroidManifest.xml
│   └── src/com/bilidownloader/qt/
│       ├── BiliActivity.java          # 分享接收、安装 APK、悬浮窗权限与开关
│       ├── BiliFloatWindow.java       # 可拖动下载进度浮窗
│       ├── BiliForegroundService.java # 前台服务保活
│       └── PlayReceiver.java          # 通知栏「播放」点击
├── installer/BiliDownloader.iss       # Windows 安装器（中文向导 + 自定义插图）
└── resources/                         # 应用图标、背景光晕
```

---

## ⚙️ 配置项

存于 `QSettings("BiliDownloader", "BiliDownloaderQt")`：

| 键 | 说明 |
|----|------|
| `outputDir` | 保存目录（Windows 默认 `视频/B站视频`） |
| `quality` | 画质（qn 值，80 = 1080P） |
| `downloadMask` | 下载内容位掩码：1 视频 / 2 音频 / 4 字幕 / 8 合集打包 |
| `maxParallel` / `retryCount` | 并行数 / 失败重试次数 |
| `themeMode` | 0 跟随系统 / 1 深色 / 2 浅色 |
| `floatWindow` | Android 下载浮窗开关 |
| `sphYuanbaoCookie` | 腾讯元宝登录态，用于换取视频号视频直链 |
| `downloadHistory` | 已完成任务（最多 60 条） |
| `pendingQueue` | 未完成任务快照，用于进程重启后恢复 |

---

## 🛠️ 常见问题

**Q：Android 构建卡住不动？**
A：多半是 Gradle 内存不足。关掉其它占内存的程序；日志在
`~/.gradle/daemon/<ver>/daemon-*.out.log`，出现 `physical memory requested ... free` 反复刷就是这个问题。

**Q：下载的 4K / 1080P 需要登录？**
A：B站高画质接口要求凭证。未登录时 VIP 画质会置灰，已选的会自动回落到 1080P。

**Q：开了下载浮窗但看不到？**
A：需要在系统里允许「显示在其他应用上层」。设置页点开关会自动跳到授权页，返回后重新打开即可。

**Q：视频号链接能解析出标题，但下不了视频？**
A：视频号的视频地址不在公开页面里，必须用腾讯元宝的登录态换取。到「设置 → 视频号解析」点「去登录」，
在弹出的网页里扫码登录元宝，返回后即可下载。匿名状态下只能拿到标题、作者、封面等元数据。

登录成功的判定由元宝服务端确认（调 /api/getuserinfo），不是只看本地有没有 Cookie，
所以打开登录页但没扫码时不会被误判成已登录。

**Q：重启后任务变成「已暂停」了？**
A：这是有意设计。进程被系统回收后，未完成任务会恢复成暂停态，避免开机瞬间抢占带宽；
点「任务 → 继续全部」即可从已下载的位置接着下。

---

## 📄 许可证

GNU General Public License v3.0，详见 [LICENSE](LICENSE)。

> 仅供个人学习与编程技术研究使用，请勿用于侵权用途。下载内容版权归原作者所有。
