#include "onlineupdater.h"
#include "mysettings.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMessageBox>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

namespace
{
const char *kApiLatest = "https://api.github.com/repos/Jamin-hub/SerialTest/releases/latest";

QString powerShellPath()
{
    const QString found = QStandardPaths::findExecutable(QStringLiteral("powershell.exe"));
    if(!found.isEmpty())
        return found;
    const QString root = qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows"));
    const QString fallback = root + QStringLiteral("/System32/WindowsPowerShell/v1.0/powershell.exe");
    return QFileInfo::exists(fallback) ? fallback : QStringLiteral("powershell.exe");
}

QString curlPath()
{
    const QString found = QStandardPaths::findExecutable(QStringLiteral("curl.exe"));
    if(!found.isEmpty())
        return found;
    const QString root = qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows"));
    const QString fallback = root + QStringLiteral("/System32/curl.exe");
    return QFileInfo::exists(fallback) ? fallback : QString();
}

QString psQuote(QString value)
{
    value.replace(QLatin1Char('\''), QStringLiteral("''"));
    return QLatin1Char('\'') + value + QLatin1Char('\'');
}

bool writeUtf8Bom(const QString &path, const QString &text)
{
    QFile file(path);
    if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    if(file.write("\xEF\xBB\xBF") != 3)
        return false;
    return file.write(text.toUtf8()) == text.toUtf8().size();
}

QString cleanError(const QByteArray &raw)
{
    QString text = QString::fromUtf8(raw).trimmed();
    if(text.size() > 600)
        text = text.left(600) + QStringLiteral("...");
    return text;
}

void removePathRecursively(const QString &path)
{
    if(path.isEmpty())
        return;
    QDir dir(path);
    if(dir.exists())
        dir.removeRecursively();
    else if(QFileInfo::exists(path))
        QFile::remove(path);
}
} // namespace

OnlineUpdater::OnlineUpdater(QObject *parent)
    : QObject(parent)
{
    m_progressTimer = new QTimer(this);
    m_progressTimer->setInterval(150);
    connect(m_progressTimer, &QTimer::timeout, this, [this]()
    {
        if(m_state != State::Downloading || m_zipPath.isEmpty())
            return;
        const qint64 size = QFileInfo(m_zipPath).size();
        if(size != m_lastReportedBytes)
        {
            m_lastReportedBytes = size;
            emit progressChanged(size, m_release.assetSize);
        }
    });
}

OnlineUpdater::~OnlineUpdater()
{
    if(m_proc && m_proc->state() != QProcess::NotRunning)
        m_proc->kill();
    if(!m_detached)
        cleanupStaging();
}

