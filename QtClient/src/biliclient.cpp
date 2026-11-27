#include "biliclient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrlQuery>

#include <functional>
#include <memory>

namespace {

const char *kReferer = "https://www.bilibili.com/";

QNetworkRequest makeRequest(const QUrl &url, const QString &buvid)
{
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", BiliClient::userAgent().toUtf8());
    req.setRawHeader("Referer", kReferer);
    req.setRawHeader("Origin", "https://www.bilibili.com");
    req.setRawHeader("Cookie", QStringLiteral("buvid3=%1").arg(buvid).toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    return req;
}

QString buvid3()
{
    static const QString value = [] {
        QString hex;
        for (int i = 0; i < 16; ++i)
            hex += QStringLiteral("%1").arg(QRandomGenerator::global()->bounded(256), 2, 16, QLatin1Char('0'));
        return hex + QStringLiteral("infoc");
    }();
    return value;
}

QString extractVideoId(const QString &text)
{
    static const QRegularExpression bvRe(QStringLiteral("BV[0-9A-Za-z]{10}"));
    static const QRegularExpression avRe(QStringLiteral("av(\\d+)"), QRegularExpression::CaseInsensitiveOption);

    const auto bv = bvRe.match(text);
    if (bv.hasMatch())
        return bv.captured(0);
    const auto av = avRe.match(text);
    if (av.hasMatch())
        return QStringLiteral("av") + av.captured(1);
    return {};
}

bool isShortLink(const QString &text)
{
    return text.contains(QStringLiteral("b23.tv")) || text.contains(QStringLiteral("bili2233.cn"));
}

QVariantMap pageToMap(const QString &bvid, const QJsonObject &p)
{
    QVariantMap m;
    m[QStringLiteral("bvid")] = bvid;
    m[QStringLiteral("cid")] = p.value(QStringLiteral("cid")).toVariant();
    m[QStringLiteral("page")] = p.value(QStringLiteral("page")).toInt();
    m[QStringLiteral("part")] = p.value(QStringLiteral("part")).toString();
    m[QStringLiteral("duration")] = p.value(QStringLiteral("duration")).toInt();
    m[QStringLiteral("checked")] = true;
    return m;
}

QString apiMessage(const QJsonObject &root)
{
    return root.value(QStringLiteral("message")).toString(QStringLiteral("未知错误"));
}

} // namespace

BiliClient::BiliClient(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
{
}

BiliClient *BiliClient::instance()
{
    static BiliClient inst;
    return &inst;
}

QString BiliClient::userAgent()
{
    return QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
                          "(KHTML, like Gecko) Chrome/126.0.0.0 Safari/537.36");
}

QString BiliClient::referer()
{
    return QString::fromLatin1(kReferer);
}

void BiliClient::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void BiliClient::parse(const QString &input)
{
    const QString text = input.trimmed();
    if (text.isEmpty()) {
        emit failed(QStringLiteral("请输入视频链接或 BV 号"));
        return;
    }

    ++m_generation;
    setBusy(true);
    parseNow(text);
}

void BiliClient::parseNow(const QString &text)
{
    const QString id = extractVideoId(text);
    if (!id.isEmpty()) {
        fetchView(id);
        return;
    }
    if (isShortLink(text)) {
        resolveShortLink(text, 0);
        return;
    }
    setBusy(false);
    emit failed(QStringLiteral("无法识别链接，请粘贴包含 BV 号 / av 号的视频链接"));
}

void BiliClient::resolveShortLink(const QString &url, int depth)
{
    if (depth > 3) {
        setBusy(false);
        emit failed(QStringLiteral("短链跳转次数过多，请粘贴完整视频链接"));
        return;
    }

    QString text = url.trimmed();
    if (!text.startsWith(QStringLiteral("http"), Qt::CaseInsensitive))
        text.prepend(QStringLiteral("https://"));

    const int gen = m_generation;
    QNetworkReply *reply = m_nam->get(makeRequest(QUrl(text), buvid3()));
    connect(reply, &QNetworkReply::finished, this, [this, reply, depth, gen] {
        reply->deleteLater();
        if (gen != m_generation)
            return;

        const QByteArray location = reply->rawHeader("Location");
        const QString target = location.isEmpty() ? reply->url().toString()
                                                  : QUrl(reply->url()).resolved(QUrl(QString::fromUtf8(location))).toString();

        if (const QString id = extractVideoId(target); !id.isEmpty()) {
            fetchView(id);
            return;
        }
        if (!location.isEmpty()) {
            resolveShortLink(target, depth + 1);
            return;
        }

        setBusy(false);
        emit failed(QStringLiteral("短链解析失败：%1").arg(reply->errorString()));
    });
}

void BiliClient::fetchView(const QString &id)
{
    const int gen = m_generation;

    QUrl url(QStringLiteral("https://api.bilibili.com/x/web-interface/view"));
    QUrlQuery query;
    if (id.startsWith(QStringLiteral("av"), Qt::CaseInsensitive))
        query.addQueryItem(QStringLiteral("aid"), id.mid(2));
    else
        query.addQueryItem(QStringLiteral("bvid"), id);
    url.setQuery(query);

    QNetworkReply *reply = m_nam->get(makeRequest(url, buvid3()));
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != m_generation)
            return;

