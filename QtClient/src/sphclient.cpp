#include "sphclient.h"

#ifdef Q_OS_ANDROID
#include "androidutils.h"
#endif

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QUrlQuery>

namespace {

constexpr auto kSphPageUrl = "https://channels.weixin.qq.com/finder-preview/pages/sph";
constexpr auto kFeedApi = "https://channels.weixin.qq.com/finder-preview/api/feed/get_feed_info";
constexpr auto kYuanbaoParse = "https://yuanbao.tencent.com/api/weixin/get_parse_result";
constexpr auto kDesktopUa =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";
// 元宝网页端固定使用的智能体 ID，解析视频号链接时必须带上
constexpr auto kYuanbaoAgentId = "naQivTmsDa/cf4d0079-ed1b-4c55-a3f3-2ca1379727d1";

QString settingsKey() { return QStringLiteral("sphYuanbaoCookie"); }

/// 接口要求每次请求带一个唯一的 _rid，格式为「时间戳hex-8位随机hex」
QString makeRid()
{
    QString tail;
    tail.reserve(8);
    for (int i = 0; i < 8; ++i)
        tail.append(QLatin1Char("0123456789abcdef"[QRandomGenerator::global()->bounded(16)]));
    return QStringLiteral("%1-%2").arg(QDateTime::currentSecsSinceEpoch(), 0, 16).arg(tail);
}

QNetworkRequest makeSphRequest(const QUrl &url, const QString &referer)
{
    QNetworkRequest req(url);
    req.setRawHeader("Accept", "application/json, text/plain, */*");
    req.setRawHeader("Accept-Language", "zh-CN,zh;q=0.9,en;q=0.8");
    req.setRawHeader("Content-Type", "application/json");
    req.setRawHeader("Origin", "https://channels.weixin.qq.com");
    req.setRawHeader("Referer", referer.toUtf8());
    req.setRawHeader("User-Agent", kDesktopUa);
    return req;
}

} // namespace

SphClient::SphClient(QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent)
    , m_nam(nam)
{
    QSettings s(QStringLiteral("BiliDownloader"), QStringLiteral("BiliDownloaderQt"));
    m_cookie = s.value(settingsKey()).toString();
}

void SphClient::setCredential(const QString &cookie)
{
    m_cookie = cookie.trimmed();
    // 新 Cookie 未经验证，先撤销信任，等 verify() 的结果
    m_verified = false;
    m_nickname.clear();
    QSettings s(QStringLiteral("BiliDownloader"), QStringLiteral("BiliDownloaderQt"));
    if (m_cookie.isEmpty())
        s.remove(settingsKey());
    else
        s.setValue(settingsKey(), m_cookie);
}

