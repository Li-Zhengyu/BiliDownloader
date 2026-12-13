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

static QJniObject s_wakeLock;

void AndroidUtils::notifyFinished(const QString &title, const QString &path)
{
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return;
    QJniObject serviceName = QJniObject::fromString(QStringLiteral("notification"));
    QJniObject nm = context.callObjectMethod(
        "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;", serviceName.object());
    if (!nm.isValid())
        return;

    const jint sdk = QJniObject::getStaticField<jint>("android/os/Build$VERSION", "SDK_INT");
    QJniObject channelId = QJniObject::fromString(QStringLiteral("bili_download"));
    QJniObject channelName = QJniObject::fromString(QStringLiteral("下载"));

    QJniObject builder;
    if (sdk >= 26) {
        QJniObject channel("android/app/NotificationChannel",
                           "(Ljava/lang/String;Ljava/lang/CharSequence;I)V",
                           channelId.object(), channelName.object(), jint(2));
        nm.callMethod<void>("createNotificationChannel", "(Landroid/app/NotificationChannel;)V",
                            channel.object());
        builder = QJniObject("android/app/Notification$Builder",
                             "(Landroid/content/Context;Ljava/lang/String;)V",
                             context.object(), channelId.object());
    } else {
        builder = QJniObject("android/app/Notification$Builder",
                             "(Landroid/content/Context;)V", context.object());
    }
    if (!builder.isValid())
        return;

    const jint icon = QJniObject::getStaticField<jint>("android/R$drawable", "stat_sys_download_done");
    QJniObject titleText = QJniObject::fromString(title);
    QJniObject pathText = QJniObject::fromString(path);
    builder.callObjectMethod("setSmallIcon", "(I)Landroid/app/Notification$Builder;", icon);
    builder.callObjectMethod("setContentTitle",
                             "(Ljava/lang/CharSequence;)Landroid/app/Notification$Builder;",
                             titleText.object());
    builder.callObjectMethod("setContentText",
                             "(Ljava/lang/CharSequence;)Landroid/app/Notification$Builder;",
                             pathText.object());
    builder.callMethod<void>("setAutoCancel", "(Z)V", jboolean(true));

    static jint nextId = 1;
    const jint notifId = nextId++;

    // 点击通知或「播放」按钮 → 用系统播放器打开该视频
    {
        QJniObject action = QJniObject::fromString(QStringLiteral("com.bilidownloader.qt.PLAY"));
        QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V", action.object());
        QJniObject key = QJniObject::fromString(QStringLiteral("path"));
        intent.callObjectMethod("putExtra",
                                "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;",
                                key.object<jstring>(), pathText.object<jstring>());
        QJniObject pkg = context.callObjectMethod("getPackageName", "()Ljava/lang/String;");
        if (pkg.isValid())
            intent.callObjectMethod("setPackage",
                                    "(Ljava/lang/String;)Landroid/content/Intent;",
                                    pkg.object<jstring>());
        jint piFlags = 0x08000000; // FLAG_UPDATE_CURRENT
        if (sdk >= 23)
            piFlags |= 0x04000000; // FLAG_IMMUTABLE
        QJniObject pi = QJniObject::callStaticObjectMethod(
            "android/app/PendingIntent", "getBroadcast",
            "(Landroid/content/Context;ILandroid/content/Intent;I)Landroid/app/PendingIntent;",
            context.object(), jint(100 + notifId), intent.object(), piFlags);
        if (pi.isValid()) {
            builder.callObjectMethod(
                "setContentIntent",
                "(Landroid/app/PendingIntent;)Landroid/app/Notification$Builder;", pi.object());
            const jint playIcon =
                QJniObject::getStaticField<jint>("android/R$drawable", "ic_media_play");
            QJniObject playLabel = QJniObject::fromString(QStringLiteral("播放"));
            builder.callObjectMethod(
                "addAction",
                "(ILjava/lang/CharSequence;Landroid/app/PendingIntent;)Landroid/app/Notification$Builder;",
                playIcon, playLabel.object(), pi.object());
        }
    }

    QJniObject notification = builder.callObjectMethod(
        "build", "()Landroid/app/Notification;");
    if (!notification.isValid())
        return;

    nm.callMethod<void>("notify", "(ILandroid/app/Notification;)V", notifId, notification.object());
}

