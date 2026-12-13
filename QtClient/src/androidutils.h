#pragma once

#include <QString>

namespace AndroidUtils {

/// 把应用私有目录中的文件发布到公共“下载/B站视频”（MediaStore），返回展示路径；失败返回空
QString publishToDownloads(const QString &localFile, const QString &displayName, const QString &subDir);

/// 发送“下载完成”通知
void notifyFinished(const QString &title, const QString &path);

/// 同步后台常驻前台服务与通知：下载中显示进度，有任务时保持后台驻留
void updateBackgroundService(bool downloading, int percent, int activeCount, int taskCount);

/// 通知服务应用是否在前台可见（后台且无下载任务时 5 分钟后自动停止）
void setAppVisible(bool visible);

/// 下载期间持有 CPU 唤醒锁，避免息屏/后台被系统挂起
void setKeepAwake(bool keep);

/// 用系统文件管理器打开公共下载目录（如 "Download/B站视频"）
void openDownloadsDir(const QString &relativePath);

/// 通知媒体库扫描文件，使相册/播放器可见
void scanMedia(const QString &filePath);

/// 调用系统播放器播放本地视频
bool playVideo(const QString &filePath);

/// 用系统安装器安装已下载的 APK
bool installApk(const QString &filePath);

/// 用系统浏览器打开链接
void openUrl(const QString &url);

/// 打开系统电池优化设置（引导用户允许后台运行，避免被系统杀进程）
void openBatterySettings();

/// 在应用内打开 B站网页登录页（WebView）
void startWebLogin();

/// 取走网页登录得到的 Cookie；空串表示尚未完成，__cancel__ 表示用户关闭了登录页
QString takeWebLoginCookie();

/// 在应用内打开腾讯元宝登录页（WebView），用于换取视频号视频直链
void startSphLogin();

/// 取走元宝登录得到的 Cookie；语义同 takeWebLoginCookie()
QString takeSphLoginCookie();

/// 直接读取 WebView 当前元宝 Cookie（不消费、不关弹窗），供轮询验证使用
QString peekSphLoginCookie();

/// 关闭视频号登录弹窗（验证成功后由 Qt 侧调用）
void closeSphLogin();

/// 登录页是否还开着
bool sphLoginShowing();

/// 写一条视频号调试日志到应用日志文件（仅 Android）
void logSph(const QString &message);

/// 清除 WebView 中保存的 B站登录 Cookie
void clearWebLoginCookies();

/// 申请存储权限（Android 10 及以下写公共下载目录需要）
void requestStoragePermission();

/// 当前应用是否已允许忽略电池优化（后台保活）
bool isBatteryOptimizationIgnored();

/// 是否已获得悬浮窗（显示在其他应用上层）权限
bool canDrawOverlays();

/// 申请悬浮窗权限（跳系统授权页）
void requestOverlayPermission();

/// 开关下载悬浮进度窗（需先有悬浮窗权限）
void setFloatWindowEnabled(bool enabled);

/// 推送下载进度到悬浮窗（downloading 为 false 时自动隐藏）
void updateFloatWindow(bool downloading, int percent, int activeCount, int taskCount);

} // namespace AndroidUtils
