#include "biliclient.h"
#include "sphclient.h"

#include "appversion.h"

#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkCookie>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrlQuery>

#include <functional>
#include <memory>

#ifdef Q_OS_ANDROID
#include "androidutils.h"
#include <QJniObject>
#endif

namespace {

const char *kReferer = "https://www.bilibili.com/";

QNetworkRequest makeRequest(const QUrl &url, const QString &buvid)
{
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", BiliClient::userAgent().toUtf8());
    req.setRawHeader("Referer", kReferer);
    req.setRawHeader("Origin", "https://www.bilibili.com");
    Q_UNUSED(buvid);
    req.setRawHeader("Cookie", BiliClient::instance()->cookieHeader().toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    return req;
}

/// 校验下载到的安装包文件头，避免把网页等无效内容当成安装包
bool isInstallerFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = file.read(2);
#ifdef Q_OS_ANDROID
    return head == "PK"; // APK 本质是 ZIP 包
#else
    return head == "MZ"; // Windows 可执行文件
#endif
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

/// 字幕语言代码（lan / ai-xx）转中文名，未收录时返回主语言代码
QString languageName(const QString &lan)
{
    QString code = lan;
    const bool ai = code.startsWith(QStringLiteral("ai-"));
    if (ai)
        code = code.mid(3);
    QString name;
    if (code == QStringLiteral("zh-Hans"))
        name = QStringLiteral("中文（简体）");
    else if (code == QStringLiteral("zh-Hant"))
        name = QStringLiteral("中文（繁体）");
    else {
        const QString family = code.section(QLatin1Char('-'), 0, 0);
        static const QHash<QString, QString> names = {
            {QStringLiteral("zh"), QStringLiteral("中文")},
            {QStringLiteral("en"), QStringLiteral("英文")},
            {QStringLiteral("ja"), QStringLiteral("日文")},
            {QStringLiteral("ko"), QStringLiteral("韩文")},
            {QStringLiteral("fr"), QStringLiteral("法文")},
            {QStringLiteral("de"), QStringLiteral("德文")},
            {QStringLiteral("es"), QStringLiteral("西班牙文")},
            {QStringLiteral("ru"), QStringLiteral("俄文")},
            {QStringLiteral("pt"), QStringLiteral("葡萄牙文")},
            {QStringLiteral("it"), QStringLiteral("意大利文")},
            {QStringLiteral("ar"), QStringLiteral("阿拉伯文")},
            {QStringLiteral("th"), QStringLiteral("泰文")},
            {QStringLiteral("vi"), QStringLiteral("越南文")},
            {QStringLiteral("id"), QStringLiteral("印尼文")},
            {QStringLiteral("tr"), QStringLiteral("土耳其文")},
            {QStringLiteral("hi"), QStringLiteral("印地文")},
            {QStringLiteral("ms"), QStringLiteral("马来文")}
        };
        name = names.value(family);
    }
    if (name.isEmpty())
        name = code;
    return ai ? name + QStringLiteral("（自动生成）") : name;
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

/// 从分享文本中截取第一个链接（去掉中文标题、空格、标点等前后缀）
QString extractUrl(const QString &text)
{
    static const QRegularExpression httpRe(
        QStringLiteral("https?://[^\\s\"'<>，。！？、；：（）【】《》]+"),
        QRegularExpression::CaseInsensitiveOption);
    auto m = httpRe.match(text);
    if (m.hasMatch())
        return m.captured(0);
    static const QRegularExpression bareRe(
        QStringLiteral("(?:b23\\.tv|bili2233\\.cn)/[^\\s\"'<>，。！？、；：（）【】《》]+"),
        QRegularExpression::CaseInsensitiveOption);
    m = bareRe.match(text);
    if (m.hasMatch())
        return QStringLiteral("https://") + m.captured(0);
    return {};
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

QVariantMap streamToMap(const QJsonObject &e)
{
    QVariantMap m;
    m[QStringLiteral("id")] = e.value(QStringLiteral("id")).toInt();
    m[QStringLiteral("url")] = e.value(QStringLiteral("baseUrl")).toString();
    QStringList backups;
    for (const QJsonValue &b : e.value(QStringLiteral("backupUrl")).toArray())
        backups << b.toString();
    m[QStringLiteral("backup")] = backups;
    m[QStringLiteral("codecs")] = e.value(QStringLiteral("codecs")).toString();
    m[QStringLiteral("width")] = e.value(QStringLiteral("width")).toInt();
    m[QStringLiteral("height")] = e.value(QStringLiteral("height")).toInt();
    m[QStringLiteral("size")] = e.value(QStringLiteral("size")).toVariant();
    m[QStringLiteral("bandwidth")] = e.value(QStringLiteral("bandwidth")).toVariant();
    return m;
}

QVariantList parseStreams(const QJsonArray &arr)
{
    QVariantList list;
    for (const QJsonValue &v : arr)
        list.append(streamToMap(v.toObject()));
    return list;
}

const char *kLoginOrg = "BiliDownloader";
const char *kLoginApp = "BiliDownloaderQt";

} // namespace

BiliClient::BiliClient(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
{
    // 视频号（微信）解析：独立链路，复用同一个网络管理器
    m_sph = new SphClient(m_nam, this);
    connect(m_sph, &SphClient::parsed, this, [this](const QVariantMap &info) {
        setBusy(false);
        emit parsed(info);
    });
    connect(m_sph, &SphClient::failed, this, [this](const QString &msg) {
        setBusy(false);
        emit failed(msg);
    });
    connect(m_sph, &SphClient::needCredential, this, [this](const QVariantMap &info) {
        emit sphNeedLogin(info);
    });

    loadLogin();
#ifdef Q_OS_ANDROID
    // 分享监听在 QML 就绪后由 startShareWatch() 启动，避免信号早于界面丢失
    m_shareTimer = new QTimer(this);
    m_shareTimer->setInterval(800);
    connect(m_shareTimer, &QTimer::timeout, this, &BiliClient::checkShareText);
#endif
}

void BiliClient::startShareWatch()
{
#ifdef Q_OS_ANDROID
    if (m_shareTimer && !m_shareTimer->isActive())
        m_shareTimer->start();
#endif
}

void BiliClient::checkShareText()
{
    const QString value = consumeShareText();
    if (!value.isEmpty())
        emit sharedText(value);
}

QString BiliClient::consumeShareText()
{
#ifdef Q_OS_ANDROID
    QJniObject text = QJniObject::callStaticObjectMethod(
        "com/bilidownloader/qt/BiliActivity",
        "takeSharedText",
        "()Ljava/lang/String;");
    return text.isValid() ? text.toString().trimmed() : QString();
#else
    return {};
#endif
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
    static const QRegularExpression pageRe(QStringLiteral("[?&]p=(\\d+)"));
    const auto pm = pageRe.match(text);
    m_requestedPage = pm.hasMatch() ? qMax(1, pm.captured(1).toInt()) : 1;
    parseNow(text);
}

bool BiliClient::isSphUrl(const QString &text) const
{
    return SphClient::isSphUrl(text);
}

QString BiliClient::sphIdOf(const QString &text) const
{
    return SphClient::extractSphId(text);
}

bool BiliClient::sphLoggedIn() const
{
    // 必须「通过服务端验证」才算登录；仅有 Cookie 不算
    // （元宝对匿名访客也会下发 _qimei_* 等 Cookie）
    return m_sph && m_sph->verified();
}

QString BiliClient::sphAccountName() const
{
    return m_sph ? m_sph->nickname() : QString();
}

void BiliClient::refreshSphLogin()
{
    if (!m_sph)
        return;
    m_sph->verify([this](bool ok, const QString &message) {
        emit sphLoginChanged();
        if (!ok && m_sph->hasCredential()) {
            // 存着 Cookie 但服务端不认，说明已失效，清掉避免误导
            m_sph->clearCredential();
            emit sphLoginMessage(message, true);
        }
    });
}

void BiliClient::setSphCookie(const QString &raw)
{
    const QString cookie = raw.trimmed();
    if (cookie.isEmpty()) {
        emit sphLoginMessage(QStringLiteral("Cookie 为空"), true);
        return;
    }
    // 先存下来，再让服务端确认；不验证就当作已登录会误导用户
    m_sph->setCredential(cookie);
    emit sphLoginMessage(QStringLiteral("正在验证登录状态…"), false);
    m_sph->verify([this](bool ok, const QString &message) {
        if (ok) {
            emit sphLoginChanged();
            emit sphLoginMessage(
                m_sph->nickname().isEmpty()
                    ? QStringLiteral("视频号登录成功")
                    : QStringLiteral("视频号登录成功：%1").arg(m_sph->nickname()),
                false);
        } else {
            // 验证失败：不要把无效 Cookie 留着
            m_sph->clearCredential();
            emit sphLoginChanged();
            emit sphLoginMessage(
                message.isEmpty() ? QStringLiteral("登录未生效，请重新登录") : message, true);
        }
    });
}

void BiliClient::logoutSph()
{
    m_sph->clearCredential();
    emit sphLoginChanged();
    emit sphLoginMessage(QStringLiteral("已退出视频号登录"), false);
}

void BiliClient::startSphLogin()
{
#ifdef Q_OS_ANDROID
    AndroidUtils::startSphLogin();
    if (!m_sphLoginTimer) {
        m_sphLoginTimer = new QTimer(this);
        m_sphLoginTimer->setInterval(1500);
        connect(m_sphLoginTimer, &QTimer::timeout, this, [this] {
            // 登录页被用户关掉：停止轮询，把最后一次验证结果作为最终状态
            if (!AndroidUtils::sphLoginShowing()) {
                m_sphLoginTimer->stop();
                m_sphLoginPolls = 0;
                AndroidUtils::logSph(QStringLiteral("dialog closed, verified=%1")
                                         .arg(m_sph->verified() ? QStringLiteral("true")
                                                                : QStringLiteral("false")));
                if (!m_sph->verified())
                    emit sphLoginMessage(QStringLiteral("尚未登录，可稍后再试"), true);
                return;
            }

            if (++m_sphLoginPolls > 240) {
                m_sphLoginTimer->stop();
                m_sphLoginPolls = 0;
                emit sphLoginMessage(QStringLiteral("视频号登录超时，请重试"), true);
                return;
            }

            const QString cookie = AndroidUtils::peekSphLoginCookie();
            if (cookie.isEmpty())
                return;
            if (cookie == m_sphLastCookie)
                return;
            m_sphLastCookie = cookie;

            // 只做验证并记录结果，绝不自动关闭登录页。
            // 关闭时机完全交给用户，避免「闪一下就没了」。
            m_sph->setCredential(cookie);
            m_sph->verify([this](bool ok, const QString &message) {
                AndroidUtils::logSph(QStringLiteral("verify ok=%1 msg=%2")
                                         .arg(ok ? QStringLiteral("true") : QStringLiteral("false"),
                                              message));
                if (ok) {
                    if (m_sphLoginTimer)
                        m_sphLoginTimer->stop();
                    m_sphLoginPolls = 0;
                    emit sphLoginChanged();
                    emit sphLoginMessage(
                        m_sph->nickname().isEmpty()
                            ? QStringLiteral("登录成功，请点右上角关闭本页")
                            : QStringLiteral("登录成功（%1），请点右上角关闭本页")
                                  .arg(m_sph->nickname()),
                        false);
                } else {
                    emit sphLoginChanged();
                }
            });
        });
    }
    m_sphLoginPolls = 0;
    m_sphLastCookie.clear();
    m_sphLoginTimer->start();
    emit sphLoginMessage(QStringLiteral("请在打开的网页中扫码登录腾讯元宝"), false);
#else
    QDesktopServices::openUrl(QUrl(QStringLiteral("https://yuanbao.tencent.com/")));
    emit sphLoginMessage(
        QStringLiteral("请在浏览器登录元宝后，把 Cookie 粘贴回设置页"), false);
#endif
}

void BiliClient::checkUpdate()
{
    m_silentCheck = false;
    checkUpdateImpl();
}

void BiliClient::checkUpdateSilently()
{
    m_silentCheck = true;
    checkUpdateImpl();
}

void BiliClient::checkUpdateImpl()
{
    const bool silent = m_silentCheck;
    QNetworkRequest req(QUrl(QStringLiteral("https://api.github.com/repos/Li-Zhengyu/BiliDownloader/releases/latest")));
    req.setRawHeader("User-Agent", userAgent().toUtf8());
    req.setRawHeader("Accept", "application/vnd.github+json");
    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, silent] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            // 静默检查失败不打扰用户
            if (!silent)
                emit updateFailed(QStringLiteral("检查更新失败：%1").arg(reply->errorString()));
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QString tag = root.value(QStringLiteral("tag_name")).toString();
        const QString htmlUrl = root.value(QStringLiteral("html_url")).toString();
        const QString body = root.value(QStringLiteral("body")).toString();
        if (tag.isEmpty()) {
            if (!silent)
                emit updateFailed(QStringLiteral("检查更新失败：返回数据异常"));
            return;
        }
        const bool forced = body.contains(QStringLiteral("[force]"))
                            || body.contains(QStringLiteral("[强制]"));
        auto parts = [](QString v) {
            v.remove(QLatin1Char('v'), Qt::CaseInsensitive).remove(QLatin1Char('V'));
            QList<int> out;
            for (const QString &s : v.split(QLatin1Char('.')))
                out << s.toInt();
            while (out.size() < 3)
                out << 0;
            return out;
        };
        const QList<int> remote = parts(tag);
        const QList<int> current = parts(QStringLiteral(BILI_APP_VERSION));
        if (remote <= current) {
            emit updateNone();
            return;
        }

        // 从 Release 附件里挑出安装包：优先匹配平台专属命名，其次任意同名后缀
        QString downloadUrl;
        int bestScore = -1;
        const QJsonArray assets = root.value(QStringLiteral("assets")).toArray();
        for (const QJsonValue &value : assets) {
            const QJsonObject asset = value.toObject();
            const QString name = asset.value(QStringLiteral("name")).toString();
            const QString dl = asset.value(QStringLiteral("browser_download_url")).toString();
            if (dl.isEmpty())
                continue;
            int score = -1;
#ifdef Q_OS_ANDROID
            if (name.endsWith(QStringLiteral(".apk"), Qt::CaseInsensitive))
                score = name.contains(QStringLiteral("arm64"), Qt::CaseInsensitive) ? 3 : 2;
#else
            if (name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
                score = name.contains(QStringLiteral("setup"), Qt::CaseInsensitive) ? 3 : 2;
#endif
            if (score > bestScore) {
                bestScore = score;
                downloadUrl = dl;
            }
        }

        m_updateVersion = tag;
        m_updateForced = forced;
        m_updateHasInstaller = bestScore > 0;
        // 没有安装包附件时退回发布页：QML 会改为「打开发布页」而不是下载
        emit updateFound(tag, m_updateHasInstaller ? downloadUrl : htmlUrl,
                         body.left(900), forced);

        // 有安装包就在后台静默下载，下载完成后再由用户点一次「立即安装」
        if (m_updateHasInstaller) {
            QTimer::singleShot(1200, this, [this, downloadUrl] {
                if (!m_updatePath.isEmpty() || m_updateReply)
                    return;
                downloadUpdate(downloadUrl);
            });
        }
    });
}

void BiliClient::downloadUpdate(const QString &url)
{
    if (m_updateReply)
        return;
    if (url.isEmpty()) {
        emit updateDownloadFailed(QStringLiteral("更新地址无效"));
        return;
    }

    QString name = QUrl(url).fileName();
#ifdef Q_OS_ANDROID
    if (name.isEmpty() || !name.endsWith(QStringLiteral(".apk"), Qt::CaseInsensitive))
        name = QStringLiteral("BiliDownloader-update.apk");
#else
    if (name.isEmpty() || !name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
        name = QStringLiteral("BiliDownloader-update-setup.exe");
#endif

    const QString dirPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                            + QStringLiteral("/updates");
    QDir().mkpath(dirPath);
    const QString target = dirPath + QLatin1Char('/') + name;
    if (QFile::exists(target))
        QFile::remove(target);

    m_updateFile = new QFile(target, this);
    if (!m_updateFile->open(QIODevice::WriteOnly)) {
        m_updateFile->deleteLater();
        m_updateFile = nullptr;
        emit updateDownloadFailed(QStringLiteral("无法写入安装包，请检查存储空间"));
        return;
    }

    m_updatePath.clear();
    m_updatePercent = 0;
    emit updateProgress(0);

    QNetworkRequest req{QUrl(url)};
    req.setRawHeader("User-Agent", userAgent().toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);

    m_updateReply = m_nam->get(req);
    connect(m_updateReply, &QNetworkReply::readyRead, this, [this] {
        if (m_updateFile && m_updateReply)
            m_updateFile->write(m_updateReply->readAll());
    });
    connect(m_updateReply, &QNetworkReply::downloadProgress, this,
            [this](qint64 received, qint64 total) {
        if (total <= 0)
            return;
        const int p = int(received * 100 / total);
        if (p != m_updatePercent) {
            m_updatePercent = p;
            emit updateProgress(p);
        }
    });
    connect(m_updateReply, &QNetworkReply::finished, this, [this] {
        QNetworkReply *reply = m_updateReply;
        m_updateReply = nullptr;
        const bool cancelled = reply && reply->error() == QNetworkReply::OperationCanceledError;
        if (m_updateFile) {
            if (!cancelled && reply && reply->bytesAvailable() > 0)
                m_updateFile->write(reply->readAll());
            m_updateFile->close();
        }
        const QString path = m_updateFile ? m_updateFile->fileName() : QString();
        if (m_updateFile) {
            m_updateFile->deleteLater();
            m_updateFile = nullptr;
        }
        const bool ok = reply && reply->error() == QNetworkReply::NoError;
        if (reply)
            reply->deleteLater();

        if (cancelled) {
            m_updatePercent = 0;
            if (!path.isEmpty())
                QFile::remove(path);
            emit updateProgress(0);
            return;
        }
        if (!ok || path.isEmpty() || QFileInfo(path).size() < 4096 || !isInstallerFile(path)) {
            if (!path.isEmpty())
                QFile::remove(path);
            m_updatePercent = 0;
            emit updateProgress(0);
            emit updateDownloadFailed(QStringLiteral("更新包下载失败，请重试"));
            return;
        }
        m_updatePath = path;
        m_updatePercent = 100;
        emit updateProgress(100);
        emit updateReady(path);
    });
}

void BiliClient::installUpdate()
{
    if (m_updatePath.isEmpty())
        return;
#ifdef Q_OS_ANDROID
    // 系统安装器会自行接手，应用不需要退出（安装完成后进程会被替换）
    if (!AndroidUtils::installApk(m_updatePath))
        emit updateInstallFailed(m_updatePath);
#else
    // 桌面端：安装程序需要覆盖 exe，先退出自身再运行
    const QString installer = m_updatePath;
    QProcess::startDetached(installer, {});
    quitForUpdate();
#endif
}

void BiliClient::quitForUpdate()
{
#ifndef Q_OS_ANDROID
    QTimer::singleShot(120, qApp, &QCoreApplication::quit);
#endif
}

void BiliClient::dismissUpdate()
{
    // 下载中的任务不打断，让它在后台继续；已完成的安装包保留待用
}

void BiliClient::cancelUpdate()
{
    if (m_updateReply) {
        m_updateReply->abort();
        return;
    }
    // 仅清理「下载失败 / 半成品」；已校验完成的安装包保留，方便用户稍后安装
    if (!m_updatePath.isEmpty()) {
        QFile::remove(m_updatePath);
        m_updatePath.clear();
    }
    m_updatePercent = 0;
    emit updateProgress(0);
}

void BiliClient::parseNow(const QString &text)
{
    // 视频号与 B站是两条完全不同的解析链路，先分流
    if (SphClient::isSphUrl(text)) {
        m_sph->parse(text);
        return;
    }

    // 分享文本可能带中文标题/空格，先截出链接再解析
    const QString url = extractUrl(text);

    QString id = extractVideoId(text);
    if (!id.isEmpty()) {
        fetchView(id);
        return;
    }
    if (!url.isEmpty() && isShortLink(url)) {
        resolveShortLink(url, 0);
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

        // 当前链接指向的分P（?p=N），默认只选中这一P
        const int currentPage = qBound(1, m_requestedPage, qMax(1, pages.size()));
        info[QStringLiteral("currentPage")] = currentPage;
        qint64 currentCid = 0;
        if (!pages.isEmpty())
            currentCid = pages.at(currentPage - 1).toMap().value(QStringLiteral("cid")).toLongLong();
        info[QStringLiteral("currentCid")] = currentCid;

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
                    m[QStringLiteral("cover")] = arc.value(QStringLiteral("pic")).toString();
                    m[QStringLiteral("checked")] = m.value(QStringLiteral("cid")).toLongLong() == currentCid;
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

        finishParse(info);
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
                m[QStringLiteral("cover")] = a.value(QStringLiteral("cover")).toString();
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

            finishParse(updated);
        });
    };

    (*loadPage)(1);
}

void BiliClient::finishParse(const QVariantMap &info)
{
    const QString bvid = info.value(QStringLiteral("bvid")).toString();
    const qint64 cid = info.value(QStringLiteral("currentCid")).toLongLong();
    if (bvid.isEmpty() || cid <= 0) {
        setBusy(false);
        emit parsed(info);
        return;
    }

    // 附带当前这一P的可用字幕语言（合集以当前集为准），供下载前选择
    const int gen = m_generation;
    fetchSubtitles(bvid, cid, [this, gen, info](bool ok, const QVariantList &list, const QString &) {
        if (gen != m_generation)
            return;
        QVariantList langs;
        QStringList seen;
        if (ok) {
            for (const QVariant &v : list) {
                const QVariantMap m = v.toMap();
                const QString lan = m.value(QStringLiteral("lan")).toString();
                if (lan.isEmpty() || seen.contains(lan))
                    continue;
                seen.append(lan);
                const QString doc = m.value(QStringLiteral("lanDoc")).toString();
                QVariantMap e;
                e[QStringLiteral("lan")] = lan;
                e[QStringLiteral("lanDoc")] = doc;
                e[QStringLiteral("ai")] = lan.startsWith(QStringLiteral("ai-"))
                        || doc.contains(QStringLiteral("自动生成"))
                        || doc.contains(QStringLiteral("AI"));
                langs.append(e);
            }
        }
        QVariantMap out = info;
        out[QStringLiteral("subtitleLangs")] = langs;
        setBusy(false);
        emit parsed(out);
    });
}

// ============ 登录 ============

void BiliClient::loadLogin()
{
    QSettings s(QString::fromLatin1(kLoginOrg), QString::fromLatin1(kLoginApp));
    m_sessdata = s.value(QStringLiteral("login/sessdata")).toString();
    m_biliJct = s.value(QStringLiteral("login/biliJct")).toString();
    m_dedeUserId = s.value(QStringLiteral("login/dedeUserId")).toString();
    m_userName = s.value(QStringLiteral("login/userName")).toString();
}

void BiliClient::saveLogin()
{
    QSettings s(QString::fromLatin1(kLoginOrg), QString::fromLatin1(kLoginApp));
    s.setValue(QStringLiteral("login/sessdata"), m_sessdata);
    s.setValue(QStringLiteral("login/biliJct"), m_biliJct);
    s.setValue(QStringLiteral("login/dedeUserId"), m_dedeUserId);
    s.setValue(QStringLiteral("login/userName"), m_userName);
}

QString BiliClient::cookieHeader() const
{
    QString cookie = QStringLiteral("buvid3=%1").arg(buvid3());
    if (!m_sessdata.isEmpty()) {
        cookie += QStringLiteral("; SESSDATA=%1").arg(m_sessdata);
        if (!m_biliJct.isEmpty())
            cookie += QStringLiteral("; bili_jct=%1").arg(m_biliJct);
        if (!m_dedeUserId.isEmpty())
            cookie += QStringLiteral("; DedeUserID=%1").arg(m_dedeUserId);
    }
    return cookie;
}

void BiliClient::startQrLogin()
{
    stopQrLogin();
    m_qrStatus = QStringLiteral("正在获取二维码…");
    emit qrStateChanged();

    QNetworkReply *reply = m_nam->get(makeRequest(
        QUrl(QStringLiteral("https://passport.bilibili.com/x/passport-login/web/qrcode/generate")), buvid3()));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        m_qrKey = data.value(QStringLiteral("qrcode_key")).toString();
        const QString url = data.value(QStringLiteral("url")).toString();
        if (m_qrKey.isEmpty() || url.isEmpty()) {
            m_qrStatus = QStringLiteral("获取二维码失败：%1").arg(apiMessage(root));
            emit qrStateChanged();
            emit loginMessage(m_qrStatus, true);
            return;
        }
        m_qrImage = QStringLiteral("https://api.qrserver.com/v1/create-qr-code/?size=320x320&data=")
                    + QString::fromLatin1(QUrl::toPercentEncoding(url));
        m_qrStatus = QStringLiteral("请使用 B站 App 扫码登录");
        m_qrTimer = new QTimer(this);
        m_qrTimer->setSingleShot(true);
        connect(m_qrTimer, &QTimer::timeout, this, &BiliClient::pollQr);
        m_qrTimer->start(1200);
        emit qrStateChanged();
    });
}

