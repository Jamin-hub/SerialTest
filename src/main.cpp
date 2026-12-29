#include "mainwindow.h"
#include "mysettings.h"

#include <QApplication>
#include <QDir>
#include <QTranslator>
#include <QFileInfo>
#include <QStandardPaths>
#include <QCommandLineParser>
#include <QLibraryInfo>
#include <QFont>
#include <QIcon>
#include <QFontInfo>

int main(int argc, char *argv[])
{
    // A trick to handle non-ascii path
    // The application cannot find the plugins when the path contains non ascii characters.
    // However, the plugins will be load after creating MainWindow(or QApplication?).
    // QDir will handle the path correctly.
    QDir* pluginDir = new QDir;
    if(pluginDir->cd("plugins")) // has plugins folder
    {
        qputenv("QT_PLUGIN_PATH", pluginDir->absolutePath().toLocal8Bit());
    }
    delete pluginDir;

    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication a(argc, argv);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({"config-path",
                      "Use specified file as config file",
                      "file path"});
    parser.process(a);

    // Store preferences in files for portable use
    if(parser.isSet("config-path"))
    {
        qDebug() << "Config file path:" << parser.value("config-path");
        MySettings::init(QSettings::IniFormat, parser.value("config-path"));
    }
    else
    {
        // Firstly, find it in current working directory
        QString configPath = "preference.ini";
        if(!QFileInfo::exists(configPath))
        {
            // Then, find it in AppConfigLocation
            configPath = QStandardPaths::locate(QStandardPaths::AppConfigLocation, "preference.ini");
            if(configPath.isEmpty() || !QFileInfo::exists(configPath))
            {
                // If no config file is found, create one in current working directory
                configPath = "preference.ini";
            }
        }
        MySettings::init(QSettings::IniFormat, configPath);
    }

    MySettings* m_settings = MySettings::defaultSettings();
    m_settings->beginGroup("SerialTest");
    QString language = m_settings->value("Lang_Name", "(sys)").toString();
    m_settings->endGroup();
    m_settings = nullptr;

    // Only Simplified Chinese and English are supported.
    // Older configurations may contain legacy values; map them accordingly.
    bool useChinese = false;
    if(language == "zh_CN" || language == "zh_TW")
        useChinese = true;
    else if(language == "en")
        useChinese = false;
    else
    {
        QLocale locale = QLocale::system();
        useChinese = (locale.language() == QLocale::Chinese);
    }

    QTranslator translator;
    QTranslator qtTranslator;
    if(useChinese)
    {
        translator.load(":/i18n/SerialTest_zh_CN.qm");
        const QStringList transPaths = {
            QLibraryInfo::location(QLibraryInfo::TranslationsPath),
            QCoreApplication::applicationDirPath() + "/translations"
        };
        // Qt 5.15 ships the combined catalog as qt_zh_CN.qm; some builds provide qtbase_zh_CN.qm.
        for(const QString &path : transPaths)
        {
            if(qtTranslator.load("qtbase_zh_CN", path) || qtTranslator.load("qt_zh_CN", path))
                break;
        }
        a.installTranslator(&qtTranslator);
    }
    a.installTranslator(&translator);

    // Use a consistent modern font on Windows for both Chinese and English UI:
    // Microsoft YaHei for the interface (Consolas is applied to log/data fields
    // through the stylesheet so hex dumps and numeric logs stay aligned).
    QFont appFont("Microsoft YaHei");
    if(QFontInfo(appFont).family().compare("Microsoft YaHei", Qt::CaseInsensitive) != 0)
        appFont = QFont("Microsoft YaHei UI");
    appFont.setPointSize(9);
    appFont.setStyleHint(QFont::SansSerif);
    a.setFont(appFont);
    a.setStyle("Fusion");

    a.setWindowIcon(QIcon(":/icon/icon.png"));
    MainWindow w;
    w.show();
    return a.exec();
}
