#include "downloadmanager.h"

#include "appsettings.h"
#include "biliclient.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#ifdef Q_OS_ANDROID
#include "androidutils.h"
#endif

namespace {

QString uniquePath(const QString &dir, const QString &base, const QString &ext)
{
    QString path = dir + QLatin1Char('/') + base + ext;
    int i = 2;
    while (QFile::exists(path) && i < 500)
        path = dir + QLatin1Char('/') + base + QStringLiteral(" (%1)").arg(i++) + ext;
    return path;
}

QString srtTime(double seconds)
{
    if (seconds < 0)
        seconds = 0;
    const int total = static_cast<int>(seconds * 1000.0 + 0.5);
    const int ms = total % 1000;
    const int s = total / 1000 % 60;
    const int m = total / 60000 % 60;
    const int h = total / 3600000;
    return QStringLiteral("%1:%2:%3,%4")
        .arg(h, 2, 10, QLatin1Char('0'))
        .arg(m, 2, 10, QLatin1Char('0'))
        .arg(s, 2, 10, QLatin1Char('0'))
        .arg(ms, 3, 10, QLatin1Char('0'));
}

QString jsonToSrt(const QByteArray &json)
{
    const QJsonArray body = QJsonDocument::fromJson(json).object().value(QStringLiteral("body")).toArray();
    QString out;
    int index = 1;
    for (const QJsonValue &v : body) {
        const QJsonObject item = v.toObject();
        const QString text = item.value(QStringLiteral("content")).toString().trimmed();
        if (text.isEmpty())
            continue;
        out += QString::number(index++) + QLatin1Char('\n');
        out += srtTime(item.value(QStringLiteral("from")).toDouble())
               + QStringLiteral(" --> ")
               + srtTime(item.value(QStringLiteral("to")).toDouble()) + QLatin1Char('\n');
        out += text + QStringLiteral("\n\n");
    }
    return out;
}

bool isPcdn(const QString &url)
{
    const QUrl u(url);
    const int port = u.port();
    return port != -1 && port != 80 && port != 443;
}

double bandwidthOf(const QVariantMap &m)
{
    return m.value(QStringLiteral("bandwidth")).toDouble();
}

} // namespace

QString DownloadManager::Task::displayTitle() const
{
    QString base = title.trimmed();
    const QString p = part.trimmed();
    if (!p.isEmpty() && p != base)
        base += QStringLiteral(" - ") + p;
    if (mode == 1)
        base += QStringLiteral(" · 音频");
    else if (mode == 2)
        base += QStringLiteral(" · 字幕");
    return base;
}

DownloadManager::DownloadManager(QObject *parent)
    : QAbstractListModel(parent)
    , m_nam(new QNetworkAccessManager(this))
{
    restoreHistory();
    restoreQueue();
#ifdef Q_OS_ANDROID
    // Android 10 及以下写公共下载目录需要存储权限，首次启动时申请
    AndroidUtils::requestStoragePermission();
#endif
    // 任务数量变化时同步后台常驻服务
    connect(this, &DownloadManager::countsChanged, this, [this] { updateNotification(); });
#ifdef Q_OS_ANDROID
    // 开关状态持久化在 AppSettings，启动时同步给 Java 侧
    AndroidUtils::setFloatWindowEnabled(AppSettings::instance()->floatWindow());
#endif
    updateNotification();
}

void DownloadManager::restoreHistory()
{
    QSettings s(QStringLiteral("BiliDownloader"), QStringLiteral("BiliDownloaderQt"));
    const QJsonArray arr = QJsonDocument::fromJson(
        s.value(QStringLiteral("downloadHistory")).toByteArray()).array();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        const QString output = o.value(QStringLiteral("output")).toString();
        if (output.isEmpty())
            continue;
        Task t;
        t.id = QStringLiteral("h%1").arg(++m_sequence);
        t.bvid = o.value(QStringLiteral("bvid")).toString();
        t.cid = o.value(QStringLiteral("cid")).toVariant().toLongLong();
        t.title = o.value(QStringLiteral("title")).toString();
        t.part = o.value(QStringLiteral("part")).toString();
        t.output = output;
        t.state = Done;
        t.progress = 1.0;
        t.step = QStringLiteral("已完成");
        m_tasks.append(t);
    }
}