void BiliClient::stopQrLogin()
{
    if (m_qrTimer) {
        m_qrTimer->stop();
        m_qrTimer->deleteLater();
        m_qrTimer = nullptr;
        emit qrStateChanged();
    }
}

void BiliClient::startWebLogin()
{
#ifdef Q_OS_ANDROID
    AndroidUtils::startWebLogin();
    if (!m_webLoginTimer) {
        m_webLoginTimer = new QTimer(this);
        m_webLoginTimer->setInterval(700);
        connect(m_webLoginTimer, &QTimer::timeout, this, [this] {
            const QString cookie = AndroidUtils::takeWebLoginCookie();
            if (cookie.isEmpty()) {
                // 最多等待 5 分钟
                if (++m_webLoginPolls > 430) {
                    m_webLoginTimer->stop();
                    emit loginMessage(QStringLiteral("网页登录超时，请重试"), true);
                }
                return;
            }
            m_webLoginTimer->stop();
            m_webLoginPolls = 0;
            if (cookie == QStringLiteral("__cancel__"))
                emit loginMessage(QStringLiteral("已取消登录"), true);
            else if (!loginWithCookie(cookie))
                emit loginMessage(QStringLiteral("登录失败：未获取到 SESSDATA"), true);
        });
    }
    m_webLoginPolls = 0;
    m_webLoginTimer->start();
    emit loginMessage(QStringLiteral("请在打开的网页中登录 B站账号"), false);
#else
    QDesktopServices::openUrl(QUrl(QStringLiteral("https://passport.bilibili.com/login")));
    emit loginMessage(QStringLiteral("请在浏览器中登录后，把 Cookie 粘贴回应用"), false);
#endif
}

