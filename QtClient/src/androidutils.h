#pragma once

#include <QString>

namespace AndroidUtils {

/// 把应用私有目录中的文件发布到公共“下载/B站视频”（MediaStore），返回展示路径；失败返回空
QString publishToDownloads(const QString &localFile, const QString &displayName, const QString &subDir);

} // namespace AndroidUtils
