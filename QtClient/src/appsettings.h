#pragma once

#include <QObject>
#include <QString>

/// 全局配置（QSettings 持久化）
class AppSettings : public QObject
{
    Q_OBJECT
    /// 应用版本号（由 CMake 生成，单一来源）
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString outputDir READ outputDir WRITE setOutputDir NOTIFY outputDirChanged)
    Q_PROPERTY(QString displayOutputDir READ displayOutputDir NOTIFY outputDirChanged)
    Q_PROPERTY(int quality READ quality WRITE setQuality NOTIFY qualityChanged)
    Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(QString subtitleLang READ subtitleLang WRITE setSubtitleLang
               NOTIFY subtitleLangChanged)
    Q_PROPERTY(int maxParallel READ maxParallel WRITE setMaxParallel NOTIFY maxParallelChanged)
    Q_PROPERTY(int retryCount READ retryCount WRITE setRetryCount NOTIFY retryCountChanged)
    Q_PROPERTY(int themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged)
    Q_PROPERTY(bool guideDone READ guideDone WRITE setGuideDone NOTIFY guideDoneChanged)
    Q_PROPERTY(bool tourDone READ tourDone WRITE setTourDone NOTIFY tourDoneChanged)
    /// 下载悬浮进度窗开关（仅 Android 生效）
    Q_PROPERTY(bool floatWindow READ floatWindow WRITE setFloatWindow NOTIFY floatWindowChanged)
    Q_PROPERTY(int windowWidth READ windowWidth NOTIFY windowSizeChanged)
    Q_PROPERTY(int windowHeight READ windowHeight NOTIFY windowSizeChanged)
    Q_PROPERTY(QString lastSessionJson READ lastSessionJson WRITE setLastSessionJson
               NOTIFY lastSessionJsonChanged)

public:
    static AppSettings *instance();

    QString appVersion() const;

    QString outputDir() const { return m_outputDir; }
    void setOutputDir(const QString &dir);

    QString displayOutputDir() const;

    int quality() const { return m_quality; }
    void setQuality(int q);

    /// 下载内容多选位掩码：1 视频、2 音频、4 字幕、8 合集打包
    int mode() const { return m_mode; }
    void setMode(int m);

    /// 上次选择的字幕语言（lan，如 zh-Hans / ai-en），解析新视频时若可用则沿用
    QString subtitleLang() const { return m_subtitleLang; }
    void setSubtitleLang(const QString &lan);

    int maxParallel() const { return m_maxParallel; }
    void setMaxParallel(int n);

    /// 失败自动重试次数（0-3）
    int retryCount() const { return m_retryCount; }
    void setRetryCount(int n);

    /// 主题：0 跟随系统，1 深色，2 浅色
    int themeMode() const { return m_themeMode; }
    void setThemeMode(int m);

    /// 是否已完成首启引导
    bool guideDone() const { return m_guideDone; }
    void setGuideDone(bool done);

    /// 是否已完成新手分步引导
    bool tourDone() const { return m_tourDone; }
    void setTourDone(bool done);

    /// 下载悬浮进度窗开关
    bool floatWindow() const { return m_floatWindow; }
    void setFloatWindow(bool on);

    /// 是否已获得悬浮窗权限（非 Android 恒为 false）
    Q_INVOKABLE bool canShowFloatWindow() const;

    /// 申请悬浮窗权限（跳系统授权页）
    Q_INVOKABLE void requestFloatWindowPermission() const;

    /// 上次窗口尺寸（0 表示未保存过）
    int windowWidth() const { return m_windowWidth; }
    int windowHeight() const { return m_windowHeight; }
    Q_INVOKABLE void saveWindowSize(int w, int h);

    /// 上次解析的会话（输入、视频信息、勾选分P），用于进程被系统回收后恢复
    QString lastSessionJson() const { return m_lastSessionJson; }
    void setLastSessionJson(const QString &json);

    Q_INVOKABLE void openUrl(const QString &url) const;

    /// 默认保存目录（各平台不同）
    static QString defaultOutputDir();

    Q_INVOKABLE void openOutputDir() const;

    /// 打开系统后台保活设置（仅 Android 生效）
    Q_INVOKABLE void openBatterySettings() const;

    /// 是否已允许后台高耗电/忽略电池优化（非 Android 恒为 true）
    Q_INVOKABLE bool isBatteryUnrestricted() const;

    /// 系统剪贴板文本（用于识别复制来的 B 站链接）
    Q_INVOKABLE QString clipboardText() const;

    /// 通知后台服务应用是否在前台（Android 后台保活用）
    Q_INVOKABLE void setAppVisible(bool visible) const;

signals:
    void outputDirChanged();
    void qualityChanged();
    void modeChanged();
    void subtitleLangChanged();
    void maxParallelChanged();
    void retryCountChanged();
    void themeModeChanged();
    void guideDoneChanged();
    void tourDoneChanged();
    void floatWindowChanged();
    void windowSizeChanged();
    void lastSessionJsonChanged();

private:
    explicit AppSettings(QObject *parent = nullptr);

    QString m_outputDir;
    int m_quality = 80;
    int m_mode = 1; // 位掩码：1 视频 2 音频 4 字幕 8 合集打包
    QString m_subtitleLang;
    int m_maxParallel = 3;
    int m_retryCount = 2;
    int m_themeMode = 1;
    bool m_guideDone = false;
    bool m_tourDone = false;
    bool m_floatWindow = false;
    int m_windowWidth = 0;
    int m_windowHeight = 0;
    QString m_lastSessionJson;
};