void DownloadManager::persistHistory()
{
    QJsonArray arr;
    for (const Task &t : m_tasks) {
        if (t.state != Done || t.output.isEmpty())
            continue;
        QJsonObject o;
        o[QStringLiteral("title")] = t.title;
        o[QStringLiteral("part")] = t.part;
        o[QStringLiteral("bvid")] = t.bvid;
        o[QStringLiteral("cid")] = QString::number(t.cid);
        o[QStringLiteral("output")] = t.output;
        arr.append(o);
    }
    // 只保留最近 60 条
    while (arr.size() > 60)
        arr.removeFirst();
    QSettings s(QStringLiteral("BiliDownloader"), QStringLiteral("BiliDownloaderQt"));
    s.setValue(QStringLiteral("downloadHistory"), QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

/// 未完成任务快照：进程被系统回收后据此重建队列（重启时不再自动开跑，等用户点继续）
void DownloadManager::persistQueue()
{
    QJsonArray arr;
    for (const Task &t : m_tasks) {
        if (t.state == Done || t.state == Canceled)
            continue;
        // 没拿到 cid 的历史占位任务不参与恢复；直链任务（视频号）本就没有 cid
        if (t.cid <= 0 && t.mode != 2 && t.directUrl.isEmpty())
            continue;
        QJsonObject o;
        o[QStringLiteral("bvid")] = t.bvid;
        o[QStringLiteral("cid")] = QString::number(t.cid);
        o[QStringLiteral("title")] = t.title;
        o[QStringLiteral("part")] = t.part;
        o[QStringLiteral("mode")] = t.mode;
        o[QStringLiteral("pack")] = t.pack;
        o[QStringLiteral("subtitleLang")] = t.subtitleLang;
        // 恢复后一律回到「已暂停」，避免重启瞬间抢占带宽把上次的临时文件搞乱
        o[QStringLiteral("progress")] = t.progress;
        o[QStringLiteral("step")] = t.state == Failed ? t.step : QStringLiteral("已暂停");
        o[QStringLiteral("error")] = t.error;
        o[QStringLiteral("state")] = t.state;
        // 续传关键：临时目录与目标文件路径，恢复后能接着上次的进度写
        o[QStringLiteral("workFile")] = t.workFile;
        o[QStringLiteral("tmpDir")] = t.tmpDir;
        // 直链任务恢复后要能继续下载，必须把地址与平台一起存下来
        if (!t.directUrl.isEmpty()) {
            o[QStringLiteral("directUrl")] = t.directUrl;
            o[QStringLiteral("directReferer")] = t.directReferer;
            o[QStringLiteral("platform")] = t.platform;
        }
        if (!t.workFile.isEmpty() && QFileInfo::exists(t.workFile))
            o[QStringLiteral("writtenBytes")] = QFileInfo(t.workFile).size();
        arr.append(o);
    }
    QSettings s(QStringLiteral("BiliDownloader"), QStringLiteral("BiliDownloaderQt"));
    if (arr.isEmpty())
        s.remove(QStringLiteral("pendingQueue"));
    else
        s.setValue(QStringLiteral("pendingQueue"), QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

void DownloadManager::clearPersistedQueue()
{
    QSettings s(QStringLiteral("BiliDownloader"), QStringLiteral("BiliDownloaderQt"));
    s.remove(QStringLiteral("pendingQueue"));
}

bool DownloadManager::hasRestorableTasks() const
{
    QSettings s(QStringLiteral("BiliDownloader"), QStringLiteral("BiliDownloaderQt"));
    const QJsonArray arr = QJsonDocument::fromJson(
        s.value(QStringLiteral("pendingQueue")).toByteArray()).array();
    return !arr.isEmpty();
}

int DownloadManager::restorableCount() const
{
    QSettings s(QStringLiteral("BiliDownloader"), QStringLiteral("BiliDownloaderQt"));
    return QJsonDocument::fromJson(
        s.value(QStringLiteral("pendingQueue")).toByteArray()).array().size();
}

bool DownloadManager::restoreQueue()
{
    QSettings s(QStringLiteral("BiliDownloader"), QStringLiteral("BiliDownloaderQt"));
    const QJsonArray arr = QJsonDocument::fromJson(
        s.value(QStringLiteral("pendingQueue")).toByteArray()).array();
    if (arr.isEmpty())
        return false;

    const int first = m_tasks.size();
    QList<Task> restored;
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        Task t;
        t.id = QStringLiteral("r%1").arg(++m_sequence);
        t.bvid = o.value(QStringLiteral("bvid")).toString();
        t.cid = o.value(QStringLiteral("cid")).toVariant().toLongLong();
        t.title = o.value(QStringLiteral("title")).toString();
        t.part = o.value(QStringLiteral("part")).toString();
        t.mode = o.value(QStringLiteral("mode")).toInt();
        t.pack = o.value(QStringLiteral("pack")).toBool();
        t.subtitleLang = o.value(QStringLiteral("subtitleLang")).toString();
        // 直链任务（视频号）恢复：带上地址、Referer 与平台标识
        t.directUrl = o.value(QStringLiteral("directUrl")).toString();
        t.directReferer = o.value(QStringLiteral("directReferer")).toString();
        t.platform = o.value(QStringLiteral("platform")).toString();
        if (t.bvid.isEmpty() || t.title.isEmpty())
            continue;
        const int savedState = o.value(QStringLiteral("state")).toInt(Waiting);
        const bool wasFailed = savedState == Failed;
        t.state = wasFailed ? Failed : Paused;
        t.progress = o.value(QStringLiteral("progress")).toDouble();
        t.step = o.value(QStringLiteral("step")).toString();
        if (t.step.isEmpty())
            t.step = wasFailed ? QStringLiteral("失败") : QStringLiteral("已暂停");
        t.error = o.value(QStringLiteral("error")).toString();
        // 临时目录还在就复用，续传才能接上已写入的部分
        const QString workFile = o.value(QStringLiteral("workFile")).toString();
        const QString tmpDir = o.value(QStringLiteral("tmpDir")).toString();
        const qint64 written = o.value(QStringLiteral("writtenBytes")).toVariant().toLongLong();
        if (!workFile.isEmpty() && QFileInfo::exists(workFile) && written > 0) {
            t.workFile = workFile;
            t.progress = o.value(QStringLiteral("progress")).toDouble();
            t.bytes = written;
        }
        if (!tmpDir.isEmpty() && QDir(tmpDir).exists())
            t.tmpDir = tmpDir;
        restored.append(t);
    }
    if (restored.isEmpty())
        return false;

    beginInsertRows(QModelIndex(), first, first + restored.size() - 1);
    for (const Task &t : restored)
        m_tasks.append(t);
    endInsertRows();
    m_restoredCount = restored.size();
    // 消费掉快照：之后的 persistQueue 会按内存中的真实队列重写，
    // 避免同一批任务被反复恢复
    clearPersistedQueue();
    emit countsChanged();
    updateNotification();
    return true;
}

DownloadManager *DownloadManager::instance()
{
    static DownloadManager inst;
    return &inst;
}

int DownloadManager::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_tasks.size();
}

QVariant DownloadManager::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tasks.size())
        return {};
    const Task &t = m_tasks.at(index.row());
    switch (role) {
    case IdRole:
        return t.id;
    case TitleRole:
        return t.displayTitle();
    case StateRole:
        return t.state;
    case StateTextRole: {
        switch (t.state) {
        case Waiting:
            return QStringLiteral("等待中");
        case Running:
            return QStringLiteral("%1%").arg(int(t.progress * 100));
        case Done:
            return QStringLiteral("已完成");
        case Failed:
            return QStringLiteral("失败");
        case Canceled:
            return QStringLiteral("已取消");
        case Paused:
            return QStringLiteral("已暂停");
        }
        return QString();
    }
    case ProgressRole:
        return t.progress;
    case SpeedRole:
        if (t.state == Running && t.speedMBs > 0.01)
            return QStringLiteral("%1 MB/s").arg(t.speedMBs, 0, 'f', 2);
        return QString();
    case StepRole:
        return t.step;
    case ErrorRole:
        return t.error;
    case OutputRole:
        return t.output;
    case ModeRole:
        return t.mode;
    case EtaRole: {
        if (t.state != Running || t.totalBytes <= 0 || t.bytes >= t.totalBytes)
            return QString();
        const double speed = t.speedMBs * 1024.0 * 1024.0;
        if (speed < 1024.0)
            return QString();
        const int secs = static_cast<int>((t.totalBytes - t.bytes) / speed);
        if (secs <= 0 || secs > 86400)
            return QString();
        if (secs >= 3600)
            return QStringLiteral("剩余 %1 小时 %2 分").arg(secs / 3600).arg(secs % 3600 / 60);
        if (secs >= 60)
            return QStringLiteral("剩余 %1 分 %2 秒").arg(secs / 60).arg(secs % 60);
        return QStringLiteral("剩余 %1 秒").arg(secs);
    }
    case GroupRole:
        return t.title;
    }
    return {};
}

