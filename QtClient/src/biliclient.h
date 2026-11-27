#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantMap>

class QNetworkReply;

/// B站接口访问：短链解析、BV/av 识别、视频信息（分P + 合集）
class BiliClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    explicit BiliClient(QObject *parent = nullptr);

    static BiliClient *instance();
    static QString userAgent();
    static QString referer();

    bool busy() const { return m_busy; }

    Q_INVOKABLE void parse(const QString &input);

signals:
    void busyChanged();
    void parsed(const QVariantMap &info);
    void failed(const QString &message);

private:
    void setBusy(bool busy);
    void parseNow(const QString &input);
    void resolveShortLink(const QString &url, int depth);
    void fetchView(const QString &id);
    void fetchSeasonSeries(const QVariantMap &info, long long mid, long long seasonId);

    QNetworkAccessManager *m_nam = nullptr;
    bool m_busy = false;
    int m_generation = 0;
};
