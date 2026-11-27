#include "androidutils.h"

#ifdef Q_OS_ANDROID

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJniEnvironment>
#include <QJniObject>
#include <QList>
#include <QStandardPaths>

namespace {

void putString(QJniObject &values, const char *key, const QString &value)
{
    QJniObject jkey = QJniObject::fromString(QString::fromLatin1(key));
    QJniObject jvalue = QJniObject::fromString(value);
    values.callMethod<void>("put", "(Ljava/lang/String;Ljava/lang/String;)V",
                            jkey.object<jstring>(), jvalue.object<jstring>());
}

QString mimeFor(const QString &file)
{
    const QString suffix = QFileInfo(file).suffix().toLower();
    if (suffix == QStringLiteral("mp4"))
        return QStringLiteral("video/mp4");
    if (suffix == QStringLiteral("m4a") || suffix == QStringLiteral("mp3"))
        return QStringLiteral("audio/mp4");
    if (suffix == QStringLiteral("srt"))
        return QStringLiteral("application/x-subrip");
    return QStringLiteral("application/octet-stream");
}

QString uniqueTarget(const QString &dir, const QString &name)
{
    QDir().mkpath(dir);
    const QFileInfo info(name);
    const QString base = info.completeBaseName();
    const QString suffix = info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix();
    QString target = dir + QLatin1Char('/') + name;
    int i = 2;
    while (QFile::exists(target) && i < 500)
        target = dir + QLatin1Char('/') + base + QStringLiteral(" (%1)").arg(i++) + suffix;
    return target;
}

bool copyFile(const QString &from, const QString &to)
{
    QFile input(from);
    if (!input.open(QIODevice::ReadOnly))
        return false;
    QFile output(to);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        input.close();
        return false;
    }
    bool ok = true;
    while (!input.atEnd()) {
        const QByteArray chunk = input.read(256 * 1024);
        if (chunk.isEmpty())
            break;
        if (output.write(chunk) != chunk.size()) {
            ok = false;
            break;
        }
    }
    output.close();
    input.close();
    if (!ok)
        QFile::remove(to);
    return ok;
}

QString externalFilesRoot()
{
    QString dir;
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (context.isValid()) {
        QJniObject file = context.callObjectMethod(
            "getExternalFilesDir", "(Ljava/lang/String;)Ljava/io/File;",
            static_cast<jobject>(nullptr));
        if (file.isValid()) {
            QJniObject path = file.callObjectMethod("getAbsolutePath", "()Ljava/lang/String;");
            dir = path.toString();
        }
    }
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return dir;
}

QString publishViaMediaStore(const QString &localFile, const QString &displayName,
                             const QString &subDir)
{
    if (!QFileInfo::exists(localFile))
        return {};

    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return {};
    QJniObject resolver = context.callObjectMethod(
        "getContentResolver", "()Landroid/content/ContentResolver;");
    if (!resolver.isValid())
        return {};

    const QString mime = mimeFor(localFile);
    struct Target {
        const char *clazz;
        QString relativePath;
        QString shownDir;
    };
    QList<Target> targets;
    if (mime.startsWith(QStringLiteral("video/"))) {
        targets.append(Target{ "android/provider/MediaStore$Downloads",
                               QStringLiteral("Download/") + subDir + QLatin1Char('/'),
                               QStringLiteral("/storage/emulated/0/Download/") + subDir });
        targets.append(Target{ "android/provider/MediaStore$Video$Media",
                               QStringLiteral("Movies/") + subDir + QLatin1Char('/'),
                               QStringLiteral("/storage/emulated/0/Movies/") + subDir });
    } else if (mime.startsWith(QStringLiteral("audio/"))) {
        targets.append(Target{ "android/provider/MediaStore$Downloads",
                               QStringLiteral("Download/") + subDir + QLatin1Char('/'),
                               QStringLiteral("/storage/emulated/0/Download/") + subDir });
        targets.append(Target{ "android/provider/MediaStore$Audio$Media",
                               QStringLiteral("Music/") + subDir + QLatin1Char('/'),
                               QStringLiteral("/storage/emulated/0/Music/") + subDir });
    } else {
        targets.append(Target{ "android/provider/MediaStore$Downloads",
                               QStringLiteral("Download/") + subDir + QLatin1Char('/'),
                               QStringLiteral("/storage/emulated/0/Download/") + subDir });
    }

    QJniEnvironment env;
    QJniObject uri;
    QString shownDir;
    for (const Target &target : targets) {
        QJniObject values("android/content/ContentValues");
        putString(values, "display_name", displayName);
        putString(values, "mime_type", mime);
        putString(values, "relative_path", target.relativePath);

        QJniObject collection = QJniObject::getStaticObjectField(
            target.clazz, "EXTERNAL_CONTENT_URI", "Landroid/net/Uri;");
        if (env->ExceptionCheck() || !collection.isValid()) {
            env->ExceptionClear();
            continue;
        }
        QJniObject candidate = resolver.callObjectMethod(
            "insert", "(Landroid/net/Uri;Landroid/content/ContentValues;)Landroid/net/Uri;",
            collection.object(), values.object());
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            continue;
        }
        if (candidate.isValid()) {
            uri = candidate;
            shownDir = target.shownDir;
            break;
        }
    }
    if (!uri.isValid())
        return {};

    QJniObject stream = resolver.callObjectMethod(
        "openOutputStream", "(Landroid/net/Uri;)Ljava/io/OutputStream;", uri.object());
    if (env->ExceptionCheck() || !stream.isValid()) {
        env->ExceptionClear();
        return {};
    }

    QFile input(localFile);
    if (!input.open(QIODevice::ReadOnly))
        return {};

    bool ok = true;
    while (!input.atEnd()) {
        const QByteArray chunk = input.read(256 * 1024);
        if (chunk.isEmpty())
            break;
        jbyteArray arr = env->NewByteArray(chunk.size());
        if (!arr) {
            ok = false;
            break;
        }
        env->SetByteArrayRegion(arr, 0, chunk.size(),
                                reinterpret_cast<const jbyte *>(chunk.constData()));
        stream.callMethod<void>("write", "([B)V", arr);
        env->DeleteLocalRef(arr);
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            ok = false;
            break;
        }
    }
    input.close();
    stream.callMethod<void>("flush", "()V");
    stream.callMethod<void>("close", "()V");
    if (!ok)
        return {};

    return shownDir + QLatin1Char('/') + displayName;
}

} // namespace

QString AndroidUtils::publishToDownloads(const QString &localFile, const QString &displayName,
                                         const QString &subDir)
{
    // 1. MediaStore（多数设备可用）
    const QString mediaPath = publishViaMediaStore(localFile, displayName, subDir);
    if (!mediaPath.isEmpty())
        return mediaPath;

    // 2. 直接写入公共“下载”目录（部分 ROM 允许）
    const QString publicDir = QStringLiteral("/storage/emulated/0/Download/") + subDir;
    const QString publicTarget = uniqueTarget(publicDir, displayName);
    if (copyFile(localFile, publicTarget))
        return publicTarget;

    // 3. 兜底：应用外部文件目录，文件管理器可访问
    const QString fallbackDir = externalFilesRoot() + QLatin1Char('/') + subDir;
    const QString fallbackTarget = uniqueTarget(fallbackDir, displayName);
    if (copyFile(localFile, fallbackTarget))
        return fallbackTarget;

    return {};
}

#endif // Q_OS_ANDROID