QHash<int, QByteArray> DownloadManager::roleNames() const
{
    return {
        {IdRole, "taskId"},
        {TitleRole, "title"},
        {StateRole, "taskState"},
        {StateTextRole, "stateText"},
        {ProgressRole, "progress"},
        {SpeedRole, "speedText"},
        {StepRole, "step"},
        {ErrorRole, "error"},
        {OutputRole, "outputPath"},
        {ModeRole, "mode"},
        {EtaRole, "etaText"},
        {GroupRole, "groupTitle"},
    };
}

int DownloadManager::runningCount() const
{
    int n = 0;
    for (const Task &t : m_tasks)
        if (t.state == Running)
            ++n;
    return n;
}

int DownloadManager::activeCount() const
{
    int n = 0;
    for (const Task &t : m_tasks)
        if (t.state == Waiting || t.state == Running)
            ++n;
    return n;
}

int DownloadManager::finishedCount() const
{
    int n = 0;
    for (const Task &t : m_tasks)
        if (t.state == Done)
            ++n;
    return n;
}

int DownloadManager::pausedCount() const
{
    int n = 0;
    for (const Task &t : m_tasks)
        if (t.state == Paused)
            ++n;
    return n;
}

int DownloadManager::failedCount() const
{
    int n = 0;
    for (const Task &t : m_tasks)
        if (t.state == Failed)
            ++n;
    return n;
}

int DownloadManager::endedCount() const
{
    int n = 0;
    for (const Task &t : m_tasks)
        if (t.state == Done || t.state == Failed || t.state == Canceled)
            ++n;
    return n;
}

QString DownloadManager::localOutputDir() const
{
    return stagingDir();
}

QVariantMap DownloadManager::groupStats() const
{
    QVariantMap out;
    for (const Task &t : m_tasks) {
        QVariantMap g = out.value(t.title).toMap();
        g[QStringLiteral("total")] = g.value(QStringLiteral("total"), 0).toInt() + 1;
        if (t.state == Done)
            g[QStringLiteral("done")] = g.value(QStringLiteral("done"), 0).toInt() + 1;
        if (t.state == Failed)
            g[QStringLiteral("failed")] = g.value(QStringLiteral("failed"), 0).toInt() + 1;
        out[t.title] = g;
    }
    return out;
}

bool DownloadManager::isDownloaded(const QString &bvid, qint64 cid, const QString &part) const
{
    const QString targetPart = part.trimmed();
    for (const Task &t : m_tasks) {
        if (t.state != Done || t.mode == 2)
            continue;
        if (cid > 0 && t.cid == cid)
            return true;
        if (!bvid.isEmpty() && t.bvid == bvid) {
            if (targetPart.isEmpty() || t.part.trimmed() == targetPart)
                return true;
        }
    }
    return false;
}

int DownloadManager::rowOf(const QString &id) const
{
    for (int i = 0; i < m_tasks.size(); ++i)
        if (m_tasks.at(i).id == id)
            return i;
    return -1;
}

QString DownloadManager::stagingDir() const
{
#ifdef Q_OS_ANDROID
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                  + QStringLiteral("/downloads");
#else
    QString dir = AppSettings::instance()->outputDir();
#endif
    QDir().mkpath(dir);
    return dir;
}

QString DownloadManager::sanitize(const QString &name)
{
    QString out = name;
    static const QString invalid = QStringLiteral("\\/:*?\"<>|\r\n\t");
    for (const QChar &c : invalid)
        out.replace(c, QLatin1Char('_'));
    out = out.simplified();
    if (out.size() > 110)
        out = out.left(110);
    if (out.isEmpty())
        out = QStringLiteral("video");
    return out;
}

QString DownloadManager::ffmpegPath()
{
#ifdef Q_OS_ANDROID
    return {};
#else
    const QString found = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (!found.isEmpty())
        return found;
    const QStringList candidates = {
        qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/BiliDownloader/ffmpeg/ffmpeg.exe"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/ffmpeg.exe"),
        QStringLiteral("C:/ffmpeg/bin/ffmpeg.exe"),
    };
    for (const QString &c : candidates)
        if (QFileInfo::exists(c))
            return c;
    return {};
#endif
}

QVariantMap DownloadManager::pickStream(const QVariantList &list, bool audio)
{
    if (list.isEmpty())
        return {};
    QVariantMap best;
    double bestScore = -1;
    for (const QVariant &v : list) {
        const QVariantMap m = v.toMap();
        const QString url = m.value(QStringLiteral("url")).toString();
        if (url.isEmpty())
            continue;
        double score = 1.0;
        if (isPcdn(url))
            score -= 0.9;
        if (url.contains(QStringLiteral("upos-sz")))
            score += 0.5;
        if (audio) {
            score += bandwidthOf(m) / 1e7;
        } else {
            const QString codecs = m.value(QStringLiteral("codecs")).toString();
            if (codecs.contains(QStringLiteral("avc1")))
                score += 0.4;
            score += m.value(QStringLiteral("height")).toInt() / 10000.0;
        }
        if (score > bestScore) {
            bestScore = score;
            best = m;
        }
    }
    return best;
}