void BiliClient::pollQr()
{
    if (m_qrKey.isEmpty())
        return;

    QUrl url(QStringLiteral("https://passport.bilibili.com/x/passport-login/web/qrcode/poll"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("qrcode_key"), m_qrKey);
    url.setQuery(q);

    QNetworkReply *reply = m_nam->get(makeRequest(url, buvid3()));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        const int code = data.value(QStringLiteral("code")).toInt(-1);
        const QString redirect = data.value(QStringLiteral("url")).toString();

        if (code == 0) {
            // 凭据可能出现在 data.url 查询参数或 Set-Cookie 响应头中
            const QUrlQuery rq{QUrl(redirect)};
            m_sessdata = rq.queryItemValue(QStringLiteral("SESSDATA"), QUrl::FullyDecoded);
            m_biliJct = rq.queryItemValue(QStringLiteral("bili_jct"), QUrl::FullyDecoded);
            m_dedeUserId = rq.queryItemValue(QStringLiteral("DedeUserID"), QUrl::FullyDecoded);

            const QList<QNetworkCookie> cookies =
                reply->header(QNetworkRequest::SetCookieHeader).value<QList<QNetworkCookie>>();
            for (const QNetworkCookie &c : cookies) {
                const QString name = QString::fromUtf8(c.name());
                const QString value = QString::fromUtf8(c.value());
                if (name == QStringLiteral("SESSDATA"))
                    m_sessdata = value;
                else if (name == QStringLiteral("bili_jct"))
                    m_biliJct = value;
                else if (name == QStringLiteral("DedeUserID"))
                    m_dedeUserId = value;
            }
            if (m_sessdata.isEmpty()) {
                m_qrStatus = QStringLiteral("登录失败：未获取到凭据");
                stopQrLogin();
                emit loginMessage(m_qrStatus, true);
                return;
            }
            saveLogin();
            m_qrStatus = QStringLiteral("登录成功");
            m_mixinKey.clear();
            m_wbiExpire = 0;
            m_loginRetries = 0;
            stopQrLogin();
            emit loginChanged();
            emit loginMessage(QStringLiteral("登录成功"), false);
            refreshLogin();
            return;
        }

        if (code == 86090)
            m_qrStatus = QStringLiteral("已扫码，请在手机上确认");
        else if (code == 86038) {
            m_qrStatus = QStringLiteral("二维码已过期，请重新获取");
            stopQrLogin();
            emit loginMessage(m_qrStatus, true);
            return;
        } else
            m_qrStatus = QStringLiteral("请使用 B站 App 扫码登录");
        emit qrStateChanged();

        if (m_qrTimer)
            m_qrTimer->start(1500);
    });
}

