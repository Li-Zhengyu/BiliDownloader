#pragma once

#include <QObject>
#include <QString>

/// 全局配置（QSettings 持久化）
class AppSettings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString outputDir READ outputDir WRITE setOutputDir NOTIFY outputDirChanged)
    Q_PROPERTY(QString displayOutputDir READ displayOutputDir NOTIFY outputDirChanged)
    Q_PROPERTY(int quality READ quality WRITE setQuality NOTIFY qualityChanged)
    Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(int maxParallel READ maxParallel WRITE setMaxParallel NOTIFY maxParallelChanged)

public:
    static AppSettings *instance();

    QString outputDir() const { return m_outputDir; }
    void setOutputDir(const QString &dir);

    QString displayOutputDir() const;

    int quality() const { return m_quality; }
    void setQuality(int q);

    int mode() const { return m_mode; }
    void setMode(int m);

    int maxParallel() const { return m_maxParallel; }
    void setMaxParallel(int n);

    /// 默认保存目录（各平台不同）
    static QString defaultOutputDir();

    Q_INVOKABLE void openOutputDir() const;

signals:
    void outputDirChanged();
    void qualityChanged();
    void modeChanged();
    void maxParallelChanged();

private:
    explicit AppSettings(QObject *parent = nullptr);

    QString m_outputDir;
    int m_quality = 80;
    int m_mode = 0;
    int m_maxParallel = 3;
};
