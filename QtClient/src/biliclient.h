#pragma once

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class QNetworkReply;
class QTimer;
class QFile;
class SphClient;

/// B站接口访问：短链解析、BV/av 识别、视频信息（分P + 合集）、播放地址、登录
class BiliClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY loginChanged)
    Q_PROPERTY(QString userName READ userName NOTIFY loginChanged)
    Q_PROPERTY(bool qrWaiting READ qrWaiting NOTIFY qrStateChanged)
    Q_PROPERTY(QString qrImageUrl READ qrImageUrl NOTIFY qrStateChanged)
    Q_PROPERTY(QString qrStatusText READ qrStatusText NOTIFY qrStateChanged)

public:
    explicit BiliClient(QObject *parent = nullptr);

    static BiliClient *instance();
    static QString userAgent();
    static QString referer();

    bool busy() const { return m_busy; }
    bool loggedIn() const { return !m_sessdata.isEmpty(); }
    QString userName() const
    {
        if (m_sessdata.isEmpty())
            return QStringLiteral("未登录");
        // 已拿到凭据但账号信息还没回来时，不要显示成“未登录”
        return m_userName.isEmpty() ? QStringLiteral("已登录") : m_userName;
    }
    bool qrWaiting() const { return m_qrTimer != nullptr; }
    QString qrImageUrl() const { return m_qrImage; }
    QString qrStatusText() const { return m_qrStatus; }

    QString cookieHeader() const;

    Q_INVOKABLE void parse(const QString &input);

    Q_INVOKABLE void startQrLogin();
    Q_INVOKABLE void stopQrLogin();
    /// 网页登录：Android 在应用内打开 B站登录页（桌面端打开系统浏览器）
    Q_INVOKABLE void startWebLogin();
    Q_INVOKABLE bool loginWithCookie(const QString &raw);
    Q_INVOKABLE void logout();
    Q_INVOKABLE void refreshLogin();
    Q_INVOKABLE void checkUpdate();
    /// 静默检查更新：仅当发现新版本时才提示，启动时调用
    Q_INVOKABLE void checkUpdateSilently();
    /// 应用内下载更新安装包（Android 下载 APK，Windows 下载安装程序）
    Q_INVOKABLE void downloadUpdate(const QString &url);
    /// 启动已下载的安装包（Android 调系统安装器，桌面端运行安装程序）
    Q_INVOKABLE void installUpdate();
    Q_INVOKABLE void cancelUpdate();
    /// 稍后再说：只关掉弹窗，已下载好的安装包保留，下次可直接安装
    Q_INVOKABLE void dismissUpdate();
    Q_INVOKABLE bool isUpdateDownloading() const { return m_updateReply != nullptr; }
    Q_INVOKABLE bool isUpdateReady() const { return !m_updatePath.isEmpty(); }
    Q_INVOKABLE int currentUpdatePercent() const { return m_updatePercent; }
    /// 找到的更新是否带可直接下载的安装包（否则只能打开发布页）
    Q_INVOKABLE bool updateHasInstaller() const { return m_updateHasInstaller; }
    /// 桌面端运行安装程序前退出自身，避免文件占用导致安装失败
    Q_INVOKABLE void quitForUpdate();
    /// 立即检查系统分享内容（Android），也会由定时器周期调用
    Q_INVOKABLE void checkShareText();
    /// 取出待处理的分享文本（Android，无则返回空串）
    Q_INVOKABLE QString consumeShareText();
    /// QML 就绪后开始监听系统分享（Android）
    Q_INVOKABLE void startShareWatch();

    /// 视频号（微信）解析是否已具备「已验证」的元宝登录态
    Q_PROPERTY(bool sphLoggedIn READ sphLoggedIn NOTIFY sphLoginChanged)
    /// 已登录元宝的账号昵称
    Q_PROPERTY(QString sphAccountName READ sphAccountName NOTIFY sphLoginChanged)
    Q_INVOKABLE bool sphLoggedIn() const;
    Q_INVOKABLE QString sphAccountName() const;
    /// 供 QML 判断输入是否为视频号链接
    Q_INVOKABLE bool isSphUrl(const QString &text) const;
    Q_INVOKABLE QString sphIdOf(const QString &text) const;
    /// 启动应用内网页登录元宝，成功后自动保存 Cookie 并验证
    Q_INVOKABLE void startSphLogin();
    /// 重新向服务端确认登录态（启动时调用，避免旧 Cookie 被当成已登录）
    Q_INVOKABLE void refreshSphLogin();
    Q_INVOKABLE void logoutSph();
    /// 直接粘贴元宝 Cookie（桌面端兜底方式），会先验证再保存
    Q_INVOKABLE void setSphCookie(const QString &raw);

    using PlayUrlCallback = std::function<void(bool ok, const QVariantMap &data, const QString &error)>;
    using SubtitleCallback = std::function<void(bool ok, const QVariantList &list, const QString &error)>;

    /// 获取播放地址（DASH 优先，preferSingleFile 时优先 durl 单文件）
    void fetchPlayUrl(const QString &bvid, qint64 cid, int qn, bool audioOnly,
                      bool preferSingleFile, PlayUrlCallback cb);
    void fetchSubtitles(const QString &bvid, qint64 cid, SubtitleCallback cb);