bool BiliClient::loginWithCookie(const QString &raw)
{
    const QString text = raw.trimmed();
    if (text.isEmpty())
        return false;

    auto extract = [](const QStringList &parts, const QString &key) {
        for (const QString &p : parts) {
            const int eq = p.indexOf(QLatin1Char('='));
            if (eq <= 0)
                continue;
            if (p.left(eq).trimmed().compare(key, Qt::CaseInsensitive) == 0)
                return p.mid(eq + 1).trimmed();
        }
        return QString();
    };

    if (!text.contains(QLatin1Char('=')) && text.size() >= 16) {
        m_sessdata = text;
        m_biliJct.clear();
        m_dedeUserId.clear();
    } else {
        const QStringList parts = text.split(QLatin1Char(';'));
        const QString sess = extract(parts, QStringLiteral("SESSDATA"));
        if (sess.isEmpty())
            return false;
        m_sessdata = sess;
        m_biliJct = extract(parts, QStringLiteral("bili_jct"));
        m_dedeUserId = extract(parts, QStringLiteral("DedeUserID"));
    }

    saveLogin();
    m_mixinKey.clear();
    m_wbiExpire = 0;
    m_loginRetries = 0;
    emit loginChanged();
    emit loginMessage(QStringLiteral("登录成功"), false);
    refreshLogin();
    return true;
}

