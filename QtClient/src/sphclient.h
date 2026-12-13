#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

/// 微信视频号解析器。
///
/// 视频号官方预览页（channels.weixin.qq.com/finder-preview）对匿名请求只下发
/// 元数据（标题/作者/封面/时间/互动数），视频流地址 h264VideoInfo.videoUrl
/// 需要 generalToken 才能返回。generalToken 由腾讯元宝（yuanbao.tencent.com）
/// 的解析接口换取，因此这里区分两种能力：
///   - 匿名：能出元数据，用于展示与确认
///   - 已登录元宝：能出视频直链，用于下载
///
/// 注意：元宝对匿名访客也会下发一批 Cookie（_qimei_* 等），且 hy_token 可能是
/// httpOnly。因此「Cookie 里有没有 hy_token」不能作为登录判据，必须调
/// /api/getuserinfo 让服务端确认（未登录返回 401）。
class SphClient : public QObject
{
    Q_OBJECT
public:
    explicit SphClient(QNetworkAccessManager *nam, QObject *parent = nullptr);

    /// 是否为视频号链接（weixin.qq.com/sph/xxx 或 channels.weixin.qq.com 预览页）
    static bool isSphUrl(const QString &text);
    /// 从分享文本中提取视频号短链 ID（如 AKo4YSKzM3），失败返回空
    static QString extractSphId(const QString &text);

    /// 本地是否存有 Cookie（仅代表「填过」，不代表有效）
    bool hasCredential() const { return !m_cookie.trimmed().isEmpty(); }
    /// 是否已通过服务端验证（真正可用的登录态）
    bool verified() const { return m_verified; }
    QString credential() const { return m_cookie; }
    /// 已登录账号的昵称（验证通过后填充）
    QString nickname() const { return m_nickname; }

    /// 保存元宝 Cookie；空串表示清除。保存后不自动信任，需再调 verify()
    void setCredential(const QString &cookie);
    /// 清除本地登录态
    void clearCredential();

    /// 调 /api/getuserinfo 校验登录态是否真的有效
    void verify(std::function<void(bool ok, const QString &message)> done);

    /// 解析视频号链接；成功发 parsed()，失败发 failed()
    void parse(const QString &input);

signals:
    void parsed(const QVariantMap &info);
    void failed(const QString &message);
    /// 拿到元数据但缺少登录态，视频不可下载
    void needCredential(const QVariantMap &info);
    /// 登录态校验结果（供界面刷新）
    void credentialChecked(bool ok, const QString &message);

private:
    void fetchFeed(const QString &shortId, int depth);
    void fetchVideoViaYuanbao(const QVariantMap &info, const QString &shareUrl);
    /// 用元宝换来的 token/eid 再请求一次详情，这次才会下发视频直链
    void fetchFeedWithToken(const QVariantMap &info, const QString &token,
                            const QString &exportId);

    QNetworkAccessManager *m_nam = nullptr;
    QString m_cookie;
    QString m_nickname;
    /// 是否已通过服务端验证；进程内缓存，避免每次解析都多打一次接口
    bool m_verified = false;
    QString m_shortId;
    QString m_shareUrl;
    int m_generation = 0;
};