void DownloadManager::enqueue(const QVariantMap &info, const QVariantList &pages, int mode,
                              const QString &subtitleLang)
{
    if (pages.isEmpty())
        return;

#ifdef Q_OS_ANDROID
    // 用户可能拒绝过权限，开始下载时再提醒一次（已授权则为空操作）
    AndroidUtils::requestStoragePermission();
#endif

    // mode 为多选位掩码：1 视频 2 音频 4 字幕 8 合集打包
    bool wantVideo = (mode & 1) != 0;
    const bool wantAudio = (mode & 2) != 0;
    const bool wantSub = (mode & 4) != 0;
    const bool pack = (mode & 8) != 0;
    if (!wantVideo && !wantAudio && !wantSub)
        wantVideo = true;

    QList<int> modes;
    if (wantVideo)
        modes.append(0);
    if (wantAudio)
        modes.append(1);
    if (wantSub)
        modes.append(2);

    const QString title = info.value(QStringLiteral("title")).toString();
    const QString infoBvid = info.value(QStringLiteral("bvid")).toString();
    const QString platform = info.value(QStringLiteral("platform")).toString();
    const QString directUrl = info.value(QStringLiteral("directUrl")).toString();
    const bool many = pages.size() > 1;

    const int first = m_tasks.size();
    const int addCount = pages.size() * modes.size();
    beginInsertRows(QModelIndex(), first, first + addCount - 1);
    for (const QVariant &v : pages) {
        const QVariantMap p = v.toMap();
        for (int tm : modes) {
            Task t;
            t.id = QStringLiteral("%1-%2").arg(++m_sequence).arg(QDateTime::currentMSecsSinceEpoch() % 100000);
            t.bvid = p.value(QStringLiteral("bvid")).toString();
            if (t.bvid.isEmpty())
                t.bvid = infoBvid;
            t.cid = p.value(QStringLiteral("cid")).toLongLong();
            t.title = title;
            t.part = many ? p.value(QStringLiteral("part")).toString() : QString();
            t.mode = tm;
            t.subtitleLang = subtitleLang;
            t.pack = pack;
            t.platform = platform;
            // 视频号这类直链源：不走 B站取流，直接下载给到的地址
            if (platform == QStringLiteral("sph") && !directUrl.isEmpty() && tm == 0) {
                t.directUrl = directUrl;
                t.directReferer = QStringLiteral("https://channels.weixin.qq.com/");
            }
            t.state = Waiting;
            t.step = QStringLiteral("等待中");
            m_tasks.append(t);
        }
    }
    endInsertRows();
    emit countsChanged();
    persistQueue();
    pump();
}

void DownloadManager::pump()
{
    const int maxParallel = AppSettings::instance()->maxParallel();
    while (runningCount() < maxParallel) {
        int next = -1;
        for (int i = 0; i < m_tasks.size(); ++i) {
            if (m_tasks.at(i).state == Waiting) {
                next = i;
                break;
            }
        }
        if (next < 0)
            break;
        startTask(next);
    }
#ifdef Q_OS_ANDROID
    AndroidUtils::setKeepAwake(activeCount() > 0);
    updateNotification();
#endif
}

void DownloadManager::startTask(int row)
{
    Task &t = m_tasks[row];
    t.state = Running;
    t.progress = 0;
    t.bytes = 0;
    t.totalBytes = 0;
    t.lastBytes = 0;
    t.lastTick = 0;
    t.speedMBs = 0;
    t.error.clear();
    t.output.clear();
    t.step = QStringLiteral("获取播放地址");
    t.tmpDir = stagingDir() + QStringLiteral("/.tmp_") + t.id;
    QDir().mkpath(t.tmpDir);

    emit dataChanged(index(row), index(row));
    emit countsChanged();

    const QString id = t.id;
    const int qn = AppSettings::instance()->quality();
    const bool audioOnly = t.mode == 1;

    // 直链任务（视频号）：不走 B站取流，直接下载解析出的地址
    if (!t.directUrl.isEmpty() && t.mode == 0) {
        QString dest = m_tasks[row].workFile;
        if (dest.isEmpty()) {
            const QString baseName = sanitize(
                m_tasks[row].title.isEmpty() ? QStringLiteral("视频号视频") : m_tasks[row].title);
            dest = uniquePath(stagingDir(), baseName, QStringLiteral(".mp4"));
            m_tasks[row].workFile = dest;
        }
        setTaskState(id, Running, QStringLiteral("下载视频"));
        const QString referer = t.directReferer;
        downloadFile(id, t.directUrl, dest, 0.0, 1.0, 0,
                     [this, id, dest, referer](bool ok, const QString &err) {
            if (ok)
                publishAndFinish(id, dest);
            else
                failTask(id, err);
        });
        return;
    }

    if (t.mode == 2) {
        BiliClient::instance()->fetchSubtitles(t.bvid, t.cid, [this, id](bool ok, const QVariantList &list, const QString &err) {
            handleSubtitles(id, ok, list, err);
        });
        return;
    }

#ifdef Q_OS_ANDROID
    const bool preferSingle = true;
#else
    const bool preferSingle = false;
#endif

    BiliClient::instance()->fetchPlayUrl(t.bvid, t.cid, qn, audioOnly, preferSingle,
                                         [this, id](bool ok, const QVariantMap &data, const QString &err) {
        handlePlayUrl(id, ok, data, err);
    });
}

void DownloadManager::setTaskState(const QString &id, int state, const QString &step)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    Task &t = m_tasks[row];
    t.state = state;
    if (!step.isNull())
        t.step = step;
    emit dataChanged(index(row), index(row));
    emit countsChanged();
    persistQueue();
}