        if (reply->error() != QNetworkReply::NoError) {
            setBusy(false);
            emit failed(QStringLiteral("网络请求失败：%1").arg(reply->errorString()));
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const int code = root.value(QStringLiteral("code")).toInt(-1);
        if (code != 0) {
            setBusy(false);
            emit failed(QStringLiteral("接口错误（%1）：%2").arg(code).arg(apiMessage(root)));
            return;
        }

        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        const QString bvid = data.value(QStringLiteral("bvid")).toString();

        QVariantMap info;
        info[QStringLiteral("bvid")] = bvid;
        info[QStringLiteral("aid")] = data.value(QStringLiteral("aid")).toVariant();
        info[QStringLiteral("title")] = data.value(QStringLiteral("title")).toString();
        info[QStringLiteral("pic")] = data.value(QStringLiteral("pic")).toString();
        info[QStringLiteral("duration")] = data.value(QStringLiteral("duration")).toInt();

        const QJsonObject owner = data.value(QStringLiteral("owner")).toObject();
        info[QStringLiteral("owner")] = owner.value(QStringLiteral("name")).toString();
        info[QStringLiteral("ownerMid")] = owner.value(QStringLiteral("mid")).toVariant();

        QVariantList pages;
        for (const QJsonValue &v : data.value(QStringLiteral("pages")).toArray())
            pages.append(pageToMap(bvid, v.toObject()));
        info[QStringLiteral("pages")] = pages;

        // UGC 合集
        const QJsonObject season = data.value(QStringLiteral("ugc_season")).toObject();
        const long long seasonId = static_cast<long long>(season.value(QStringLiteral("id")).toDouble());
        if (seasonId > 0) {
            info[QStringLiteral("seasonId")] = seasonId;
            info[QStringLiteral("seasonTitle")] = season.value(QStringLiteral("title")).toString();

            QVariantList series;
            for (const QJsonValue &sec : season.value(QStringLiteral("sections")).toArray()) {
                for (const QJsonValue &ep : sec.toObject().value(QStringLiteral("episodes")).toArray()) {
                    const QJsonObject e = ep.toObject();
                    const QJsonObject arc = e.value(QStringLiteral("arc")).toObject();
                    QVariantMap m;
                    m[QStringLiteral("bvid")] = e.value(QStringLiteral("bvid")).toString();
                    m[QStringLiteral("aid")] = e.value(QStringLiteral("aid")).toVariant();
                    m[QStringLiteral("cid")] = e.value(QStringLiteral("cid")).toVariant();
                    m[QStringLiteral("page")] = series.size() + 1;
                    m[QStringLiteral("part")] = e.value(QStringLiteral("title")).toString();
                    m[QStringLiteral("duration")] = arc.value(QStringLiteral("duration")).toInt();
                    m[QStringLiteral("checked")] = true;
                    series.append(m);
                }
            }
            info[QStringLiteral("series")] = series;
        }

        const long long mid = static_cast<long long>(owner.value(QStringLiteral("mid")).toDouble());
        if (seasonId > 0) {
            fetchSeasonSeries(info, mid, seasonId);
            return;
        }

        setBusy(false);
        emit parsed(info);
    });
}

void BiliClient::fetchSeasonSeries(const QVariantMap &info, long long mid, long long seasonId)
{
    const int gen = m_generation;
    auto *accum = new QVariantList;

    auto loadPage = std::make_shared<std::function<void(int)>>();
    std::weak_ptr<std::function<void(int)>> weak = loadPage;
    *loadPage = [this, gen, mid, seasonId, accum, weak, info](int pageNum) {
        QUrl url(QStringLiteral("https://api.bilibili.com/polymer/web-space/seasons_archives_list"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("mid"), QString::number(mid));
        query.addQueryItem(QStringLiteral("season_id"), QString::number(seasonId));
        query.addQueryItem(QStringLiteral("page_num"), QString::number(pageNum));
        query.addQueryItem(QStringLiteral("page_size"), QStringLiteral("30"));
        url.setQuery(query);

        QNetworkReply *reply = m_nam->get(makeRequest(url, buvid3()));
        connect(reply, &QNetworkReply::finished, this, [this, reply, gen, accum, info, weak, pageNum] {
            reply->deleteLater();
            if (gen != m_generation) {
                delete accum;
                return;
            }

            const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
            const QJsonObject data = root.value(QStringLiteral("data")).toObject();
            const QJsonArray archives = data.value(QStringLiteral("archives")).toArray();

            for (const QJsonValue &v : archives) {
                const QJsonObject a = v.toObject();
                QVariantMap m;
                m[QStringLiteral("bvid")] = a.value(QStringLiteral("bvid")).toString();
                m[QStringLiteral("aid")] = a.value(QStringLiteral("aid")).toVariant();
                m[QStringLiteral("cid")] = a.value(QStringLiteral("cid")).toVariant();
                m[QStringLiteral("page")] = accum->size() + 1;
                m[QStringLiteral("part")] = a.value(QStringLiteral("title")).toString();
                m[QStringLiteral("duration")] = a.value(QStringLiteral("duration")).toInt();
                m[QStringLiteral("checked")] = true;
                accum->append(m);
            }

            const QJsonObject pg = data.value(QStringLiteral("page")).toObject();
            const int total = pg.value(QStringLiteral("total")).toInt();
            const int pageSize = qMax(1, pg.value(QStringLiteral("page_size")).toInt(30));
            const int totalPages = total > 0 ? qMin(50, (total + pageSize - 1) / pageSize) : 1;

            if (pageNum < totalPages && !archives.isEmpty()) {
                if (auto fn = weak.lock())
                    (*fn)(pageNum + 1);
                return;
            }

            QVariantMap updated = info;
            if (!accum->isEmpty())
                updated[QStringLiteral("series")] = *accum;
            delete accum;

            setBusy(false);
            emit parsed(updated);
        });
    };

    (*loadPage)(1);
}