void SphClient::clearCredential()
{
    setCredential(QString());
}
/// 验证登录态是否真的可用。
///
/// 不能用 /api/getuserinfo：元宝给匿名访客也会下发 hy_token / hy_user
/// （实测 Cookie 里就有 hy_token,hy_user,hy_source），该接口对游客 token
/// 可能返回 200，于是「没扫码却显示已登录」。
///
/// 改用真正要用的 /api/weixin/get_parse_result：未登录时稳定返回 401，
/// 登录后才返回 200。判据与后续功能完全一致 —— 能解析就是真登录。
void SphClient::verify(std::function<void(bool ok, const QString &message)> done)
{
    if (m_cookie.trimmed().isEmpty()) {
        m_verified = false;
        m_nickname.clear();
        if (done)
            done(false, QStringLiteral("尚未登录"));
        return;
    }

    QJsonObject body;
    body[QStringLiteral("type")] = QStringLiteral("video_channel_url");
    body[QStringLiteral("url")] = QStringLiteral("https://weixin.qq.com/sph/probe");
    body[QStringLiteral("scene")] = 1;

    QNetworkRequest req{QUrl(QStringLiteral(
        "https://yuanbao.tencent.com/api/weixin/get_parse_result"))};
    req.setRawHeader("Accept", "application/json, text/plain, */*");
    req.setRawHeader("Content-Type", "application/json");
    req.setRawHeader("Origin", "https://yuanbao.tencent.com");
    req.setRawHeader("Referer", QStringLiteral("https://yuanbao.tencent.com/chat/%1")
                                     .arg(QString::fromLatin1(kYuanbaoAgentId)).toUtf8());
    req.setRawHeader("User-Agent", kDesktopUa);
    req.setRawHeader("X-Requested-With", "XMLHttpRequest");
    req.setRawHeader("X-Source", "web");
    req.setRawHeader("X-Platform", "mac");
    req.setRawHeader("Cookie", m_cookie.toUtf8());

    QNetworkReply *reply =
        m_nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray raw = reply->readAll();

        // 401/403 = 明确未登录（匿名游客就是走这条）
        if (status == 401 || status == 403) {
            m_verified = false;
            m_nickname.clear();
            emit credentialChecked(false, QStringLiteral("尚未登录"));
            if (done)
                done(false, QStringLiteral("尚未登录"));
            return;
        }

        if (reply->error() != QNetworkReply::NoError) {
            m_verified = false;
            const QString msg = QStringLiteral("无法验证登录状态：%1").arg(reply->errorString());
            emit credentialChecked(false, msg);
            if (done)
                done(false, msg);
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(raw).object();
        if (root.contains(QStringLiteral("error"))) {
            m_verified = false;
            m_nickname.clear();
            emit credentialChecked(false, QStringLiteral("尚未登录"));
            if (done)
                done(false, QStringLiteral("尚未登录"));
            return;
        }

        // 200 且无 error 还不够：实测「匿名游客」也可能拿到 200，
        // 只是响应里没有可播放地址。真正的登录态必须能换出视频直链。
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        const QString playable = data.value(QStringLiteral("playable_url")).toString();
        const QString exportId = data.value(QStringLiteral("wx_export_id")).toString();
        const QJsonObject user = data.value(QStringLiteral("user_info")).toObject();
        QString nick = user.value(QStringLiteral("nickname")).toString();
        if (nick.isEmpty())
            nick = user.value(QStringLiteral("nick_name")).toString();

#ifdef Q_OS_ANDROID
        AndroidUtils::logSph(
            QStringLiteral("verify200 playable=%1 exportId=%2")
                .arg(playable.isEmpty() ? QStringLiteral("empty") : QStringLiteral("present"),
                     exportId.isEmpty() ? QStringLiteral("empty") : QStringLiteral("present")));
#endif

        // 只有真的拿到直链或导出 id，才算登录成功
        if (playable.isEmpty() && exportId.isEmpty()) {
            m_verified = false;
            m_nickname.clear();
            emit credentialChecked(false, QStringLiteral("尚未登录"));
            if (done)
                done(false, QStringLiteral("尚未登录"));
            return;
        }

        m_verified = true;
        m_nickname = nick;
        emit credentialChecked(true, nick.isEmpty() ? QStringLiteral("已登录")
                                                    : QStringLiteral("已登录：%1").arg(nick));
        if (done)
            done(true, m_nickname);
    });
}


bool SphClient::isSphUrl(const QString &text)
{
    static const QRegularExpression re(
        QStringLiteral("(?:weixin\\.qq\\.com/sph/|channels\\.weixin\\.qq\\.com/finder-preview)"),
        QRegularExpression::CaseInsensitiveOption);
    return re.match(text).hasMatch();
}

QString SphClient::extractSphId(const QString &text)
{
    // 短链形式：https://weixin.qq.com/sph/AKo4YSKzM3
    static const QRegularExpression shortRe(
        QStringLiteral("weixin\\.qq\\.com/sph/([0-9A-Za-z_-]+)"),
        QRegularExpression::CaseInsensitiveOption);
    auto m = shortRe.match(text);
    if (m.hasMatch())
        return m.captured(1);
    // 预览页形式：.../pages/sph?id=AKo4YSKzM3
    static const QRegularExpression idRe(
        QStringLiteral("pages/sph\\?(?:[^\\s]*&)?id=([0-9A-Za-z_-]+)"),
        QRegularExpression::CaseInsensitiveOption);
    m = idRe.match(text);
    if (m.hasMatch())
        return m.captured(1);
    return {};
}

void SphClient::parse(const QString &input)
{
    const int gen = ++m_generation;
    m_shortId = extractSphId(input);
    if (m_shortId.isEmpty()) {
        emit failed(QStringLiteral("无法识别视频号链接，请粘贴形如 https://weixin.qq.com/sph/xxx 的链接"));
        return;
    }
    m_shareUrl = QStringLiteral("https://weixin.qq.com/sph/%1").arg(m_shortId);
    fetchFeed(m_shortId, gen);
}