void DownloadManager::handlePlayUrl(const QString &id, bool ok, const QVariantMap &data, const QString &error)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    if (m_tasks.at(row).state != Running)
        return;
    if (!ok) {
        failTask(id, error);
        return;
    }

    const Task t = m_tasks.at(row);
    const QString baseName = sanitize(t.displayTitle());

    if (t.mode == 1) {
        const QVariantMap audio = pickStream(data.value(QStringLiteral("audio")).toList(), true);
        if (audio.isEmpty()) {
            failTask(id, QStringLiteral("未获取到音频流"));
            return;
        }
        QString dest = m_tasks[row].workFile;
        if (dest.isEmpty()) {
            dest = uniquePath(stagingDir(), baseName, QStringLiteral(".m4a"));
            m_tasks[row].workFile = dest;
        }
        setTaskState(id, Running, QStringLiteral("下载音频"));
        downloadFile(id, audio.value(QStringLiteral("url")).toString(), dest, 0.0, 1.0, 0,
                     [this, id, dest](bool ok2, const QString &err2) {
            if (ok2)
                publishAndFinish(id, dest);
            else
                failTask(id, err2);
        });
        return;
    }

    const QString durl = data.value(QStringLiteral("durl")).toString();
    const QString outDir = stagingDir();
    if (!durl.isEmpty()) {
        QString dest = m_tasks[row].workFile;
        if (dest.isEmpty()) {
            dest = uniquePath(outDir, baseName, QStringLiteral(".mp4"));
            m_tasks[row].workFile = dest;
        }
        setTaskState(id, Running, QStringLiteral("下载视频"));
        downloadFile(id, durl, dest, 0.0, 1.0, 0, [this, id, dest](bool ok2, const QString &err2) {
            if (ok2)
                publishAndFinish(id, dest);
            else
                failTask(id, err2);
        });
        return;
    }

    const QVariantMap video = pickStream(data.value(QStringLiteral("video")).toList(), false);
    const QVariantMap audio = pickStream(data.value(QStringLiteral("audio")).toList(), true);
    if (video.isEmpty() || audio.isEmpty()) {
        failTask(id, QStringLiteral("未获取到可用音视频流"));
        return;
    }
    if (ffmpegPath().isEmpty()) {
        failTask(id, QStringLiteral("该画质需要音视频合流，但未找到 ffmpeg。请改用 1080P 单文件下载或安装 ffmpeg。"));
        return;
    }

    const QString vPath = t.tmpDir + QStringLiteral("/video.m4s");
    const QString aPath = t.tmpDir + QStringLiteral("/audio.m4s");
    setTaskState(id, Running, QStringLiteral("下载视频流"));
    downloadFile(id, video.value(QStringLiteral("url")).toString(), vPath, 0.0, 0.7, 0,
                 [this, id, aPath, audio](bool okV, const QString &errV) {
        if (!okV) {
            failTask(id, errV);
            return;
        }
        setTaskState(id, Running, QStringLiteral("下载音频流"));
        downloadFile(id, audio.value(QStringLiteral("url")).toString(), aPath, 0.7, 0.95, 0,
                     [this, id](bool okA, const QString &errA) {
            if (!okA) {
                failTask(id, errA);
                return;
            }
            const int rowNow = rowOf(id);
            if (rowNow < 0)
                return;
            const Task cur = m_tasks.at(rowNow);
            mergeFiles(id, cur.tmpDir + QStringLiteral("/video.m4s"),
                       cur.tmpDir + QStringLiteral("/audio.m4s"));
        });
    });
}

void DownloadManager::handleSubtitles(const QString &id, bool ok, const QVariantList &list, const QString &error)
{
    const int row = rowOf(id);
    if (row < 0 || m_tasks.at(row).state != Running)
        return;
    if (!ok) {
        failTask(id, error);
        return;
    }
    // 该分P没有任何字幕：跳过，不生成字幕文件
    if (list.isEmpty()) {
        skipTask(id, QStringLiteral("无可用字幕"));
        return;
    }

    auto isAiSub = [](const QVariantMap &m) {
        const QString lan = m.value(QStringLiteral("lan")).toString();
        const QString doc = m.value(QStringLiteral("lanDoc")).toString();
        return lan.startsWith(QStringLiteral("ai-")) || doc.contains(QStringLiteral("自动生成"))
               || doc.contains(QStringLiteral("AI"));
    };
    // 语言族：ai-en / en-US 都归为 en
    auto familyOf = [](const QString &lan) {
        QString code = lan;
        if (code.startsWith(QStringLiteral("ai-")))
            code = code.mid(3);
        return code.section(QLatin1Char('-'), 0, 0);
    };

    // 用户选中的语言优先；其他分P没有时自动换成相近语言，再退回中文默认优先级
    const QString want = m_tasks.at(row).subtitleLang;
    auto scoreOf = [&](const QVariantMap &m) {
        const QString lan = m.value(QStringLiteral("lan")).toString();
        const bool ai = isAiSub(m);
        int score = 10;
        if (lan == QStringLiteral("zh-Hans") || lan == QStringLiteral("zh-CN"))
            score = ai ? 20 : 40;
        else if (lan.startsWith(QStringLiteral("ai-zh")))
            score = 35;
        else if (lan.startsWith(QStringLiteral("zh")))
            score = ai ? 20 : 30;
        else if (ai)
            score = 20;
        else
            score = 12;
        if (!want.isEmpty()) {
            if (lan == want) {
                score = 100;
            } else if (familyOf(lan) == familyOf(want)) {
                const bool wantAi = want.startsWith(QStringLiteral("ai-"));
                score = qMax(score, ai == wantAi ? 85 : 78);
            }
        }
        return score;
    };

    QVariantMap chosen;
    int bestScore = -1;
    for (const QVariant &v : list) {
        const QVariantMap m = v.toMap();
        const int score = scoreOf(m);
        if (score > bestScore) {
            bestScore = score;
            chosen = m;
        }
    }

    const Task t = m_tasks.at(row);
    const QString baseName = sanitize(t.displayTitle());
    const QString jsonPath = t.tmpDir + QStringLiteral("/subtitle.json");
    setTaskState(id, Running, QStringLiteral("下载字幕"));
    downloadFile(id, chosen.value(QStringLiteral("url")).toString(), jsonPath, 0.0, 0.9, 0,
                 [this, id, jsonPath, baseName](bool ok2, const QString &err2) {
        if (!ok2) {
            failTask(id, err2);
            return;
        }
        QFile f(jsonPath);
        if (!f.open(QIODevice::ReadOnly)) {
            failTask(id, QStringLiteral("读取字幕失败"));
            return;
        }
        const QString srt = jsonToSrt(f.readAll());
        f.close();
        if (srt.isEmpty()) {
            failTask(id, QStringLiteral("字幕内容为空"));
            return;
        }
        const QString dest = uniquePath(stagingDir(), baseName, QStringLiteral(".srt"));
        QFile out(dest);
        if (!out.open(QIODevice::WriteOnly)) {
            failTask(id, QStringLiteral("无法写入字幕文件"));
            return;
        }
        out.write(srt.toUtf8());
        out.close();
        QFile::remove(jsonPath);
        publishAndFinish(id, dest);
    });
}

