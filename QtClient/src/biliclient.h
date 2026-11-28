#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class QNetworkReply;
class QTimer;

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
    QString userName() const { return m_userName.isEmpty() ? QStringLiteral("未登录") : m_userName; }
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
    /// 立即检查系统分享内容（Android），也会由定时器周期调用
    Q_INVOKABLE void checkShareText();
    /// 取出待处理的分享文本（Android，无则返回空串）
    Q_INVOKABLE QString consumeShareText();
    /// QML 就绪后开始监听系统分享（Android）
    Q_INVOKABLE void startShareWatch();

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
    /// 系统「分享到应用」传入的文本（仅 Android）
    void sharedText(const QString &text);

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

    QString m_mixinKey;
    qint64 m_wbiExpire = 0;
    int m_requestedPage = 1;

    QTimer *m_qrTimer = nullptr;
    QTimer *m_webLoginTimer = nullptr;
    int m_webLoginPolls = 0;
    QTimer *m_shareTimer = nullptr;
    QString m_qrKey;
    QString m_qrImage;
    QString m_qrStatus;
};
