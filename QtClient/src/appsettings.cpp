#include "appsettings.h"

#include <QDesktopServices>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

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
    m_mode = s.value(QStringLiteral("mode"), 0).toInt();
    m_maxParallel = qBound(1, s.value(QStringLiteral("maxParallel"), 3).toInt(), 4);
}

AppSettings *AppSettings::instance()
{
    static AppSettings inst;
    return &inst;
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
    if (m == m_mode)
        return;
    m_mode = m;
    settings().setValue(QStringLiteral("mode"), m);
    emit modeChanged();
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
    QDir().mkpath(m_outputDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_outputDir));
}
