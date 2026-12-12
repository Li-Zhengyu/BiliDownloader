#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class QNetworkReply;
class QProcess;

/// 下载任务队列（列表模型，可直接作为 QML ListView 的 model）
class DownloadManager : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int runningCount READ runningCount NOTIFY countsChanged)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY countsChanged)
    Q_PROPERTY(int finishedCount READ finishedCount NOTIFY countsChanged)
    Q_PROPERTY(int pausedCount READ pausedCount NOTIFY countsChanged)
    Q_PROPERTY(int endedCount READ endedCount NOTIFY countsChanged)
    Q_PROPERTY(int taskCount READ taskCount NOTIFY countsChanged)
    Q_PROPERTY(int failedCount READ failedCount NOTIFY countsChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        TitleRole,
        StateRole,
        StateTextRole,
        ProgressRole,
        SpeedRole,
        StepRole,
        ErrorRole,
        OutputRole,
        ModeRole,
        EtaRole,
        GroupRole
    };
    enum State { Waiting = 0, Running = 1, Done = 2, Failed = 3, Canceled = 4, Paused = 5 };

    explicit DownloadManager(QObject *parent = nullptr);
    static DownloadManager *instance();

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int runningCount() const;
    int activeCount() const;
    int finishedCount() const;
    int pausedCount() const;
    /// 已结束（完成 / 失败 / 取消）
    int endedCount() const;
    /// 任务总数（QAbstractListModel 本身没有 count 属性，供 QML 使用）
    int taskCount() const { return m_tasks.size(); }
    /// 失败任务数
    int failedCount() const;

    Q_INVOKABLE void enqueue(const QVariantMap &info, const QVariantList &pages, int mode,
                             const QString &subtitleLang);
    Q_INVOKABLE void cancel(int row);
    Q_INVOKABLE void retry(int row);
    Q_INVOKABLE void pause(int row);
    Q_INVOKABLE void resume(int row);
    Q_INVOKABLE void pauseAll();
    Q_INVOKABLE void resumeAll();
    Q_INVOKABLE void removeTask(int row);
    Q_INVOKABLE void playTask(int row);
    Q_INVOKABLE void clearFinished();
    /// 重启后恢复上次未完成的队列（等待 / 暂停 / 下载中的任务）
    Q_INVOKABLE bool restoreQueue();
    /// 是否有可恢复的未完成任务（供 QML 决定是否提示）
    Q_INVOKABLE bool hasRestorableTasks() const;
    /// 恢复后统计到的任务数（用于提示文案）
    Q_INVOKABLE int restorableCount() const;
    /// 本次启动实际恢复的任务数（0 表示没有恢复）
    Q_INVOKABLE int restoredCount() const { return m_restoredCount; }
    /// 重试所有失败任务
    Q_INVOKABLE void retryFailed();
    Q_INVOKABLE QString localOutputDir() const;
    /// 按视频标题分组的统计：{ 标题: { total, done, failed } }
    Q_INVOKABLE QVariantMap groupStats() const;
    /// 该分P是否已下载完成（按 cid，或 bvid+分P名 匹配历史）
    Q_INVOKABLE bool isDownloaded(const QString &bvid, qint64 cid, const QString &part) const;

signals:
    void countsChanged();
    void taskFinished(const QString &title, const QString &path);
    void taskFailed(const QString &title, const QString &error);
    void message(const QString &text, bool error);

private:
    void restoreHistory();
    void persistHistory();
    /// 持久化未完成任务快照（包含当前进度与步骤）
    void persistQueue();
    void clearPersistedQueue();
    struct Task {
        QString id;
        QString bvid;
        qint64 cid = 0;
        QString title;
        QString part;
        int mode = 0; // 单个任务类型：0 视频 1 音频 2 字幕
        QString subtitleLang; // 字幕语言（lan），空则按默认优先级
    /// 非空表示这是一个「直链任务」（如视频号），跳过 B站取流直接下载该地址
    QString directUrl;
    /// 直链任务所需的 Referer（视频号 CDN 会校验）
    QString directReferer;
    /// 平台标识：空 = B站，sph = 微信视频号
    QString platform;
        bool pack = false; // 合集打包：输出统一放到合集名文件夹
        int state = Waiting;
        double progress = 0;
        qint64 bytes = 0;
        qint64 totalBytes = 0;
        qint64 lastBytes = 0;
        qint64 lastTick = 0;
        double speedMBs = 0;
        QString step;
        QString error;
        QString output;
        QString tmpDir;
        QString workFile; // 单文件任务的目标文件，暂停后复用同一路径续传
        int retries = 0;  // 已自动重试次数
        QString displayTitle() const;
    };

    int rowOf(const QString &id) const;
    void abortTaskIO(const QString &id);
    void pump();
    void startTask(int row);
    void handlePlayUrl(const QString &id, bool ok, const QVariantMap &data, const QString &error);
    void handleSubtitles(const QString &id, bool ok, const QVariantList &list, const QString &error);
    void downloadFile(const QString &id, const QString &url, const QString &dest,
                      double lo, double hi, int attempt, std::function<void(bool, QString)> done);
    void mergeFiles(const QString &id, const QString &vPath, const QString &aPath);
    void finishTask(const QString &id, const QString &path);
    /// 无字幕等可跳过的任务：直接标记完成但不产出文件
    void skipTask(const QString &id, const QString &reason);
    void failTask(const QString &id, const QString &error);
    /// 更新通知栏下载进度（Android）
    void updateNotification();
    /// 判断错误是否值得自动重试（网络类）
    static bool isRetryableError(const QString &error);
    void setTaskState(const QString &id, int state, const QString &step);
    void setProgress(const QString &id, double lo, double hi, qint64 bytes, qint64 total);
    void publishAndFinish(const QString &id, const QString &path);
    QString stagingDir() const;
    static QString sanitize(const QString &name);
    static QString ffmpegPath();
    static QVariantMap pickStream(const QVariantList &list, bool audio);

    QList<Task> m_tasks;
    QNetworkAccessManager *m_nam = nullptr;
    QHash<QString, QNetworkReply *> m_replies;
    QHash<QString, QProcess *> m_processes;
    int m_sequence = 0;
    /// 本次启动从快照恢复的任务数
    int m_restoredCount = 0;
    qint64 m_lastNotifTick = 0;
};