void SphClient::fetchFeed(const QString &shortId, int depth)
{
    const int gen = depth;
    QUrl url(QString::fromLatin1(kFeedApi));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("_rid"), makeRid());
    // _pageUrl 是接口的鉴权关键：缺失会返回 permission verification failed
    q.addQueryItem(QStringLiteral("_pageUrl"), QString::fromLatin1(kSphPageUrl));
    url.setQuery(q);

    const QString referer = QStringLiteral("%1?id=%2")
                                .arg(QString::fromLatin1(kSphPageUrl), shortId);
    QJsonObject body;
    QJsonObject baseReq;
    baseReq[QStringLiteral("generalToken")] = QString();
    body[QStringLiteral("baseReq")] = baseReq;
    body[QStringLiteral("shortUri")] = shortId;

    QNetworkReply *reply = m_nam->post(makeSphRequest(url, referer),
                                       QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen, shortId] {
        reply->deleteLater();
        if (gen != m_generation)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            emit failed(QStringLiteral("视频号解析失败：%1").arg(reply->errorString()));
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        if (root.value(QStringLiteral("errCode")).toInt() != 0) {
            const QString msg = root.value(QStringLiteral("errMsg")).toString();
            emit failed(QStringLiteral("视频号解析失败：%1")
                            .arg(msg.isEmpty() ? QStringLiteral("接口返回异常") : msg));
            return;
        }

        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        const QJsonObject feed = data.value(QStringLiteral("feedInfo")).toObject();
        const QJsonObject author = data.value(QStringLiteral("authorInfo")).toObject();
        const QJsonObject scene = data.value(QStringLiteral("sceneInfo")).toObject();
        if (feed.isEmpty()) {
            emit failed(QStringLiteral("视频号解析失败：内容不存在或已删除"));
            return;
        }

        // 视频直链只有登录态才会下发
        const QString h264 = feed.value(QStringLiteral("h264VideoInfo"))
                                 .toObject()
                                 .value(QStringLiteral("videoUrl"))
                                 .toString();
        const QString h265 = feed.value(QStringLiteral("h265VideoInfo"))
                                 .toObject()
                                 .value(QStringLiteral("videoUrl"))
                                 .toString();
        const QString direct = feed.value(QStringLiteral("videoUrl")).toString();

        const QString nickname = author.value(QStringLiteral("nickname")).toString();
        const QString desc = feed.value(QStringLiteral("description")).toString();
        const QString cover = feed.value(QStringLiteral("coverUrl")).toString();

        QVariantMap info;
        info[QStringLiteral("platform")] = QStringLiteral("sph");
        info[QStringLiteral("sphId")] = shortId;
        info[QStringLiteral("bvid")] = shortId; // 复用任务模型的主键字段
        info[QStringLiteral("title")] = desc.isEmpty() ? nickname : desc;
        info[QStringLiteral("desc")] = desc;
        info[QStringLiteral("author")] = nickname;
        // 复用现有信息卡片的字段名，避免为视频号再写一套 UI
        info[QStringLiteral("owner")] = nickname;
        info[QStringLiteral("cover")] = cover;
        info[QStringLiteral("pic")] = cover;
        info[QStringLiteral("avatar")] = author.value(QStringLiteral("headImgUrl")).toString();
        info[QStringLiteral("like")] = feed.value(QStringLiteral("likeCountFmt")).toString();
        info[QStringLiteral("fav")] = feed.value(QStringLiteral("favCountFmt")).toString();
        info[QStringLiteral("forward")] = feed.value(QStringLiteral("forwardCountFmt")).toString();
        info[QStringLiteral("comment")] = feed.value(QStringLiteral("commentCountFmt")).toString();
        info[QStringLiteral("location")] =
            feed.value(QStringLiteral("jumpInfo")).toObject().value(QStringLiteral("wording")).toString();
        info[QStringLiteral("createTime")] = feed.value(QStringLiteral("createtime")).toVariant();
        info[QStringLiteral("exportId")] = scene.value(QStringLiteral("dynamicExportId")).toString();
        info[QStringLiteral("directUrl")] = direct.isEmpty() ? h264 : direct;
        info[QStringLiteral("hasVideo")] = !info.value(QStringLiteral("directUrl")).toString().isEmpty();

        // 没有直链时，只有「已验证」的登录态才值得去换 token；
        // 光有 Cookie 不代表登录成功（匿名访客也有 Cookie）
        if (!info.value(QStringLiteral("hasVideo")).toBool() && m_verified) {
            fetchVideoViaYuanbao(info, m_shareUrl);
            return;
        }

        emit parsed(info);
        if (!info.value(QStringLiteral("hasVideo")).toBool())
            emit needCredential(info);
    });
}