QString OnlineUpdater::normalizeVersion(QString version)
{
    version = version.trimmed();
    if(version.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
        version = version.mid(1);
    // Accept tags such as "release-0.3.6" as well: drop a non-numeric prefix.
    int firstDigit = 0;
    while(firstDigit < version.size() && !version.at(firstDigit).isDigit())
        ++firstDigit;
    return version.mid(firstDigit);
}

int OnlineUpdater::compareVersions(const QString &a, const QString &b)
{
    const QStringList pa = normalizeVersion(a).split(QLatin1Char('.'), Qt::SkipEmptyParts);
    const QStringList pb = normalizeVersion(b).split(QLatin1Char('.'), Qt::SkipEmptyParts);
    const int count = qMax(pa.size(), pb.size());
    static const QRegularExpression digits(QStringLiteral("^(\\d+)"));
    for(int i = 0; i < count; ++i)
    {
        const QRegularExpressionMatch ma = digits.match(i < pa.size() ? pa.at(i) : QStringLiteral("0"));
        const QRegularExpressionMatch mb = digits.match(i < pb.size() ? pb.at(i) : QStringLiteral("0"));
        const int va = ma.hasMatch() ? ma.captured(1).toInt() : 0;
        const int vb = mb.hasMatch() ? mb.captured(1).toInt() : 0;
        if(va != vb)
            return va < vb ? -1 : 1;
    }
    return 0;
}

QString OnlineUpdater::buildApplyScript(const QString &sourceDir, const QString &installDir,
                                        qint64 waitPid, const QString &exeName,
                                        const QString &stagingDir)
{
    const QString tmpl = QStringLiteral(R"PS1(
$ErrorActionPreference = 'Stop'
$waitPid = %1
$src = %2
$dst = %3
$exeName = %4
$staging = %5
try {
    if ($waitPid -gt 0) {
        try { Wait-Process -Id $waitPid -Timeout 60 -ErrorAction SilentlyContinue } catch {}
    }
    Start-Sleep -Milliseconds 600
    $keepIni = Join-Path $dst 'preference.ini'
    $tmpIni = Join-Path $env:TEMP ('SerialTest_pref_' + [guid]::NewGuid().ToString() + '.ini')
    $hadIni = Test-Path -LiteralPath $keepIni
    if ($hadIni) { Copy-Item -LiteralPath $keepIni -Destination $tmpIni -Force }
    $tries = 0
    while ($true) {
        & robocopy.exe $src $dst /E /COPY:DAT /R:2 /W:1 /XF preference.ini /NFL /NDL /NJH /NJS /NP | Out-Null
        $code = $LASTEXITCODE
        if ($code -lt 8) { break }
        $tries++
        if ($tries -ge 20) { throw ('Copy failed (robocopy exit code ' + $code + ')') }
        Start-Sleep -Milliseconds 500
    }
    $releasedExe = Join-Path $dst 'SerialTest.exe'
    if (($exeName -ine 'SerialTest.exe') -and (Test-Path -LiteralPath $releasedExe)) {
        Copy-Item -LiteralPath $releasedExe -Destination (Join-Path $dst $exeName) -Force
    }
    if ($hadIni) {
        Copy-Item -LiteralPath $tmpIni -Destination $keepIni -Force
        Remove-Item -LiteralPath $tmpIni -Force -ErrorAction SilentlyContinue
    }
    Start-Process -FilePath (Join-Path $dst $exeName) -WorkingDirectory $dst
    Start-Sleep -Milliseconds 900
    if (Test-Path -LiteralPath $staging) {
        Remove-Item -LiteralPath $staging -Recurse -Force -ErrorAction SilentlyContinue
    }
} catch {
    $msg = 'Update failed: ' + $_.Exception.Message
    try {
        Add-Type -AssemblyName PresentationFramework
        [System.Windows.MessageBox]::Show($msg, 'SerialTest Update') | Out-Null
    } catch {}
}
)PS1");
    return tmpl.arg(QString::number(waitPid), psQuote(sourceDir), psQuote(installDir),
                    psQuote(exeName), psQuote(stagingDir));
}

void OnlineUpdater::setBusy(bool busy)
{
    if(m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged(m_busy);
}

void OnlineUpdater::setStatus(const QString &text)
{
    emit statusChanged(text);
}

void OnlineUpdater::cleanupStaging()
{
    removePathRecursively(m_stagingDir);
}

void OnlineUpdater::fail(const QString &message, bool cleanup)
{
    if(m_progressTimer)
        m_progressTimer->stop();
    if(cleanup && !m_detached)
        cleanupStaging();
    m_state = State::Idle;
    emit progressChanged(-1, -1);
    setBusy(false);
    setStatus(tr("Update failed"));
    QMessageBox::warning(m_parent, tr("Online Update"), message);
}

void OnlineUpdater::startProcess(const QString &program, const QStringList &args,
                                 const std::function<void(int, const QByteArray &, const QByteArray &)> &done)
{
    QProcess *proc = new QProcess(this);
    m_proc = proc;
    auto fired = std::make_shared<bool>(false);
    auto finish = [this, proc, fired, done](int code, const QByteArray &out, const QByteArray &err)
    {
        if(*fired)
            return;
        *fired = true;
        if(m_proc == proc)
            m_proc = nullptr;
        proc->deleteLater();
        done(code, out, err);
    };
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [finish, proc](int code, QProcess::ExitStatus)
    {
        finish(code, proc->readAllStandardOutput(), proc->readAllStandardError());
    });
    connect(proc, &QProcess::errorOccurred, this,
            [finish, proc, fired](QProcess::ProcessError error)
    {
        if(error == QProcess::FailedToStart && !*fired)
            finish(-1, QByteArray(), proc->errorString().toUtf8());
    });
    proc->start(program, args);
}

void OnlineUpdater::startCurl(const QStringList &args,
                              const std::function<void(int, const QByteArray &, const QByteArray &)> &done)
{
    const QString curl = curlPath();
    if(curl.isEmpty())
    {
        QTimer::singleShot(0, this, [done]()
        {
            done(-1, QByteArray(), QByteArray("curl.exe was not found on this system."));
        });
        return;
    }
    startProcess(curl, args, done);
}

void OnlineUpdater::runPowerShell(const QString &scriptPath, const QStringList &extraArgs,
                                  const std::function<void(int, const QByteArray &)> &done)
{
    QStringList args;
    args << QStringLiteral("-NoProfile") << QStringLiteral("-ExecutionPolicy") << QStringLiteral("Bypass")
         << QStringLiteral("-WindowStyle") << QStringLiteral("Hidden")
         << QStringLiteral("-File") << scriptPath;
    args << extraArgs;
    startProcess(powerShellPath(), args, [done](int code, const QByteArray &out, const QByteArray &err)
    {
        QByteArray combined = out;
        if(!err.isEmpty())
        {
            if(!combined.isEmpty())
                combined += '\n';
            combined += err;
        }
        done(code, combined);
    });
}

void OnlineUpdater::checkForUpdates(QWidget *dialogParent)
{
    if(m_busy)
        return;
    m_parent = dialogParent;
    m_detached = false;
    m_state = State::Checking;
    setBusy(true);
    emit progressChanged(-1, -1);
    setStatus(tr("Checking GitHub for the latest release..."));
    const QStringList args = {
        QStringLiteral("-L"), QStringLiteral("--fail"), QStringLiteral("--silent"),
        QStringLiteral("--show-error"), QStringLiteral("--connect-timeout"), QStringLiteral("15"),
        QStringLiteral("--max-time"), QStringLiteral("30"),
        QStringLiteral("-H"), QStringLiteral("User-Agent: SerialTest"),
        QStringLiteral("-H"), QStringLiteral("Accept: application/vnd.github+json"),
        QString::fromLatin1(kApiLatest)
    };
    startCurl(args, [this](int code, const QByteArray &out, const QByteArray &err)
    {
        if(code != 0)
        {
            QString detail = cleanError(err);
            if(detail.isEmpty())
                detail = tr("curl exited with code %1").arg(code);
            m_state = State::Idle;
            setBusy(false);
            emit progressChanged(-1, -1);
            setStatus(tr("Could not check for updates"));
            QMessageBox::warning(m_parent, tr("Online Update"),
                                 tr("Failed to check for updates.\nPlease check your network connection.\n\n%1").arg(detail));
            return;
        }
        handleReleaseJson(out);
    });
}

bool OnlineUpdater::pickWindowsAsset(const QJsonObject &release, ReleaseInfo *out, QString *error)
{
    const QJsonArray assets = release.value(QStringLiteral("assets")).toArray();
    int bestScore = -1;
    QJsonObject best;
    for(const QJsonValue &av : assets)
    {
        const QJsonObject ao = av.toObject();
        const QString name = ao.value(QStringLiteral("name")).toString();
        const QString lower = name.toLower();
        if(!lower.endsWith(QStringLiteral(".zip")))
            continue;
        int score = 0;
        if(lower.contains(QStringLiteral("win64")) || lower.contains(QStringLiteral("x64"))
           || lower.contains(QStringLiteral("amd64")))
            score += 4;
        if(lower.contains(QStringLiteral("win")))
            score += 2;
        if(lower.contains(QStringLiteral("serialtest")))
            score += 1;
        if(score < 2) // not a Windows package
            continue;
        if(score > bestScore)
        {
            bestScore = score;
            best = ao;
        }
    }
    if(best.isEmpty())
    {
        if(error)
            *error = tr("The latest release does not contain a Windows x64 ZIP package.");
        return false;
    }
    if(out)
    {
        out->assetName = best.value(QStringLiteral("name")).toString();
        out->assetUrl = best.value(QStringLiteral("browser_download_url")).toString();
        out->assetSize = static_cast<qint64>(best.value(QStringLiteral("size")).toDouble(0));
    }
    return true;
}

void OnlineUpdater::handleReleaseJson(const QByteArray &data)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if(parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        m_state = State::Idle;
        setBusy(false);
        emit progressChanged(-1, -1);
        setStatus(tr("Could not check for updates"));
        QMessageBox::warning(m_parent, tr("Online Update"),
                             tr("The update server returned an invalid response.\n\n%1").arg(parseError.errorString()));
        return;
    }
    const QJsonObject obj = doc.object();
    const QString tag = obj.value(QStringLiteral("tag_name")).toString().trimmed();
    if(tag.isEmpty())
    {
        const QString apiMessage = obj.value(QStringLiteral("message")).toString();
        m_state = State::Idle;
        setBusy(false);
        setStatus(tr("Could not check for updates"));
        QMessageBox::warning(m_parent, tr("Online Update"),
                             tr("Failed to check for updates.\n\n%1").arg(apiMessage.isEmpty() ? tr("No release information found.") : apiMessage));
        return;
    }
    ReleaseInfo info;
    info.tag = tag;
    info.version = normalizeVersion(tag);
    info.name = obj.value(QStringLiteral("name")).toString();
    info.body = obj.value(QStringLiteral("body")).toString().trimmed();
    info.htmlUrl = obj.value(QStringLiteral("html_url")).toString();
    QString assetError;
    if(!pickWindowsAsset(obj, &info, &assetError))
    {
        m_state = State::Idle;
        setBusy(false);
        setStatus(tr("Could not check for updates"));
        QMessageBox::warning(m_parent, tr("Online Update"), assetError);
        return;
    }
    m_release = info;
    const QString currentVersion = QString::fromLatin1(APP_VERSION);
    if(compareVersions(info.version, currentVersion) <= 0)
    {
        m_state = State::Idle;
        setBusy(false);
        emit progressChanged(-1, -1);
        setStatus(tr("You are already using the latest version (v%1).").arg(currentVersion));
        QMessageBox::information(m_parent, tr("Online Update"),
                                 tr("You are already using the latest version (v%1).").arg(currentVersion));
        return;
    }

    QString notes = info.body;
    if(notes.isEmpty())
        notes = info.name;
    if(notes.size() > 1800)
        notes = notes.left(1800) + QStringLiteral("\n...");

    const QString question = tr("A new version v%1 is available (current: v%2).\n\n%3\n\nDownload and install now?\nYour preference.ini and other user files will be kept.")
            .arg(info.version, currentVersion, notes);
    QMessageBox box(QMessageBox::Question, tr("Online Update"), question, QMessageBox::Yes | QMessageBox::No, m_parent);
    box.setDefaultButton(QMessageBox::Yes);
    if(box.exec() != QMessageBox::Yes)
    {
        m_state = State::Idle;
        setBusy(false);
        emit progressChanged(-1, -1);
        setStatus(tr("New version v%1 is available.").arg(info.version));
        return;
    }
    beginDownload(info);
}

