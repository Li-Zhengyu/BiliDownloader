#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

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
class SphClient : public QObject
{
    Q_OBJECT
public:
    explicit SphClient(QNetworkAccessManager *nam, QObject *parent = nullptr);

    /// 是否为视频号链接（weixin.qq.com/sph/xxx 或 channels.weixin.qq.com 预览页）
    static bool isSphUrl(const QString &text);
    /// 从分享文本中提取视频号短链 ID（如 AKo4YSKzM3），失败返回空
    static QString extractSphId(const QString &text);

    /// 是否已配置元宝登录态
    bool hasCredential() const;
    /// 保存元宝 Cookie（含 hy_token / hy_user 等），空串表示清除
    void setCredential(const QString &cookie);
    QString credential() const { return m_cookie; }

    /// 解析视频号链接；成功发 parsed()，失败发 failed()
    void parse(const QString &input);

signals:
    void parsed(const QVariantMap &info);
    void failed(const QString &message);
    /// 拿到元数据但缺少登录态，视频不可下载
    void needCredential(const QVariantMap &info);

private:
    void fetchFeed(const QString &shortId, int depth);
    void fetchVideoViaYuanbao(const QVariantMap &info, const QString &shareUrl);
    /// 用元宝换来的 token/eid 再请求一次详情，这次才会下发视频直链
    void fetchFeedWithToken(const QVariantMap &info, const QString &token,
                            const QString &exportId);

    QNetworkAccessManager *m_nam = nullptr;
    QString m_cookie;
    QString m_shortId;
    QString m_shareUrl;
    int m_generation = 0;
};