void DownloadManager::downloadFile(const QString &id, const QString &url, const QString &dest,
                                   double lo, double hi, int attempt,
                                   std::function<void(bool, QString)> done)
{
    const int row = rowOf(id);
    if (row < 0) {
        done(false, QStringLiteral("任务不存在"));
        return;
    }
    const int maxAttempts = AppSettings::instance()->retryCount();
    if (m_tasks.at(row).state != Running) {
        done(false, QStringLiteral("已中断"));
        return;
    }

    QDir().mkpath(QFileInfo(dest).absolutePath());
    auto *file = new QFile(dest);
    qint64 resumeAt = file->exists() ? file->size() : 0;
    if (resumeAt > 0 && attempt > maxAttempts) {
        file->remove();
        resumeAt = 0;
    }
    if (!file->open(resumeAt > 0 ? QIODevice::Append : QIODevice::WriteOnly)) {
        delete file;
        done(false, QStringLiteral("无法写入文件：%1").arg(dest));
        return;
    }

    QNetworkRequest req{QUrl(url)};
    req.setRawHeader("User-Agent", BiliClient::userAgent().toUtf8());
    // 直链源（如视频号 CDN）需要自己的 Referer；B站接口用固定 Referer
    QString taskReferer;
    if (const int r = rowOf(id); r >= 0)
        taskReferer = m_tasks.at(r).directReferer;
    req.setRawHeader("Referer",
                     (taskReferer.isEmpty() ? BiliClient::referer() : taskReferer).toUtf8());
    req.setRawHeader("Cookie", BiliClient::instance()->cookieHeader().toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    if (resumeAt > 0)
        req.setRawHeader("Range", "bytes=" + QByteArray::number(resumeAt) + "-");

    QNetworkReply *reply = m_nam->get(req);
    m_replies.insert(id, reply);

    connect(reply, &QNetworkReply::readyRead, this, [reply, file] {
        file->write(reply->readAll());
    });
    connect(reply, &QNetworkReply::downloadProgress, this,
            [this, id, lo, hi, resumeAt](qint64 received, qint64 total) {
        setProgress(id, lo, hi, resumeAt + received, total > 0 ? total + resumeAt : 0);
    });
    connect(reply, &QNetworkReply::finished, this,
            [this, id, url, dest, lo, hi, attempt, maxAttempts, reply, file, resumeAt, done]() mutable {
        m_replies.remove(id);
        file->write(reply->readAll());
        file->flush();
        const qint64 written = file->size();
        file->close();
        delete file;

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool netOk = reply->error() == QNetworkReply::NoError;
        const QString netError = reply->errorString();
        reply->deleteLater();

        const int rowNow = rowOf(id);
        if (rowNow < 0)
            return;
        {
            const int st = m_tasks.at(rowNow).state;
            if (st != Running) {
                done(false, st == Paused ? QStringLiteral("已暂停") : QStringLiteral("已中断"));
                return;
            }
        }

        const bool httpOk = status == 0 || status == 200 || status == 206;
        if (netOk && httpOk) {
            if (resumeAt > 0 && status == 200) {
                // 服务器忽略了 Range，已追加的内容作废，重新下载
                QFile::remove(dest);
                if (attempt < maxAttempts) {
                    QTimer::singleShot(200, this, [this, id, url, dest, lo, hi, attempt, done] {
                        downloadFile(id, url, dest, lo, hi, attempt + 1, done);
                    });
                } else {
                    done(false, QStringLiteral("断点续传失败"));
                }
                return;
            }
            if (written <= 0) {
                done(false, QStringLiteral("下载内容为空"));
                return;
            }
            // 校验完整性：网络中途断开时服务器也可能返回成功，需按期望大小校验
            const qint64 expected = m_tasks.at(rowNow).totalBytes;
            if (expected > 0 && written < expected) {
                if (attempt < maxAttempts) {
                    QTimer::singleShot(300, this, [this, id, url, dest, lo, hi, attempt, done] {
                        downloadFile(id, url, dest, lo, hi, attempt + 1, done);
                    });
                } else {
                    done(false, QStringLiteral("下载不完整（已下载 %1 / %2 字节）")
                                   .arg(written).arg(expected));
                }
                return;
            }
            done(true, QString());
            return;
        }

        if (attempt < maxAttempts) {
            QTimer::singleShot(1200, this, [this, id, url, dest, lo, hi, attempt, done] {
                downloadFile(id, url, dest, lo, hi, attempt + 1, done);
            });
            return;
        }
        done(false, netOk ? QStringLiteral("下载失败（HTTP %1）").arg(status) : netError);
    });
}

void DownloadManager::setProgress(const QString &id, double lo, double hi, qint64 bytes, qint64 total)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    Task &t = m_tasks[row];
    if (t.state != Running)
        return;

    const double frac = total > 0 ? qBound(0.0, double(bytes) / double(total), 1.0) : 0.0;
    t.progress = lo + (hi - lo) * frac;
    t.bytes = bytes;
    t.totalBytes = total;

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (t.lastTick == 0) {
        t.lastTick = now;
        t.lastBytes = bytes;
    } else if (now - t.lastTick >= 600) {
        const double dt = (now - t.lastTick) / 1000.0;
        const double deltaMB = double(bytes - t.lastBytes) / (1024.0 * 1024.0);
        if (dt > 0)
            t.speedMBs = qMax(0.0, deltaMB / dt);
        t.lastTick = now;
        t.lastBytes = bytes;
    }
    emit dataChanged(index(row), index(row), {ProgressRole, SpeedRole, StateTextRole, EtaRole});

#ifdef Q_OS_ANDROID
    // 通知栏进度：约 1 秒更新一次，避免打扰
    if (now - m_lastNotifTick >= 1000) {
        m_lastNotifTick = now;
        updateNotification();
    }
#endif
}