void OnlineUpdater::beginDownload(const ReleaseInfo &info)
{
    m_state = State::Downloading;
    setBusy(true);
    emit progressChanged(0, info.assetSize);

    const QString installDir = QCoreApplication::applicationDirPath();
    QFile probe(installDir + QStringLiteral("/.serialtest_update_write_test"));
    if(!probe.open(QIODevice::WriteOnly))
    {
        m_release = info;
        fail(tr("The program directory is not writable:\n%1\n\nPlease run SerialTest with administrator rights or update manually.").arg(installDir), false);
        return;
    }
    probe.close();
    probe.remove();

    m_stagingDir = QDir::tempPath() + QStringLiteral("/SerialTestUpdate-%1-%2")
            .arg(info.version).arg(QCoreApplication::applicationPid());
    removePathRecursively(m_stagingDir);
    if(!QDir().mkpath(m_stagingDir))
    {
        fail(tr("Cannot create a temporary folder for the update."), false);
        return;
    }
    m_zipPath = m_stagingDir + QStringLiteral("/update.zip");
    m_extractDir = m_stagingDir + QStringLiteral("/extract");
    m_lastReportedBytes = -1;
    if(m_progressTimer)
        m_progressTimer->start();
    setStatus(tr("Downloading v%1 (%2)...").arg(info.version, info.assetName));
    const QStringList args = {
        QStringLiteral("-L"), QStringLiteral("--fail"), QStringLiteral("--silent"),
        QStringLiteral("--show-error"), QStringLiteral("--connect-timeout"), QStringLiteral("15"),
        QStringLiteral("--retry"), QStringLiteral("2"),
        QStringLiteral("-o"), m_zipPath, info.assetUrl
    };
    startCurl(args, [this](int code, const QByteArray &, const QByteArray &err)
    {
        finishDownload(code, err);
    });
}

