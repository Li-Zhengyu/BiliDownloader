#pragma once

#include <QString>

namespace AndroidUtils {

/// 把应用私有目录中的文件发布到公共“下载/B站视频”（MediaStore），返回展示路径；失败返回空
QString publishToDownloads(const QString &localFile, const QString &displayName, const QString &subDir);

/// 发送“下载完成”通知
void notifyFinished(const QString &title, const QString &path);

/// 下载期间持有 CPU 唤醒锁，避免息屏/后台被系统挂起
void setKeepAwake(bool keep);

/// 用系统文件管理器打开公共下载目录（如 "Download/B站视频"）
void openDownloadsDir(const QString &relativePath);

} // namespace AndroidUtils