void DownloadManager::updateNotification()
{
#ifdef Q_OS_ANDROID
    const int active = activeCount();
    const int tasks = taskCount();
    if (active == 0) {
        AndroidUtils::updateBackgroundService(false, 0, 0, tasks);
        AndroidUtils::updateFloatWindow(false, 0, 0, tasks);
        return;
    }
    double sum = 0;
    for (const Task &t : m_tasks) {
        if (t.state == Running || t.state == Paused)
            sum += t.progress;
    }
    const int percent = qBound(0, int(sum / active * 100.0), 100);
    AndroidUtils::updateBackgroundService(true, percent, active, tasks);
    // 悬浮窗只在用户开启且前台/后台都跟随显示，方便切出去看进度
    AndroidUtils::updateFloatWindow(runningCount() > 0, percent, active, tasks);
#endif
}

void DownloadManager::mergeFiles(const QString &id, const QString &vPath, const QString &aPath)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    const QString exe = ffmpegPath();
    if (exe.isEmpty()) {
        failTask(id, QStringLiteral("未找到 ffmpeg，无法合流"));
        return;
    }

    setTaskState(id, Running, QStringLiteral("合并音视频"));
    const Task t = m_tasks.at(row);
    const QString outPath = uniquePath(stagingDir(), sanitize(t.displayTitle()), QStringLiteral(".mp4"));

    auto *proc = new QProcess(this);
    m_processes.insert(id, proc);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    connect(proc, &QProcess::finished, this,
            [this, id, proc, outPath, vPath, aPath](int exitCode, QProcess::ExitStatus status) {
        m_processes.remove(id);
        const QString log = QString::fromUtf8(proc->readAll()).right(400);
        proc->deleteLater();

        const int rowNow = rowOf(id);
        if (rowNow < 0)
            return;
        if (m_tasks.at(rowNow).state == Canceled)
            return;

        if (status == QProcess::NormalExit && exitCode == 0 && QFileInfo::exists(outPath)) {
            QFile::remove(vPath);
            QFile::remove(aPath);
            publishAndFinish(id, outPath);
        } else {
            failTask(id, QStringLiteral("合流失败：%1").arg(log.trimmed()));
        }
    });
    proc->start(exe, {QStringLiteral("-y"), QStringLiteral("-i"), vPath,
                      QStringLiteral("-i"), aPath,
                      QStringLiteral("-c"), QStringLiteral("copy"),
                      QStringLiteral("-movflags"), QStringLiteral("+faststart"), outPath});
}

void DownloadManager::publishAndFinish(const QString &id, const QString &path)
{
    const int row = rowOf(id);
    if (row < 0 || m_tasks.at(row).state != Running)
        return;
    const Task &cur = m_tasks.at(row);
    const QString tmpDir = cur.tmpDir;
    // 合集打包：统一放到「合集标题」文件夹；否则每个任务单独文件夹
    QString folderName = cur.pack ? sanitize(cur.title) : sanitize(cur.displayTitle());
    if (folderName.isEmpty())
        folderName = QStringLiteral("未命名");

#ifdef Q_OS_ANDROID
    const QString name = QFileInfo(path).fileName();
    const QString published = AndroidUtils::publishToDownloads(
        path, name, QStringLiteral("B站视频/") + folderName);
    if (!published.isEmpty()) {
        QFile::remove(path);
        if (!tmpDir.isEmpty())
            QDir(tmpDir).removeRecursively();
        AndroidUtils::scanMedia(published);
        finishTask(id, published);
        return;
    }
#endif

    if (!tmpDir.isEmpty())
        QDir(tmpDir).removeRecursively();

    // 桌面端：移动到 输出目录/任务名/ 下，便于查找
    QString finalPath = path;
    const QString folder = folderName;
    const QString destDir = AppSettings::instance()->outputDir() + QLatin1Char('/') + folder;
    if (QDir().mkpath(destDir)) {
        const QFileInfo fi(path);
        const QString dest = uniquePath(destDir, fi.completeBaseName(),
                                        fi.suffix().isEmpty() ? QString() : QLatin1Char('.') + fi.suffix());
        if (QFile::rename(path, dest))
            finalPath = dest;
    }
    finishTask(id, finalPath);
}

void DownloadManager::skipTask(const QString &id, const QString &reason)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    Task &t = m_tasks[row];
    if (t.state != Running)
        return;
    if (!t.tmpDir.isEmpty())
        QDir(t.tmpDir).removeRecursively();
    t.tmpDir.clear();
    t.workFile.clear();
    t.state = Done;
    t.progress = 1.0;
    t.speedMBs = 0;
    t.step = reason;
    emit dataChanged(index(row), index(row));
    emit countsChanged();
    persistQueue();
    pump();
}

void DownloadManager::finishTask(const QString &id, const QString &path)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    Task &t = m_tasks[row];
    if (t.state == Canceled)
        return;
    t.state = Done;
    t.progress = 1.0;
    t.output = path;
    t.workFile.clear();
    t.speedMBs = 0;
    t.step = QStringLiteral("已完成");
    emit dataChanged(index(row), index(row));
    emit countsChanged();
    emit taskFinished(t.displayTitle(), path);
    persistHistory();
    persistQueue();
#ifdef Q_OS_ANDROID
    AndroidUtils::notifyFinished(t.displayTitle(), path);
#endif
    pump();
}

bool DownloadManager::isRetryableError(const QString &error)
{
    static const QStringList fatal = {
        QStringLiteral("ffmpeg"), QStringLiteral("未找到"), QStringLiteral("该画质"),
        QStringLiteral("未获取到"), QStringLiteral("空间不足"), QStringLiteral("无法写入"),
        QStringLiteral("字幕内容为空"), QStringLiteral("合流失败")
    };
    for (const QString &f : fatal)
        if (error.contains(f))
            return false;
    return true;
}

