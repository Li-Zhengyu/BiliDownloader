#include "appsettings.h"

#include "appversion.h"

#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QClipboard>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#ifdef Q_OS_ANDROID
#include "androidutils.h"
#endif

namespace {
QSettings settings()
{
    return QSettings(QStringLiteral("BiliDownloader"), QStringLiteral("BiliDownloaderQt"));
}
} // namespace

AppSettings::AppSettings(QObject *parent)
    : QObject(parent)
{
    QSettings s = settings();
    m_outputDir = s.value(QStringLiteral("outputDir"), defaultOutputDir()).toString();
    m_quality = s.value(QStringLiteral("quality"), 80).toInt();
    // 下载内容多选掩码；兼容旧版单选值
    if (s.contains(QStringLiteral("downloadMask"))) {
        m_mode = qBound(0, s.value(QStringLiteral("downloadMask")).toInt(), 15);
    } else {
        switch (s.value(QStringLiteral("mode"), 0).toInt()) {
        case 1: m_mode = 2; break;        // 仅音频
        case 2: m_mode = 4; break;        // 仅字幕
        case 3: m_mode = 1 | 8; break;    // 合集打包
        default: m_mode = 1; break;       // 视频
        }
    }
    m_subtitleLang = s.value(QStringLiteral("subtitleLang")).toString();
    m_maxParallel = qBound(1, s.value(QStringLiteral("maxParallel"), 3).toInt(), 4);
    m_retryCount = qBound(0, s.value(QStringLiteral("retryCount"), 2).toInt(), 3);
    m_themeMode = qBound(0, s.value(QStringLiteral("themeMode"), 1).toInt(), 2);
    m_guideDone = s.value(QStringLiteral("guideDone"), false).toBool();
    m_tourDone = s.value(QStringLiteral("tourDone"), false).toBool();
    m_floatWindow = s.value(QStringLiteral("floatWindow"), false).toBool();
    m_windowWidth = s.value(QStringLiteral("windowWidth"), 0).toInt();
    m_windowHeight = s.value(QStringLiteral("windowHeight"), 0).toInt();
    m_lastSessionJson = s.value(QStringLiteral("lastSession")).toString();
}

AppSettings *AppSettings::instance()
{
    static AppSettings inst;
    return &inst;
}

QString AppSettings::appVersion() const
{
    return QStringLiteral(BILI_APP_VERSION);
}

void AppSettings::setOutputDir(const QString &dir)
{
    const QString value = dir.trimmed();
    if (value.isEmpty() || value == m_outputDir)
        return;
    m_outputDir = value;
    settings().setValue(QStringLiteral("outputDir"), value);
    emit outputDirChanged();
}

void AppSettings::setQuality(int q)
{
    if (q == m_quality)
        return;
    m_quality = q;
    settings().setValue(QStringLiteral("quality"), q);
    emit qualityChanged();
}

void AppSettings::setMode(int m)
{
    m = qBound(0, m, 15);
    if (m == m_mode)
        return;
    m_mode = m;
    settings().setValue(QStringLiteral("downloadMask"), m);
    emit modeChanged();
}

void AppSettings::setSubtitleLang(const QString &lan)
{
    if (lan == m_subtitleLang)
        return;
    m_subtitleLang = lan;
    settings().setValue(QStringLiteral("subtitleLang"), lan);
    emit subtitleLangChanged();
}

void AppSettings::setMaxParallel(int n)
{
    n = qBound(1, n, 4);
    if (n == m_maxParallel)
        return;
    m_maxParallel = n;
    settings().setValue(QStringLiteral("maxParallel"), n);
    emit maxParallelChanged();
}

void AppSettings::setRetryCount(int n)
{
    n = qBound(0, n, 3);
    if (n == m_retryCount)
        return;
    m_retryCount = n;
    settings().setValue(QStringLiteral("retryCount"), n);
    emit retryCountChanged();
}

void AppSettings::setThemeMode(int m)
{
    m = qBound(0, m, 2);
    if (m == m_themeMode)
        return;
    m_themeMode = m;
    settings().setValue(QStringLiteral("themeMode"), m);
    emit themeModeChanged();
}

void AppSettings::setGuideDone(bool done)
{
    if (done == m_guideDone)
        return;
    m_guideDone = done;
    settings().setValue(QStringLiteral("guideDone"), done);
    emit guideDoneChanged();
}

void AppSettings::setTourDone(bool done)
{
    if (done == m_tourDone)
        return;
    m_tourDone = done;
    settings().setValue(QStringLiteral("tourDone"), done);
    emit tourDoneChanged();
}

void AppSettings::setFloatWindow(bool on)
{
    if (on == m_floatWindow)
        return;
    m_floatWindow = on;
    settings().setValue(QStringLiteral("floatWindow"), on);
    emit floatWindowChanged();
#ifdef Q_OS_ANDROID
    AndroidUtils::setFloatWindowEnabled(on);
#endif
}

bool AppSettings::canShowFloatWindow() const
{
#if defined(Q_OS_ANDROID)
    return AndroidUtils::canDrawOverlays();
#else
    return false;
#endif
}

void AppSettings::requestFloatWindowPermission() const
{
#if defined(Q_OS_ANDROID)
    AndroidUtils::requestOverlayPermission();
#endif
}

void AppSettings::saveWindowSize(int w, int h)
{
    w = qBound(400, w, 10000);
    h = qBound(500, h, 10000);
    if (w == m_windowWidth && h == m_windowHeight)
        return;
    m_windowWidth = w;
    m_windowHeight = h;
    QSettings s = settings();
    s.setValue(QStringLiteral("windowWidth"), w);
    s.setValue(QStringLiteral("windowHeight"), h);
    emit windowSizeChanged();
}

void AppSettings::setLastSessionJson(const QString &json)
{
    if (json == m_lastSessionJson)
        return;
    m_lastSessionJson = json;
    QSettings s = settings();
    s.setValue(QStringLiteral("lastSession"), json);
    emit lastSessionJsonChanged();
}

void AppSettings::openUrl(const QString &url) const{
#if defined(Q_OS_ANDROID)
    AndroidUtils::openUrl(url);
#else
    QDesktopServices::openUrl(QUrl(url));
#endif
}

QString AppSettings::defaultOutputDir()
{
#if defined(Q_OS_ANDROID)
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/downloads");
#elif defined(Q_OS_WIN)
    return QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + QStringLiteral("/B站视频");
#else
    return QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + QStringLiteral("/B站视频");
#endif
}

QString AppSettings::displayOutputDir() const
{
#if defined(Q_OS_ANDROID)
    return QStringLiteral("Download/B站视频");
#else
    return m_outputDir;
#endif
}

void AppSettings::openOutputDir() const
{
#if defined(Q_OS_ANDROID)
    AndroidUtils::openDownloadsDir(QStringLiteral("Download/B站视频"));
#else
    QDir().mkpath(m_outputDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_outputDir));
#endif
}

void AppSettings::openBatterySettings() const
{
#if defined(Q_OS_ANDROID)
    AndroidUtils::openBatterySettings();
#endif
}

bool AppSettings::isBatteryUnrestricted() const
{
#if defined(Q_OS_ANDROID)
    return AndroidUtils::isBatteryOptimizationIgnored();
#else
    return true;
#endif
}

QString AppSettings::clipboardText() const
{
    const QClipboard *board = QGuiApplication::clipboard();
    return board ? board->text() : QString();
}

void AppSettings::setAppVisible(bool visible) const
{
#if defined(Q_OS_ANDROID)
    AndroidUtils::setAppVisible(visible);
#endif
}