void SphClient::fetchVideoViaYuanbao(const QVariantMap &info, const QString &shareUrl)
{
    const int gen = m_generation;
    QNetworkRequest req{QUrl(QString::fromLatin1(kYuanbaoParse))};
    req.setRawHeader("Accept", "application/json, text/plain, */*");
    req.setRawHeader("Accept-Language", "zh-CN,zh;q=0.9,en;q=0.8");
    req.setRawHeader("Content-Type", "application/json");
    req.setRawHeader("Origin", "https://yuanbao.tencent.com");
    req.setRawHeader("Referer",
                     QStringLiteral("https://yuanbao.tencent.com/chat/%1")
                         .arg(QString::fromLatin1(kYuanbaoAgentId)).toUtf8());
    req.setRawHeader("User-Agent", kDesktopUa);
    req.setRawHeader("X-Requested-With", "XMLHttpRequest");
    req.setRawHeader("X-Source", "web");
    req.setRawHeader("X-Platform", "mac");
    req.setRawHeader("X-AgentID", kYuanbaoAgentId);
    req.setRawHeader("Cookie", m_cookie.toUtf8());

    QJsonObject body;
    body[QStringLiteral("type")] = QStringLiteral("video_channel_url");
    body[QStringLiteral("url")] = shareUrl;
    body[QStringLiteral("scene")] = 1;

    QNetworkReply *reply = m_nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen, info] {
        reply->deleteLater();
        if (gen != m_generation)
            return;

        QVariantMap out = info;
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
            const QJsonObject data = root.value(QStringLiteral("data")).toObject();
            const QString playable = data.value(QStringLiteral("playable_url")).toString();
            if (!playable.isEmpty()) {
                // playable_url 里带 token 与 eid，据此再请求一次详情即可拿到视频直链
                const QUrl pu(playable);
                const QUrlQuery pq(pu);
                out[QStringLiteral("playableUrl")] = playable;
                out[QStringLiteral("token")] = pq.queryItemValue(QStringLiteral("token"));
                out[QStringLiteral("exportId")] =
                    pq.queryItemValue(QStringLiteral("eid")).isEmpty()
                        ? data.value(QStringLiteral("wx_export_id")).toString()
                        : pq.queryItemValue(QStringLiteral("eid"));
            }
        }
        const QString token = out.value(QStringLiteral("token")).toString();
        const QString eid = out.value(QStringLiteral("exportId")).toString();
        if (token.isEmpty() || eid.isEmpty()) {
            // 元宝没给出 token：保持元数据可用，提示登录
            emit parsed(out);
            emit needCredential(out);
            return;
        }
        // 拿到 token/eid 后，再用它们请求一次详情，这次才会下发视频直链
        fetchFeedWithToken(out, token, eid);
    });
}

void SphClient::fetchFeedWithToken(const QVariantMap &info, const QString &token,
                                   const QString &exportId)
{
    const int gen = m_generation;
    const QString pageUrl = QStringLiteral("https://channels.weixin.qq.com/finder-preview/pages/feed");
    QUrl url(QString::fromLatin1(kFeedApi));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("_rid"), makeRid());
    q.addQueryItem(QStringLiteral("_pageUrl"), pageUrl);
    url.setQuery(q);

    // Referer 里带上 token 与 eid，服务端据此放行视频字段
    const QString referer =
        QStringLiteral("%1?entry_card_type=48&comment_scene=39&appid=0&token=%2&entry_scene=0&eid=%3")
            .arg(pageUrl, QString::fromUtf8(QUrl::toPercentEncoding(token)),
                 QString::fromUtf8(QUrl::toPercentEncoding(exportId)));

    QJsonObject baseReq;
    baseReq[QStringLiteral("generalToken")] = token;
    QJsonObject body;
    body[QStringLiteral("baseReq")] = baseReq;
    body[QStringLiteral("exportId")] = exportId;

    QNetworkReply *reply = m_nam->post(makeSphRequest(url, referer),
                                       QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen, info] {
        reply->deleteLater();
        if (gen != m_generation)
            return;

        QVariantMap out = info;
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
            const QJsonObject feed =
                root.value(QStringLiteral("data")).toObject().value(QStringLiteral("feedInfo")).toObject();
            const QString h264 = feed.value(QStringLiteral("h264VideoInfo"))
                                     .toObject()
                                     .value(QStringLiteral("videoUrl"))
                                     .toString();
            const QString h265 = feed.value(QStringLiteral("h265VideoInfo"))
                                     .toObject()
                                     .value(QStringLiteral("videoUrl"))
                                     .toString();
            const QString direct = feed.value(QStringLiteral("videoUrl")).toString();
            // 优先 h264：兼容性最好，h265 在部分设备/播放器上无法解码
            const QString url = h264.isEmpty() ? (direct.isEmpty() ? h265 : direct) : h264;
            if (!url.isEmpty()) {
                out[QStringLiteral("directUrl")] = url;
                out[QStringLiteral("hasVideo")] = true;
                // 顺带补齐可能更完整的标题/描述
                const QString desc = feed.value(QStringLiteral("description")).toString();
                if (!desc.isEmpty())
                    out[QStringLiteral("title")] = desc;
            }
        }
        emit parsed(out);
        if (!out.value(QStringLiteral("hasVideo")).toBool())
            emit needCredential(out);
    });
}