void DownloadManager::failTask(const QString &id, const QString &error)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    Task &t = m_tasks[row];
    if (t.state == Canceled || t.state == Paused)
        return;
    // 网络类错误自动重试，最多 2 次（1.5s / 3s 退避）
    if (t.retries < 2 && isRetryableError(error)) {
        ++t.retries;
        t.state = Waiting;
        t.error.clear();
        t.speedMBs = 0;
        t.step = QStringLiteral("网络异常，第 %1 次自动重试…").arg(t.retries);
        emit dataChanged(index(row), index(row));
        emit countsChanged();
        emit message(QStringLiteral("%1 · %2").arg(t.displayTitle(), t.step), false);
        QTimer::singleShot(1500 * t.retries, this, [this, id] {
            const int r = rowOf(id);
            if (r >= 0 && m_tasks.at(r).state == Waiting)
                pump();
        });
        pump();
        return;
    }
    t.state = Failed;
    t.error = error;
    t.speedMBs = 0;
    t.step = QStringLiteral("失败");
    emit dataChanged(index(row), index(row));
    emit countsChanged();
    emit taskFailed(t.displayTitle(), error);
    persistQueue();
    pump();
}

void DownloadManager::abortTaskIO(const QString &id)
{
    if (auto *reply = m_replies.value(id)) {
        m_replies.remove(id);
        reply->abort();
    }
    if (auto *proc = m_processes.value(id)) {
        m_processes.remove(id);
        proc->kill();
        proc->deleteLater();
    }
}

void DownloadManager::cancel(int row)
{
    if (row < 0 || row >= m_tasks.size())
        return;
    const Task &t = m_tasks.at(row);
    if (t.state == Done || t.state == Failed || t.state == Canceled)
        return;
    const QString id = t.id;
    abortTaskIO(id);
    setTaskState(id, Canceled, QStringLiteral("已取消"));
    pump();
}

void DownloadManager::pause(int row)
{
    if (row < 0 || row >= m_tasks.size())
        return;
    Task &t = m_tasks[row];
    if (t.state != Waiting && t.state != Running)
        return;
    const QString id = t.id;
    abortTaskIO(id);
    t.state = Paused;
    t.speedMBs = 0;
    t.step = QStringLiteral("已暂停");
    emit dataChanged(index(row), index(row));
    emit countsChanged();
    persistQueue();
    pump();
}

void DownloadManager::resume(int row)
{
    if (row < 0 || row >= m_tasks.size())
        return;
    Task &t = m_tasks[row];
    if (t.state != Paused)
        return;
    t.state = Waiting;
    // 恢复出来的任务保留了 workFile / tmpDir，进度从已写入位置继续；其余任务从 0 开始
    if (t.workFile.isEmpty()) {
        t.progress = 0;
        t.bytes = 0;
    }
    t.totalBytes = 0;
    t.speedMBs = 0;
    t.step = QStringLiteral("等待中");
    emit dataChanged(index(row), index(row));
    emit countsChanged();
    persistQueue();
    pump();
}

void DownloadManager::pauseAll()
{
    for (int i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks.at(i).state == Waiting || m_tasks.at(i).state == Running) {
            abortTaskIO(m_tasks.at(i).id);
            m_tasks[i].state = Paused;
            m_tasks[i].speedMBs = 0;
            m_tasks[i].step = QStringLiteral("已暂停");
            emit dataChanged(index(i), index(i));
        }
    }
    emit countsChanged();
    persistQueue();
#ifdef Q_OS_ANDROID
    AndroidUtils::setKeepAwake(activeCount() > 0);
#endif
}

void DownloadManager::resumeAll()
{
    for (int i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks.at(i).state == Paused) {
            m_tasks[i].state = Waiting;
            m_tasks[i].progress = 0;
            m_tasks[i].bytes = 0;
            m_tasks[i].totalBytes = 0;
            m_tasks[i].step = QStringLiteral("等待中");
            emit dataChanged(index(i), index(i));
        }
    }
    emit countsChanged();
    persistQueue();
    pump();
}

void DownloadManager::removeTask(int row)
{
    if (row < 0 || row >= m_tasks.size())
        return;
    const Task t = m_tasks.at(row);
    abortTaskIO(t.id);
    if (!t.tmpDir.isEmpty())
        QDir(t.tmpDir).removeRecursively();
    beginRemoveRows(QModelIndex(), row, row);
    m_tasks.removeAt(row);
    endRemoveRows();
    emit countsChanged();
    persistHistory();
    persistQueue();
    pump();
}

void DownloadManager::retry(int row)
{
    if (row < 0 || row >= m_tasks.size())
        return;
    Task &t = m_tasks[row];
    if (t.state != Failed && t.state != Canceled)
        return;
    t.state = Waiting;
    t.progress = 0;
    t.bytes = 0;
    t.totalBytes = 0;
    t.speedMBs = 0;
    t.error.clear();
    t.output.clear();
    t.retries = 0;
    t.step = QStringLiteral("等待中");
    emit dataChanged(index(row), index(row));
    emit countsChanged();
    pump();
}

void DownloadManager::retryFailed()
{
    for (int i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks.at(i).state != Failed)
            continue;
        Task &t = m_tasks[i];
        t.state = Waiting;
        t.progress = 0;
        t.bytes = 0;
        t.totalBytes = 0;
        t.speedMBs = 0;
        t.error.clear();
        t.output.clear();
        t.retries = 0;
        t.step = QStringLiteral("等待中");
        emit dataChanged(index(i), index(i));
    }
    emit countsChanged();
    pump();
}

void DownloadManager::playTask(int row)
{
    if (row < 0 || row >= m_tasks.size())
        return;
    const Task &t = m_tasks.at(row);
    if (t.output.isEmpty() || !QFileInfo::exists(t.output)) {
        emit message(QStringLiteral("文件不存在：%1").arg(t.output), true);
        return;
    }
#ifdef Q_OS_ANDROID
    if (!AndroidUtils::playVideo(t.output))
        emit message(QStringLiteral("没有找到可用的视频播放器"), true);
#else
    QDesktopServices::openUrl(QUrl::fromLocalFile(t.output));
#endif
}

void DownloadManager::clearFinished()
{
    for (int i = m_tasks.size() - 1; i >= 0; --i) {
        if (m_tasks.at(i).state == Done || m_tasks.at(i).state == Failed
            || m_tasks.at(i).state == Canceled) {
            beginRemoveRows(QModelIndex(), i, i);
            m_tasks.removeAt(i);
            endRemoveRows();
        }
    }
    emit countsChanged();
    persistHistory();
    persistQueue();
#ifdef Q_OS_ANDROID
    AndroidUtils::setKeepAwake(activeCount() > 0);
#endif
}