void BiliClient::logout()
{
    m_sessdata.clear();
    m_biliJct.clear();
    m_dedeUserId.clear();
    m_userName.clear();
    m_loginRetries = 0;
    saveLogin();
    m_mixinKey.clear();
    m_wbiExpire = 0;
#ifdef Q_OS_ANDROID
    // 清除内置网页登录留下的 Cookie，避免下次自动登录旧账号
    AndroidUtils::clearWebLoginCookies();
#endif
    emit loginChanged();
    emit loginMessage(QStringLiteral("已退出登录"), false);
}

void BiliClient::refreshLogin()
{
    QNetworkReply *reply = m_nam->get(
        makeRequest(QUrl(QStringLiteral("https://api.bilibili.com/x/web-interface/nav")), buvid3()));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();

        const QJsonObject wbi = data.value(QStringLiteral("wbi_img")).toObject();
        const QString img = wbi.value(QStringLiteral("img_url")).toString();
        const QString sub = wbi.value(QStringLiteral("sub_url")).toString();
        if (!img.isEmpty() && !sub.isEmpty()) {
            auto nameOf = [](const QString &u) {
                QString base = u.section(QLatin1Char('/'), -1);
                return base.section(QLatin1Char('.'), 0, 0);
            };
            const QString lookup = nameOf(img) + nameOf(sub);
            static const int tab[32] = {46, 47, 18, 2, 53, 8, 23, 32, 15, 50, 10, 31, 58, 3, 45, 35,
                                        27, 43, 5, 49, 33, 9, 42, 19, 29, 28, 14, 39, 12, 38, 41, 13};
            if (lookup.size() >= 64) {
                QString key;
                for (int i = 0; i < 32; ++i)
                    key += lookup.at(tab[i]);
                m_mixinKey = key;
                m_wbiExpire = QDateTime::currentSecsSinceEpoch() + 1800;
            }
        }

        if (data.value(QStringLiteral("isLogin")).toBool()) {
            m_loginRetries = 0;
            const QString name = data.value(QStringLiteral("uname")).toString();
            if (!name.isEmpty() && name != m_userName) {
                m_userName = name;
                saveLogin();
                emit loginChanged();
            }
        } else if (!m_sessdata.isEmpty() && m_loginRetries < 2) {
            // 刚登录时凭据可能还没在服务端生效，稍后重试，避免界面显示未登录
            ++m_loginRetries;
            QTimer::singleShot(1500, this, &BiliClient::refreshLogin);
        } else if (!m_sessdata.isEmpty()) {
            m_userName.clear();
            emit loginChanged();
        }
    });
}