signals:
    void busyChanged();
    void parsed(const QVariantMap &info);
    void failed(const QString &message);
    void loginChanged();
    void qrStateChanged();
    void loginMessage(const QString &message, bool error);
    void updateFound(const QString &version, const QString &url, const QString &notes, bool forced);
    void updateNone();
    void updateFailed(const QString &message);
    /// 更新包下载进度（百分比 0-100）
    void updateProgress(int percent);
    /// 更新包已下载完成，path 为本地安装包路径
    void updateReady(const QString &path);
    void updateDownloadFailed(const QString &message);
    /// 安装包已下载好，但拉起系统安装器失败（安装包仍然保留）
    void updateInstallFailed(const QString &message);
    /// 系统「分享到应用」传入的文本（仅 Android）
    void sharedText(const QString &text);
    /// 视频号登录态变化
    void sphLoginChanged();
    /// 视频号登录过程提示
    void sphLoginMessage(const QString &message, bool error);
    /// 视频号解析成功但缺少登录态，视频不可下载
    void sphNeedLogin(const QVariantMap &info);

private:
    void setBusy(bool busy);
    void parseNow(const QString &input);
    void resolveShortLink(const QString &url, int depth);
    void fetchView(const QString &id);
    void fetchSeasonSeries(const QVariantMap &info, long long mid, long long seasonId);
    /// 补全当前分P的可用字幕语言后发出 parsed
    void finishParse(const QVariantMap &info);

    void ensureWbi(std::function<void()> cb);
    void requestDash(const QString &bvid, qint64 cid, int qn, bool audioOnly, PlayUrlCallback cb);
    void requestDurl(const QString &bvid, qint64 cid, int qn, PlayUrlCallback cb);
    QString signUrl(const QString &url) const;

    void loadLogin();
    void saveLogin();
    void pollQr();

    QNetworkAccessManager *m_nam = nullptr;
    bool m_busy = false;
    int m_generation = 0;

    QString m_sessdata;
    QString m_biliJct;
    QString m_dedeUserId;
    QString m_userName;
    /// 登录后获取账号信息失败的重试次数（避免刚登录时网络抖动导致显示未登录）
    int m_loginRetries = 0;

    QString m_mixinKey;
    qint64 m_wbiExpire = 0;
    /// 字幕列表缓存：同一分P短时间内重复请求接口会返回空，下载时复用解析结果
    QHash<QString, QVariantList> m_subtitleCache;
    QHash<QString, qint64> m_subtitleCacheTime;
    int m_requestedPage = 1;

    QTimer *m_qrTimer = nullptr;
    QTimer *m_webLoginTimer = nullptr;
    int m_webLoginPolls = 0;
    QTimer *m_shareTimer = nullptr;
    QString m_qrKey;
    QString m_qrImage;
    QString m_qrStatus;

    void checkUpdateImpl();

    SphClient *m_sph = nullptr;
    QTimer *m_sphLoginTimer = nullptr;
    int m_sphLoginPolls = 0;
    /// 上次验证过的 Cookie，避免重复请求
    QString m_sphLastCookie;

    QNetworkReply *m_updateReply = nullptr;
    QFile *m_updateFile = nullptr;
    QString m_updatePath;
    int m_updatePercent = 0;
    /// 静默检查中：失败不提示
    bool m_silentCheck = false;
    /// 当前 Release 是否带可直接下载的安装包
    bool m_updateHasInstaller = false;
    /// 当前 Release 是否要求强制更新
    bool m_updateForced = false;
    /// 当前 Release 的版本号
    QString m_updateVersion;
};
