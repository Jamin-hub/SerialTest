#ifndef ONLINEUPDATER_H
#define ONLINEUPDATER_H

#include <QObject>
#include <QJsonObject>
#include <QString>
#include <QWidget>
#include <functional>

class QProcess;
class QTimer;

// Checks the latest GitHub Release, downloads the Windows package and starts a
// small PowerShell helper that replaces the program files after the app exits.
// The portable preference.ini in the program directory is always preserved.
class OnlineUpdater : public QObject
{
    Q_OBJECT
public:
    explicit OnlineUpdater(QObject *parent = nullptr);
    ~OnlineUpdater() override;

    bool isBusy() const { return m_busy; }
    void checkForUpdates(QWidget *dialogParent);

    static QString normalizeVersion(QString version);
    static int compareVersions(const QString &a, const QString &b);
    static QString buildApplyScript(const QString &sourceDir, const QString &installDir,
                                    qint64 waitPid, const QString &exeName,
                                    const QString &stagingDir);

signals:
    void busyChanged(bool busy);
    void statusChanged(const QString &text);
    // total <= 0 means indeterminate progress; received < 0 means hide the bar.
    void progressChanged(qint64 received, qint64 total);

private:
    struct ReleaseInfo
    {
        QString tag;
        QString version;
        QString name;
        QString body;
        QString htmlUrl;
        QString assetName;
        QString assetUrl;
        qint64 assetSize = 0;
    };

    enum class State
    {
        Idle,
        Checking,
        Downloading,
        Extracting
    };

    void setBusy(bool busy);
    void setStatus(const QString &text);
    void fail(const QString &message, bool cleanup = true);
    void startProcess(const QString &program, const QStringList &args,
                      const std::function<void(int, const QByteArray &, const QByteArray &)> &done);
    void startCurl(const QStringList &args, const std::function<void(int, const QByteArray &, const QByteArray &)> &done);
    void runPowerShell(const QString &scriptPath, const QStringList &extraArgs,
                       const std::function<void(int, const QByteArray &)> &done);
    void handleReleaseJson(const QByteArray &data);
    void beginDownload(const ReleaseInfo &info);
    void finishDownload(int exitCode, const QByteArray &err);
    void beginExtract();
    void finishExtract(int exitCode, const QByteArray &err);
    void armUpdateAndRestart(const QString &sourceDir);
    void cleanupStaging();
    static bool pickWindowsAsset(const QJsonObject &release, ReleaseInfo *out, QString *error);

    QProcess *m_proc = nullptr;
    QTimer *m_progressTimer = nullptr;
    QWidget *m_parent = nullptr;
    State m_state = State::Idle;
    bool m_busy = false;
    bool m_detached = false;
    ReleaseInfo m_release;
    QString m_stagingDir;
    QString m_zipPath;
    QString m_extractDir;
    qint64 m_lastReportedBytes = -1;
};

#endif // ONLINEUPDATER_H