// ============ 播放地址 ============

void BiliClient::ensureWbi(std::function<void()> cb)
{
    if (!m_mixinKey.isEmpty() && QDateTime::currentSecsSinceEpoch() < m_wbiExpire) {
        cb();
        return;
    }
    QNetworkReply *reply = m_nam->get(
        makeRequest(QUrl(QStringLiteral("https://api.bilibili.com/x/web-interface/nav")), buvid3()));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cb] {
        reply->deleteLater();
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        const QJsonObject wbi = data.value(QStringLiteral("wbi_img")).toObject();
        const QString img = wbi.value(QStringLiteral("img_url")).toString();
        const QString sub = wbi.value(QStringLiteral("sub_url")).toString();
        if (!img.isEmpty() && !sub.isEmpty()) {
            auto nameOf = [](const QString &u) {
                QString base = u.section(QLatin1Char('/'), -1);
                return base.section(QLatin1Char('.'), 0, 0);
            };
            const QString lookup = nameOf(img) + nameOf(sub);
            static const int tab[32] = {46, 47, 18, 2, 53, 8, 23, 32, 15, 50, 10, 31, 58, 3, 45, 35,
                                        27, 43, 5, 49, 33, 9, 42, 19, 29, 28, 14, 39, 12, 38, 41, 13};
            if (lookup.size() >= 64) {
                QString key;
                for (int i = 0; i < 32; ++i)
                    key += lookup.at(tab[i]);
                m_mixinKey = key;
                m_wbiExpire = QDateTime::currentSecsSinceEpoch() + 1800;
            }
        }
        cb();
    });
}