void AndroidUtils::updateBackgroundService(bool downloading, int percent, int activeCount,
                                           int taskCount)
{
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return;
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>(
        "com/bilidownloader/qt/BiliForegroundService", "updateDownload",
        "(Landroid/content/Context;ZIII)V", context.object(), jboolean(downloading),
        jint(percent), jint(activeCount), jint(taskCount));
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

void AndroidUtils::setAppVisible(bool visible)
{
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return;
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>(
        "com/bilidownloader/qt/BiliForegroundService", "setAppVisible",
        "(Landroid/content/Context;Z)V", context.object(), jboolean(visible));
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

void AndroidUtils::setKeepAwake(bool keep)
{
    if (keep) {
        if (s_wakeLock.isValid())
            return;
        QJniObject context = QNativeInterface::QAndroidApplication::context();
        if (!context.isValid())
            return;
        QJniObject serviceName = QJniObject::fromString(QStringLiteral("power"));
        QJniObject pm = context.callObjectMethod(
            "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;", serviceName.object());
        if (!pm.isValid())
            return;
        QJniObject tag = QJniObject::fromString(QStringLiteral("BiliDownloader:download"));
        QJniObject lock = pm.callObjectMethod(
            "newWakeLock", "(ILjava/lang/String;)Landroid/os/PowerManager$WakeLock;",
            jint(1), tag.object());
        if (!lock.isValid())
            return;
        lock.callMethod<void>("acquire", "()V");
        s_wakeLock = lock;
    } else if (s_wakeLock.isValid()) {
        s_wakeLock.callMethod<void>("release", "()V");
        s_wakeLock = QJniObject();
    }
}

void AndroidUtils::openDownloadsDir(const QString &relativePath)
{
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return;
    QJniObject rel = QJniObject::fromString(relativePath);
    QJniObject encoded = QJniObject::callStaticObjectMethod(
        "android/net/Uri", "encode", "(Ljava/lang/String;)Ljava/lang/String;", rel.object());
    if (!encoded.isValid())
        return;
    QJniObject url = QJniObject::fromString(
        QStringLiteral("content://com.android.externalstorage.documents/document/primary%3A")
        + encoded.toString());
    QJniObject uri = QJniObject::callStaticObjectMethod(
        "android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;", url.object());
    if (!uri.isValid())
        return;

    QJniObject action = QJniObject::fromString(QStringLiteral("android.intent.action.VIEW"));
    QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V", action.object());
    QJniObject type = QJniObject::fromString(QStringLiteral("vnd.android.document/directory"));
    intent.callObjectMethod("setDataAndType",
                            "(Landroid/net/Uri;Ljava/lang/String;)Landroid/content/Intent;",
                            uri.object(), type.object());
    intent.callObjectMethod("addFlags",
                            "(I)Landroid/content/Intent;", jint(0x10000000));
    QJniEnvironment env;
    context.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object());
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

void AndroidUtils::scanMedia(const QString &filePath)
{
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return;
    QJniEnvironment env;
    jclass stringClass = env->FindClass("java/lang/String");
    if (!stringClass)
        return;
    jobjectArray paths = env->NewObjectArray(1, stringClass, nullptr);
    jobjectArray mimes = env->NewObjectArray(1, stringClass, nullptr);
    QJniObject jpath = QJniObject::fromString(filePath);
    QJniObject jmime = QJniObject::fromString(mimeFor(filePath));
    env->SetObjectArrayElement(paths, 0, jpath.object<jstring>());
    env->SetObjectArrayElement(mimes, 0, jmime.object<jstring>());
    QJniObject::callStaticMethod<void>(
        "android/media/MediaScannerConnection", "scanFile",
        "(Landroid/content/Context;[Ljava/lang/String;[Ljava/lang/String;"
        "Landroid/media/MediaScannerConnection$OnScanCompletedListener;)V",
        context.object(), paths, mimes, static_cast<jobject>(nullptr));
    env->DeleteLocalRef(paths);
    env->DeleteLocalRef(mimes);
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

bool AndroidUtils::playVideo(const QString &filePath)
{
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return false;
    QJniObject resolver = context.callObjectMethod(
        "getContentResolver", "()Landroid/content/ContentResolver;");
    if (!resolver.isValid())
        return false;
    QJniEnvironment env;

    QJniObject collection = QJniObject::getStaticObjectField(
        "android/provider/MediaStore$Video$Media", "EXTERNAL_CONTENT_URI", "Landroid/net/Uri;");
    QJniObject uri;
    if (collection.isValid()) {
        QJniObject where = QJniObject::fromString(QStringLiteral("_data=?"));
        jclass stringClass = env->FindClass("java/lang/String");
        jobjectArray args = env->NewObjectArray(1, stringClass, nullptr);
        QJniObject jpath = QJniObject::fromString(filePath);
        env->SetObjectArrayElement(args, 0, jpath.object<jstring>());
        QJniObject cursor = resolver.callObjectMethod(
            "query",
            "(Landroid/net/Uri;[Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;"
            "Ljava/lang/String;)Landroid/database/Cursor;",
            collection.object(), static_cast<jobject>(nullptr), where.object(), args,
            static_cast<jobject>(nullptr));
        env->DeleteLocalRef(args);
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        } else if (cursor.isValid()) {
            const jboolean hasRow = cursor.callMethod<jboolean>("moveToFirst", "()Z");
            if (hasRow) {
                jint idx = cursor.callMethod<jint>("getColumnIndex", "(Ljava/lang/String;)I",
                                                   QJniObject::fromString(QStringLiteral("_id")).object<jstring>());
                if (idx < 0)
                    idx = 0;
                const jlong id = cursor.callMethod<jlong>("getLong", "(I)J", idx);
                cursor.callMethod<void>("close", "()V");
                QJniObject base = QJniObject::fromString(
                    QStringLiteral("content://media/external/video/media/") + QString::number(id));
                uri = QJniObject::callStaticObjectMethod(
                    "android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;",
                    base.object());
            } else {
                cursor.callMethod<void>("close", "()V");
            }
        }
    }

    if (!uri.isValid()) {
        QString rel = filePath;
        const QString prefix = QStringLiteral("/storage/emulated/0/");
        if (rel.startsWith(prefix))
            rel = rel.mid(prefix.size());
        QJniObject relText = QJniObject::fromString(rel);
        QJniObject encoded = QJniObject::callStaticObjectMethod(
            "android/net/Uri", "encode", "(Ljava/lang/String;)Ljava/lang/String;", relText.object());
        if (!encoded.isValid())
            return false;
        QJniObject url = QJniObject::fromString(
            QStringLiteral("content://com.android.externalstorage.documents/document/primary%3A")
            + encoded.toString());
        uri = QJniObject::callStaticObjectMethod(
            "android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;", url.object());
    }
    if (!uri.isValid())
        return false;

    QJniObject action = QJniObject::fromString(QStringLiteral("android.intent.action.VIEW"));
    QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V", action.object());
    QJniObject type = QJniObject::fromString(mimeFor(filePath));
    intent.callObjectMethod("setDataAndType",
                            "(Landroid/net/Uri;Ljava/lang/String;)Landroid/content/Intent;",
                            uri.object(), type.object());
    intent.callObjectMethod("addFlags", "(I)Landroid/content/Intent;", jint(0x10000000 | 0x1));
    context.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object());
    const bool ok = !env->ExceptionCheck();
    if (!ok)
        env->ExceptionClear();
    return ok;
}

bool AndroidUtils::installApk(const QString &filePath)
{
    QJniEnvironment env;
    QJniObject path = QJniObject::fromString(filePath);
    jboolean ok = QJniObject::callStaticMethod<jboolean>(
        "com/bilidownloader/qt/BiliActivity",
        "installApk", "(Ljava/lang/String;)Z", path.object<jstring>());
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return false;
    }
    return ok;
}