void OnlineUpdater::finishDownload(int exitCode, const QByteArray &err)
{
    if(m_progressTimer)
        m_progressTimer->stop();
    const QFileInfo zipInfo(m_zipPath);
    if(exitCode != 0 || !zipInfo.exists() || zipInfo.size() <= 0)
    {
        QString detail = cleanError(err);
        if(detail.isEmpty())
            detail = tr("curl exited with code %1").arg(exitCode);
        fail(tr("Failed to download the update package.\n\n%1").arg(detail));
        return;
    }
    emit progressChanged(0, 0);
    setStatus(tr("Extracting update package..."));
    beginExtract();
}

void OnlineUpdater::beginExtract()
{
    m_state = State::Extracting;
    if(!QDir().mkpath(m_extractDir))
    {
        fail(tr("Cannot create the temporary extraction folder."));
        return;
    }
    const QString scriptPath = m_stagingDir + QStringLiteral("/extract.ps1");
    const QString script = QStringLiteral(
        "$ErrorActionPreference = 'Stop'\n"
        "Expand-Archive -LiteralPath %1 -DestinationPath %2 -Force\n")
            .arg(psQuote(m_zipPath), psQuote(m_extractDir));
    if(!writeUtf8Bom(scriptPath, script))
    {
        fail(tr("Cannot write the temporary extraction script."));
        return;
    }
    runPowerShell(scriptPath, QStringList(), [this](int code, const QByteArray &output)
    {
        finishExtract(code, output);
    });
}