QString BiliClient::signUrl(const QString &url) const
{
    if (m_mixinKey.isEmpty())
        return url;

    const QUrl u(url);
    QUrlQuery query(u);
    QMap<QString, QString> params;
    for (const auto &item : query.queryItems(QUrl::FullyDecoded))
        params.insert(item.first, item.second);
    params.remove(QStringLiteral("w_rid"));
    params.insert(QStringLiteral("wts"), QString::number(QDateTime::currentSecsSinceEpoch()));

    QStringList pairs;
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
        pairs << QString::fromLatin1(QUrl::toPercentEncoding(it.key()))
                     + QStringLiteral("=")
                     + QString::fromLatin1(QUrl::toPercentEncoding(it.value()));
    const QString raw = pairs.join(QLatin1Char('&'));
    const QString wrid = QString::fromLatin1(
        QCryptographicHash::hash((raw + m_mixinKey).toUtf8(), QCryptographicHash::Md5).toHex());
    return u.scheme() + QStringLiteral("://") + u.host() + u.path() + QLatin1Char('?') + raw
           + QStringLiteral("&w_rid=") + wrid;
}

void BiliClient::fetchPlayUrl(const QString &bvid, qint64 cid, int qn, bool audioOnly,
                              bool preferSingleFile, PlayUrlCallback cb)
{
    ensureWbi([this, bvid, cid, qn, audioOnly, preferSingleFile, cb] {
        if (preferSingleFile && !audioOnly) {
            requestDurl(bvid, cid, qMin(qn, 80), [this, bvid, cid, qn, audioOnly, cb](bool ok, const QVariantMap &data, const QString &err) {
                if (ok && !data.value(QStringLiteral("durl")).toString().isEmpty()) {
                    cb(true, data, QString());
                    return;
                }
                requestDash(bvid, cid, qn, audioOnly, [cb, err](bool ok2, const QVariantMap &d2, const QString &e2) {
                    if (ok2)
                        cb(true, d2, QString());
                    else
                        cb(false, QVariantMap(), e2.isEmpty() ? err : e2);
                });
            });
            return;
        }

        requestDash(bvid, cid, qn, audioOnly, [this, bvid, cid, qn, cb](bool ok, const QVariantMap &data, const QString &err) {
            if (ok) {
                cb(true, data, QString());
                return;
            }
            requestDurl(bvid, cid, qn, [cb, err](bool ok2, const QVariantMap &d2, const QString &e2) {
                if (ok2 && !d2.value(QStringLiteral("durl")).toString().isEmpty())
                    cb(true, d2, QString());
                else
                    cb(false, QVariantMap(), e2.isEmpty() ? err : e2);
            });
        });
    });
}

void BiliClient::requestDash(const QString &bvid, qint64 cid, int qn, bool audioOnly, PlayUrlCallback cb)
{
    QString url = QStringLiteral("https://api.bilibili.com/x/player/wbi/playurl?bvid=%1&cid=%2&qn=%3&fnval=4048&fourk=1")
                      .arg(bvid).arg(cid).arg(qn);
    if (!loggedIn())
        url += QStringLiteral("&try_look=1");
    url = signUrl(url);

    QNetworkReply *reply = m_nam->get(makeRequest(QUrl(url), buvid3()));
    connect(reply, &QNetworkReply::finished, this, [reply, audioOnly, cb] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            cb(false, QVariantMap(), QStringLiteral("获取播放地址失败：%1").arg(reply->errorString()));
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        if (root.value(QStringLiteral("code")).toInt(-1) != 0) {
            cb(false, QVariantMap(), QStringLiteral("接口错误：%1").arg(apiMessage(root)));
            return;
        }
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        const QJsonObject dash = data.value(QStringLiteral("dash")).toObject();
        const QVariantList videos = parseStreams(dash.value(QStringLiteral("video")).toArray());
        const QVariantList audios = parseStreams(dash.value(QStringLiteral("audio")).toArray());

        QVariantMap result;
        result[QStringLiteral("quality")] = data.value(QStringLiteral("quality")).toInt();
        result[QStringLiteral("video")] = videos;
        result[QStringLiteral("audio")] = audios;

        if (audioOnly && audios.isEmpty()) {
            cb(false, QVariantMap(), QStringLiteral("未获取到音频流"));
            return;
        }
        if (!audioOnly && (videos.isEmpty() || audios.isEmpty())) {
            cb(false, QVariantMap(), QStringLiteral("未获取到可用视频流"));
            return;
        }
        cb(true, result, QString());
    });
}