void AndroidUtils::openUrl(const QString &urlText)
{
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid())
        return;
    QJniObject input = QJniObject::fromString(urlText);
    QJniObject uri = QJniObject::callStaticObjectMethod(
        "android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;", input.object());
    if (!uri.isValid())
        return;
    QJniObject action = QJniObject::fromString(QStringLiteral("android.intent.action.VIEW"));
    QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V", action.object());
    intent.callObjectMethod("setData", "(Landroid/net/Uri;)Landroid/content/Intent;", uri.object());
    intent.callObjectMethod("addFlags", "(I)Landroid/content/Intent;", jint(0x10000000));
    QJniEnvironment env;
    context.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object());
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

void AndroidUtils::openBatterySettings()
{
    // 具体跳转逻辑放在 BiliActivity（Java）中，便于按 ROM 逐级回退
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>("com/bilidownloader/qt/BiliActivity",
                                       "openBatterySettings", "()V");
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

bool AndroidUtils::isBatteryOptimizationIgnored()
{
    QJniEnvironment env;
    const bool ignored = QJniObject::callStaticMethod<jboolean>(
        "com/bilidownloader/qt/BiliActivity",
        "isIgnoringBatteryOptimizations", "()Z");
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return false;
    }
    return ignored;
}

void AndroidUtils::startWebLogin()
{
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>("com/bilidownloader/qt/BiliActivity",
                                       "startWebLogin", "()V");
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

void AndroidUtils::startSphLogin()
{
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>("com/bilidownloader/qt/BiliActivity",
                                       "startSphLogin", "()V");
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

QString AndroidUtils::peekSphLoginCookie()
{
    // 只读取，不消费、不关弹窗：登录判定完全交给 Qt 侧的服务端校验
    QJniEnvironment env;
    QJniObject ret = QJniObject::callStaticObjectMethod(
        "com/bilidownloader/qt/BiliActivity", "peekSphLoginCookie",
        "()Ljava/lang/String;");
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return QString();
    }
    if (!ret.isValid())
        return QString();
    const jstring js = static_cast<jstring>(ret.object());
    const char *utf = env->GetStringUTFChars(js, nullptr);
    const QString out = utf ? QString::fromUtf8(utf) : QString();
    if (utf)
        env->ReleaseStringUTFChars(js, utf);
    return out;
}

void AndroidUtils::closeSphLogin()
{
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>("com/bilidownloader/qt/BiliActivity",
                                       "closeSphLogin", "()V");
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

void AndroidUtils::logSph(const QString &message)
{
    QJniEnvironment env;
    QJniObject msg = QJniObject::fromString(message);
    QJniObject::callStaticMethod<void>("com/bilidownloader/qt/BiliActivity", "logSph",
                                       "(Ljava/lang/String;)V", msg.object<jstring>());
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

bool AndroidUtils::sphLoginShowing()
{
    QJniEnvironment env;
    const jboolean r = QJniObject::callStaticMethod<jboolean>(
        "com/bilidownloader/qt/BiliActivity", "sphLoginShowing", "()Z");
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return false;
    }
    return r == JNI_TRUE;
}

QString AndroidUtils::takeSphLoginCookie()
{
    QJniEnvironment env;
    QJniObject cookie = QJniObject::callStaticObjectMethod(
        "com/bilidownloader/qt/BiliActivity",
        "takeSphLoginCookie", "()Ljava/lang/String;");
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return {};
    }
    return cookie.isValid() ? cookie.toString() : QString();
}

QString AndroidUtils::takeWebLoginCookie()
{
    QJniEnvironment env;
    QJniObject cookie = QJniObject::callStaticObjectMethod(
        "com/bilidownloader/qt/BiliActivity",
        "takeLoginCookie", "()Ljava/lang/String;");
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return {};
    }
    return cookie.isValid() ? cookie.toString() : QString();
}

