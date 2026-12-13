#include <QFont>
#include <QGuiApplication>
#include <QIODevice>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQmlApplicationEngine>
#include <QQmlNetworkAccessManagerFactory>
#include <QQuickStyle>
#include <QTimer>
#include <qqml.h>

#include "appsettings.h"
#include "appversion.h"
#include "biliclient.h"
#include "downloadmanager.h"

/// 给 B站图片 CDN 补上 Referer，避免 QML Image 被防盗链拦截
class BiliNetworkAccessManager : public QNetworkAccessManager
{
public:
    using QNetworkAccessManager::QNetworkAccessManager;

protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *outgoingData) override
    {
        QNetworkRequest req(request);
        const QString host = req.url().host();
        if (host.endsWith(QStringLiteral("hdslb.com"))) {
            req.setRawHeader("Referer", BiliClient::referer().toUtf8());
            req.setRawHeader("User-Agent", BiliClient::userAgent().toUtf8());
        }
        return QNetworkAccessManager::createRequest(op, req, outgoingData);
    }
};

class BiliNetworkAccessManagerFactory : public QQmlNetworkAccessManagerFactory
{
public:
    QNetworkAccessManager *create(QObject *parent) override
    {
        return new BiliNetworkAccessManager(parent);
    }
};

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("BiliDownloader"));
    app.setApplicationDisplayName(QStringLiteral("B站下载器"));
    app.setOrganizationName(QStringLiteral("BiliDownloader"));
    app.setApplicationVersion(QStringLiteral(BILI_APP_VERSION));

    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QFont font = QGuiApplication::font();
    font.setFamilies({QStringLiteral("Microsoft YaHei UI"), QStringLiteral("PingFang SC"),
                      QStringLiteral("Noto Sans CJK SC"), QStringLiteral("Noto Sans SC")});
    QGuiApplication::setFont(font);

    qmlRegisterSingletonInstance("BiliDownloader", 1, 0, "BiliClient", BiliClient::instance());
    qmlRegisterSingletonInstance("BiliDownloader", 1, 0, "AppSettings", AppSettings::instance());
    qmlRegisterSingletonInstance("BiliDownloader", 1, 0, "DownloadManager", DownloadManager::instance());

    QTimer::singleShot(0, [] { BiliClient::instance()->refreshLogin(); });
    // 启动时校验视频号登录态：旧 Cookie 可能已失效，不能直接显示成「已登录」
    QTimer::singleShot(600, [] { BiliClient::instance()->refreshSphLogin(); });

    QQmlApplicationEngine engine;
    engine.setNetworkAccessManagerFactory(new BiliNetworkAccessManagerFactory);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(-1); }, Qt::QueuedConnection);

    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));

    return app.exec();
}