void OnlineUpdater::finishExtract(int exitCode, const QByteArray &output)
{
    if(exitCode != 0)
    {
        fail(tr("Failed to extract the update package.\n\n%1").arg(cleanError(output)));
        return;
    }
    QString sourceDir;
    QDirIterator it(m_extractDir, QStringList() << QStringLiteral("SerialTest.exe"), QDir::Files, QDirIterator::Subdirectories);
    while(it.hasNext())
    {
        it.next();
        const QString candidateDir = it.fileInfo().absolutePath();
        if(QFileInfo::exists(candidateDir + QStringLiteral("/Qt5Core.dll")))
        {
            sourceDir = candidateDir;
            break;
        }
        if(sourceDir.isEmpty())
            sourceDir = candidateDir;
    }
    if(sourceDir.isEmpty())
    {
        fail(tr("The downloaded package does not contain SerialTest.exe."));
        return;
    }
    armUpdateAndRestart(sourceDir);
}

void OnlineUpdater::armUpdateAndRestart(const QString &sourceDir)
{
    const QString installDir = QCoreApplication::applicationDirPath();
    const QString exeName = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
    const QString scriptPath = m_stagingDir + QStringLiteral("/apply_update.ps1");
    const QString script = buildApplyScript(sourceDir, installDir, QCoreApplication::applicationPid(),
                                            exeName, m_stagingDir);
    if(!writeUtf8Bom(scriptPath, script))
    {
        fail(tr("Cannot write the update helper script."));
        return;
    }
    QStringList args;
    args << QStringLiteral("-NoProfile") << QStringLiteral("-ExecutionPolicy") << QStringLiteral("Bypass")
         << QStringLiteral("-WindowStyle") << QStringLiteral("Hidden")
         << QStringLiteral("-File") << scriptPath;
    if(!QProcess::startDetached(powerShellPath(), args))
    {
        fail(tr("Cannot start the update helper script."));
        return;
    }
    m_detached = true;
    m_state = State::Idle;
    emit progressChanged(-1, -1);
    setStatus(tr("Update ready. Restarting SerialTest to finish..."));
    if(MySettings *settings = MySettings::defaultSettings())
        settings->sync();
    QTimer::singleShot(350, qApp, []()
    {
        QApplication::closeAllWindows();
    });
}