void AndroidUtils::clearWebLoginCookies()
{
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>("com/bilidownloader/qt/BiliActivity",
                                       "clearLoginCookies", "()V");
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

void AndroidUtils::requestStoragePermission()
{
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>("com/bilidownloader/qt/BiliActivity",
                                       "requestStoragePermission", "()V");
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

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

bool AndroidUtils::canDrawOverlays()
{
    QJniEnvironment env;
    const jboolean ok = QJniObject::callStaticMethod<jboolean>(
        "com/bilidownloader/qt/BiliActivity", "canDrawOverlays", "()Z");
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return false;
    }
    return ok;
}

void AndroidUtils::requestOverlayPermission()
{
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>("com/bilidownloader/qt/BiliActivity",
                                       "requestOverlayPermission", "()V");
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

void AndroidUtils::setFloatWindowEnabled(bool enabled)
{
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>("com/bilidownloader/qt/BiliActivity",
                                       "setFloatWindowEnabled", "(Z)V", jboolean(enabled));
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

void AndroidUtils::updateFloatWindow(bool downloading, int percent, int activeCount, int taskCount)
{
    QJniEnvironment env;
    QJniObject::callStaticMethod<void>("com/bilidownloader/qt/BiliActivity",
                                       "updateFloatWindow", "(ZIII)V", jboolean(downloading),
                                       jint(percent), jint(activeCount), jint(taskCount));
    if (env->ExceptionCheck())
        env->ExceptionClear();
}

#endif // Q_OS_ANDROID