void BiliClient::requestDurl(const QString &bvid, qint64 cid, int qn, PlayUrlCallback cb)
{
    QString url = QStringLiteral("https://api.bilibili.com/x/player/playurl?bvid=%1&cid=%2&qn=%3&fnval=0&fourk=1")
                      .arg(bvid).arg(cid).arg(qn);
    QNetworkReply *reply = m_nam->get(makeRequest(QUrl(url), buvid3()));
    connect(reply, &QNetworkReply::finished, this, [reply, cb] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            cb(false, QVariantMap(), QStringLiteral("获取单文件地址失败：%1").arg(reply->errorString()));
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        if (root.value(QStringLiteral("code")).toInt(-1) != 0) {
            cb(false, QVariantMap(), QStringLiteral("接口错误：%1").arg(apiMessage(root)));
            return;
        }
        const QJsonObject data = root.value(QStringLiteral("data")).toObject();
        const QJsonArray durl = data.value(QStringLiteral("durl")).toArray();
        QVariantMap result;
        result[QStringLiteral("quality")] = data.value(QStringLiteral("quality")).toInt();
        if (!durl.isEmpty()) {
            const QJsonObject d = durl.first().toObject();
            const QStringList urls = d.value(QStringLiteral("url")).toString()
                                         .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            result[QStringLiteral("durl")] = urls.isEmpty() ? QString() : urls.first().trimmed();
            result[QStringLiteral("durlSize")] = d.value(QStringLiteral("size")).toVariant();
        }
        cb(!result.value(QStringLiteral("durl")).toString().isEmpty(), result,
           QStringLiteral("未获取到单文件地址"));
    });
}

void BiliClient::fetchSubtitles(const QString &bvid, qint64 cid, SubtitleCallback cb)
{
    // 同一分P短时间内再次请求，接口会返回空字幕；复用解析时拿到的结果
    const QString cacheKey = bvid + QLatin1Char('|') + QString::number(cid);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const auto cached = m_subtitleCache.constFind(cacheKey);
    if (cached != m_subtitleCache.constEnd() && !cached->isEmpty()
        && now - m_subtitleCacheTime.value(cacheKey) < 900) {
        cb(true, *cached, QString());
        return;
    }
    ensureWbi([this, bvid, cid, cb, cacheKey] {
        const QString url = signUrl(QStringLiteral("https://api.bilibili.com/x/player/wbi/v2?bvid=%1&cid=%2")
                                        .arg(bvid).arg(cid));
        QNetworkReply *reply = m_nam->get(makeRequest(QUrl(url), buvid3()));
        connect(reply, &QNetworkReply::finished, this, [this, reply, cb, cacheKey] {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError) {
                cb(false, QVariantList(), QStringLiteral("获取字幕失败：%1").arg(reply->errorString()));
                return;
            }
            const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
            if (root.value(QStringLiteral("code")).toInt(-1) != 0) {
                cb(false, QVariantList(), QStringLiteral("接口错误：%1").arg(apiMessage(root)));
                return;
            }
            const QJsonObject data = root.value(QStringLiteral("data")).toObject();
            const QJsonObject subObj = data.value(QStringLiteral("subtitle")).toObject();
            QJsonArray subs = subObj.value(QStringLiteral("subtitles")).toArray();
            // 部分接口把 AI 生成字幕单独放在 ai_subtitles
            const QJsonArray aiSubs = subObj.value(QStringLiteral("ai_subtitles")).toArray();
            for (const QJsonValue &v : aiSubs)
                subs.append(v);
            QStringList seen;
            QVariantList list;
            for (const QJsonValue &v : subs) {
                const QJsonObject s = v.toObject();
                QString u = s.value(QStringLiteral("subtitle_url")).toString();
                if (u.startsWith(QStringLiteral("//")))
                    u.prepend(QStringLiteral("https:"));
                if (u.isEmpty() || seen.contains(u))
                    continue;
                seen.append(u);
                QVariantMap m;
                const QString lan = s.value(QStringLiteral("lan")).toString();
                const QString lanDoc = s.value(QStringLiteral("lan_doc")).toString();
                m[QStringLiteral("lan")] = lan;
                m[QStringLiteral("lanDoc")] = lanDoc.isEmpty()
                        ? (lan.isEmpty() ? QStringLiteral("字幕") : languageName(lan))
                        : lanDoc;
                m[QStringLiteral("url")] = u;
                list.append(m);
            }
            // 没有字幕也视为成功返回空列表，由下载端决定跳过
            if (!list.isEmpty()) {
                m_subtitleCache[cacheKey] = list;
                m_subtitleCacheTime[cacheKey] = QDateTime::currentSecsSinceEpoch();
            }
            cb(true, list, QString());
        });
    });
}
