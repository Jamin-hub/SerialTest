#include "settingstab.h"
#include "ui_settingstab.h"
#include "devicetab.h"
#include "miuixstyle.h"

#include <QMessageBox>
#include <QStandardPaths>
#include <QDir>
#include <QDebug>
#include <QFileDialog>
#include <QScroller>
#include <QColorDialog>
#include <QHBoxLayout>
#include <QLabel>

SettingsTab::SettingsTab(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::SettingsTab)
{
    ui->setupUi(this);

    connect(ui->Opacity_slider, &QSlider::valueChanged, ui->Opacity_Box, &QSpinBox::setValue);

    ui->Lang_nameBox->addItem(tr("(System)"), "(sys)");
    ui->Lang_nameBox->addItem(tr("Simplified Chinese"), "zh_CN");
    ui->Lang_nameBox->addItem(tr("English"), "en");

    ui->Theme_nameBox->addItem(tr("Miuix Light"), "miuix_light");
    ui->Theme_nameBox->addItem(tr("Miuix Dark"), "miuix_dark");

    // APP_VERSION is defined in the .pro file
    ui->versionLabel->setText(APP_VERSION);

    ui->Accent_swatchButton->setToolTip(tr("Accent Color"));
    m_accentColor = MiuixStyle::defaultAccent(false);
    // Material 3 Expressive style palette preview (5 coordinated roles).
    QWidget *paletteWidget = new QWidget(this);
    QHBoxLayout *paletteLayout = new QHBoxLayout(paletteWidget);
    paletteLayout->setContentsMargins(0, 0, 0, 0);
    paletteLayout->setSpacing(4);
    for(int i = 0; i < 5; ++i)
    {
        QLabel *swatch = new QLabel(paletteWidget);
        swatch->setFixedSize(22, 18);
        swatch->setToolTip(tr("Material palette color %1").arg(i + 1));
        paletteLayout->addWidget(swatch);
        m_schemeSwatches.append(swatch);
    }
    ui->accentLayout->insertWidget(ui->accentLayout->count() - 1, paletteWidget);
    ui->accentLayout->insertSpacing(ui->accentLayout->count() - 1, 8);
    updateAccentUi(m_accentColor);
}

SettingsTab::~SettingsTab()
{
    delete ui;
}

void SettingsTab::on_Opacity_Box_valueChanged(int arg1)
{
    ui->Opacity_slider->blockSignals(true);
    ui->Opacity_slider->setValue(arg1);
    emit opacityChanged(arg1 / 100.0);
    // settings
    ui->Opacity_slider->blockSignals(false);
}


void SettingsTab::on_Font_setButton_clicked()
{
    QFont font = ui->Font_nameBox->currentFont();
    font.setPointSize(ui->Font_sizeBox->value());
    QApplication::setFont(font, "QWidget");
    // Apply the configured font to all widgets

    m_settings->beginGroup("SerialTest");
    m_settings->setValue("Font_Name", ui->Font_nameBox->currentFont().family());
    m_settings->setValue("Font_Size", ui->Font_sizeBox->value());
    m_settings->endGroup();
}


void SettingsTab::on_Conf_clearButton_clicked()
{
    QMessageBox::StandardButton btn;
    btn = QMessageBox::warning(this, tr("Warning"), tr("All configurations and history will be deleted!\nAnd this app will be closed!\nContinue?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if(btn == QMessageBox::No)
        return;
    m_settings->clear();
    m_settings->sync();
    QApplication::closeAllWindows();
}

void SettingsTab::initSettings()
{
    m_settings = MySettings::defaultSettings();
    loadPreference();

    // xxx_setButton will handle the preference itself.
    connect(ui->General_touchScrollBox, &QCheckBox::clicked, this, &SettingsTab::savePreference);
    connect(ui->Opacity_Box, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsTab::savePreference);
    connect(ui->Data_recordDataBox, &QCheckBox::clicked, this, &SettingsTab::savePreference);
    connect(ui->Data_mergeTimestampBox, &QCheckBox::clicked, this, &SettingsTab::savePreference);
    connect(ui->Data_mergeTimestampIntervalBox, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsTab::savePreference);
}


void SettingsTab::on_Conf_createInCWDButton_clicked()
{
    createConfFile("preference.ini");
}


void SettingsTab::on_Conf_createInConfDirButton_clicked()
{
    QDir path(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
    path.mkpath(".");
    createConfFile(path.absoluteFilePath("preference.ini"));
}

void SettingsTab::createConfFile(const QString& path, bool overwrite)
{
    QString absolutePath = QDir(path).absolutePath();
    QFile file(path);
    if(file.exists() && !overwrite)
    {
        QMessageBox::information(this, tr("Create"), tr("The file already exists at") + "\n" + absolutePath);
        return;
    }
    if(!file.open(QFile::WriteOnly))
    {
        QMessageBox::information(this, tr("Create"), tr("Cannot create file there."));
        return;
    }

    QFile config(m_settings->fileName());
    if(!config.open(QFile::ReadOnly))
    {
        QMessageBox::information(this, tr("Read"), tr("Cannot read config."));
        return;
    }

    while(!config.atEnd())
        file.write(config.read(128 * 1024));

    file.close();
    config.close();

    QMessageBox::information(this, tr("Create"), tr("Created at") + "\n" + absolutePath);
}

void SettingsTab::on_DataFont_setButton_clicked()
{
    QFont font = ui->DataFont_nameBox->currentFont();
    font.setPointSize(ui->DataFont_sizeBox->value());
    // Data font applies to the log view (QTextEdit) as well as plain text
    // fields such as the CAN FD bit timing editor.
    QApplication::setFont(font, "QPlainTextEdit");
    QApplication::setFont(font, "QTextEdit");

    m_settings->beginGroup("SerialTest");
    m_settings->setValue("DataFont_Name", ui->DataFont_nameBox->currentFont().family());
    m_settings->setValue("DataFont_Size", ui->DataFont_sizeBox->value());
    m_settings->endGroup();
}


void SettingsTab::on_General_touchScrollBox_clicked()
{
    emit TouchScrollStateChanged(ui->General_touchScrollBox->isChecked());
}

void SettingsTab::savePreference()
{
    if(m_settings->group() != "")
        return;
    m_settings->beginGroup("SerialTest");
    m_settings->setValue("Opacity", ui->Opacity_Box->value());
    m_settings->setValue("TouchScroll", ui->General_touchScrollBox->isChecked());
    m_settings->endGroup();
    m_settings->beginGroup("SerialTest_Data");
    m_settings->setValue("RecordData", ui->Data_recordDataBox->isChecked());
    m_settings->setValue("MergeTimestamp", ui->Data_mergeTimestampBox->isChecked());
    m_settings->setValue("TimestampInterval", ui->Data_mergeTimestampIntervalBox->value());
    m_settings->endGroup();
}

void SettingsTab::loadPreference()
{
    m_settings->beginGroup("SerialTest");

    ui->Conf_maxHistoryBox->setValue(m_settings->value("History_MaxCount", 200).toInt());
    int langId = ui->Lang_nameBox->findData(m_settings->value("Lang_Name", "(sys)").toString());
    ui->Lang_nameBox->setCurrentIndex((langId == -1) ? 0 : langId);
    ui->General_touchScrollBox->setChecked(m_settings->value("TouchScroll", true).toBool());
    ui->Opacity_Box->setValue(m_settings->value("Opacity", 100).toInt());
    ui->General_simultaneousClearBox->setChecked(m_settings->value("ClearBothRxDataAndGraph", false).toBool());
    QString themeName = m_settings->value("Theme_Name", "miuix_light").toString();
    if(themeName == "qdss_dark")
        themeName = "miuix_dark";
    else if(themeName == "qdss_light" || themeName == "(none)")
        themeName = "miuix_light";
    int themeId = ui->Theme_nameBox->findData(themeName);
    ui->Theme_nameBox->setCurrentIndex((themeId == -1) ? 0 : themeId);
    // Restore the original Miuix / Material primary once; custom colors picked
    // from this point on are still persisted normally.
    if(!m_settings->value("Accent_MaterialV2", false).toBool())
    {
        m_settings->remove("Accent_Color");
        m_settings->setValue("Accent_MaterialV2", true);
    }
    QColor accent(m_settings->value("Accent_Color", "").toString());
    if(!accent.isValid())
        accent = defaultAccentForTheme(themeName);
    m_schemeSeeds.clear();
    const QStringList savedSeeds = m_settings->value("Accent_Scheme", QStringList()).toStringList();
    for(const QString &hex : savedSeeds)
    {
        QColor c(hex);
        if(c.isValid())
            m_schemeSeeds.append(c);
    }
    if(m_schemeSeeds.isEmpty() || m_schemeSeeds.first() != accent)
        m_schemeSeeds.prepend(accent);
    m_accentColor = accent;
    updateAccentUi(m_accentColor);

    // QApplication::font() might return wrong result
    // If fonts are not specified in config file, don't touch them.
    QString tmpFontName;
    int tmpFontSize;
    bool fontValid = false, dataFontValid = false;
    // Default UI font: Microsoft YaHei; default data/log font: Consolas.
    const QString savedFontName = m_settings->value("Font_Name", "").toString();
    const QString savedDataFontName = m_settings->value("DataFont_Name", "").toString();
    tmpFontName = m_settings->value("Font_Name", "Microsoft YaHei").toString();
    tmpFontSize = m_settings->value("Font_Size", 9).toInt();
    if(tmpFontName == "Microsoft YaHei UI") // legacy default from earlier builds
        tmpFontName = "Microsoft YaHei";
    if(!tmpFontName.isEmpty() && tmpFontSize != -1 && tmpFontName == QFont(tmpFontName).family())
    {
        ui->Font_nameBox->setCurrentFont(QFont(tmpFontName));
        ui->Font_sizeBox->setValue(tmpFontSize);
        fontValid = true;
    }
    tmpFontName = m_settings->value("DataFont_Name", "Consolas").toString();
    tmpFontSize = m_settings->value("DataFont_Size", 9).toInt();
    if(tmpFontName == "Microsoft YaHei UI" || tmpFontName == "Microsoft YaHei")
        tmpFontName = "Consolas"; // legacy default from earlier builds
    if(!tmpFontName.isEmpty() && tmpFontSize != -1 && tmpFontName == QFont(tmpFontName).family())
    {
        ui->DataFont_nameBox->setCurrentFont(QFont(tmpFontName));
        ui->DataFont_sizeBox->setValue(tmpFontSize);
        dataFontValid = true;
    }
    // Persist the defaults once so the fields show the effective fonts.
    if(savedFontName.isEmpty())
        m_settings->setValue("Font_Name", ui->Font_nameBox->currentFont().family());
    if(savedDataFontName.isEmpty())
        m_settings->setValue("DataFont_Name", "Consolas");

    m_settings->endGroup();

    m_settings->beginGroup("SerialTest_Data");
    ui->Data_recordDataBox->setChecked(m_settings->value("RecordData", false).toBool());
    ui->Data_mergeTimestampBox->setChecked(m_settings->value("MergeTimestamp", true).toBool());
    ui->Data_mergeTimestampIntervalBox->setValue(m_settings->value("TimestampInterval", 10).toInt());
    m_settings->endGroup();

    // Language is applied in main.cpp, not there.
    on_Opacity_Box_valueChanged(ui->Opacity_Box->value());
    on_General_touchScrollBox_clicked();
    on_Theme_setButton_clicked();
    on_Data_recordDataBox_clicked();
    on_Data_mergeTimestampBox_clicked();
    on_Data_mergeTimestampIntervalBox_valueChanged(ui->Data_mergeTimestampIntervalBox->value());
    on_General_simultaneousClearBox_clicked();

    if(fontValid)
        on_Font_setButton_clicked();
    if(dataFontValid)
        on_DataFont_setButton_clicked();
    else
    {
        ui->DataFont_nameBox->setCurrentFont(QFont("Consolas"));
        ui->DataFont_sizeBox->setValue(9);
        on_DataFont_setButton_clicked();
    }
    ui->Conf_currPathLabel->setText(m_settings->fileName());

}



void SettingsTab::on_Conf_setMaxHistoryButton_clicked()
{
    m_settings->beginGroup("SerialTest");
    m_settings->setValue("History_MaxCount", ui->Conf_maxHistoryBox->value());
    m_settings->endGroup();
}


void SettingsTab::on_Conf_clearHistoryButton_clicked()
{
    QMessageBox::StandardButton btn;
    btn = QMessageBox::warning(this, tr("Warning"), tr("All history will be deleted!\nContinue?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if(btn == QMessageBox::No)
        return;
    for(const auto& name : DeviceTab::m_historyPrefix)
        m_settings->remove(name);
}


void SettingsTab::on_Lang_setButton_clicked()
{
    m_settings->beginGroup("SerialTest");
    m_settings->setValue("Lang_Name", ui->Lang_nameBox->currentData().toString());
    m_settings->endGroup();
}


void SettingsTab::on_Conf_importButton_clicked()
{
    QMessageBox::StandardButton btn;
    btn = QMessageBox::warning(this, tr("Warning"), tr("This app will be closed after import!\nContinue?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if(btn == QMessageBox::No)
        return;

    QString fileName = QFileDialog::getOpenFileName(this, tr("Import config from file"), QString(), tr("Config files") + " (*.ini *.conf);;" + tr("All files") + " (*.*)");
    if(fileName.isEmpty())
        return;
    QSettings newSettings(fileName, QSettings::IniFormat);
    newSettings.setIniCodec("UTF-8");

    if(!newSettings.childGroups().contains("SerialTest"))
    {
        QMessageBox::warning(this, tr("Error"), tr("Unsupported file format."));
        return;
    }
    m_settings->clear();
    for(const auto& key : newSettings.allKeys())
        m_settings->setValue(key, newSettings.value(key));
    m_settings->sync();

    QMessageBox::information(this, tr("Info"), tr("Imported."));
    QApplication::closeAllWindows();
}

void SettingsTab::on_Conf_exportButton_clicked()
{
    QString fileName = QFileDialog::getSaveFileName(this, tr("Export config to file"), QString(), tr("Config files") + " (*.ini *.conf);;" + tr("All files") + " (*.*)");
    if(fileName.isEmpty())
        return;
    createConfFile(fileName, true);
}


void SettingsTab::on_Theme_setButton_clicked()
{
    QString themeName = ui->Theme_nameBox->currentData().toString();
    m_settings->beginGroup("SerialTest");
    m_settings->setValue("Theme_Name", themeName);
    QString accentHex = m_settings->value("Accent_Color", "").toString();
    m_settings->endGroup();
    // Without a custom accent, follow the theme default (Miuix light/dark primary).
    QColor accent(accentHex);
    if(!accent.isValid())
        accent = defaultAccentForTheme(themeName);
    m_schemeSeeds.clear();
    const QStringList savedSeeds = m_settings->value("Accent_Scheme", QStringList()).toStringList();
    for(const QString &hex : savedSeeds)
    {
        QColor c(hex);
        if(c.isValid())
            m_schemeSeeds.append(c);
    }
    if(m_schemeSeeds.isEmpty() || m_schemeSeeds.first() != accent)
        m_schemeSeeds.prepend(accent);
    m_accentColor = accent;
    updateAccentUi(m_accentColor);
    emit themeChanged(themeName);
}

QColor SettingsTab::defaultAccentForTheme(const QString &themeName) const
{
    const bool dark = (themeName == "miuix_dark" || themeName == "qdss_dark");
    return MiuixStyle::defaultAccent(dark);
}

void SettingsTab::updateAccentUi(const QColor &color)
{
    if(!color.isValid())
        return;
    const QColor onAccent = MiuixStyle::onPrimaryColor(color);
    const QString onAccentHex = onAccent.name(QColor::HexRgb);
    ui->Accent_swatchButton->setStyleSheet(QString(
        "QPushButton#Accent_swatchButton {"
        " background-color: %1; color: %2; border: 2px solid rgba(255,255,255,0.88);"
        " border-radius: 10px; padding: 0; min-height: 0; }"
        "QPushButton#Accent_swatchButton:hover { border-color: %3; }"
        "QPushButton#Accent_swatchButton:pressed { border-color: %3; }")
        .arg(color.name(QColor::HexRgb), onAccentHex, color.name(QColor::HexRgb)));
    ui->Accent_hexLabel->setText(color.name(QColor::HexRgb).toUpper());
    ui->Accent_swatchButton->setToolTip(tr("Accent Color") + ": " + color.name(QColor::HexRgb).toUpper());
    const bool dark = (ui->Theme_nameBox->currentData().toString() == QLatin1String("miuix_dark"));
    QVector<QColor> seeds = m_schemeSeeds;
    if(seeds.isEmpty() || seeds.first() != color)
        seeds.prepend(color);
    const MiuixStyle::ColorScheme scheme = MiuixStyle::schemeFromSeeds(dark, seeds);
    const QVector<QColor> roles = {scheme.primary, scheme.secondary, scheme.tertiary,
                                   scheme.primaryContainer, scheme.tertiaryContainer};
    const QStringList names = {tr("Primary"), tr("Secondary"), tr("Tertiary"),
                               tr("Primary Container"), tr("Tertiary Container")};
    for(int i = 0; i < m_schemeSwatches.size() && i < roles.size(); ++i)
    {
        const QString hex = roles.at(i).name(QColor::HexRgb).toUpper();
        m_schemeSwatches.at(i)->setStyleSheet(
            QStringLiteral("QLabel { background-color: %1; border: 1px solid rgba(128,128,128,0.35); border-radius: 5px; }").arg(hex));
        m_schemeSwatches.at(i)->setToolTip(tr("Material 3 Expressive: %1 %2").arg(names.at(i), hex));
    }
}

void SettingsTab::applyAccent(const QColor &color, bool persist, const QVector<QColor> &seeds)
{
    if(!color.isValid())
        return;
    m_accentColor = color;
    m_schemeSeeds = seeds;
    if(m_schemeSeeds.isEmpty() || m_schemeSeeds.first() != color)
        m_schemeSeeds.prepend(color);
    updateAccentUi(m_accentColor);
    if(persist)
    {
        QStringList hexList;
        for(const QColor &c : qAsConst(m_schemeSeeds))
            hexList << c.name(QColor::HexRgb);
        m_settings->beginGroup("SerialTest");
        m_settings->setValue("Accent_Color", color.name(QColor::HexRgb));
        m_settings->setValue("Accent_Scheme", hexList);
        m_settings->endGroup();
    }
    emit accentChanged(m_accentColor);
}

void SettingsTab::on_Accent_pickButton_clicked()
{
    QColor color = QColorDialog::getColor(m_accentColor, this, tr("Accent Color"));
    if(color.isValid())
        applyAccent(color, true);
}

void SettingsTab::on_Accent_wallpaperButton_clicked()
{
    QString error;
    const QVector<QColor> palette = MiuixStyle::wallpaperPalette(&error);
    if(palette.isEmpty())
    {
        QMessageBox::information(this, tr("Pick from Wallpaper"), error);
        return;
    }
    // Material 3 Expressive dynamic color: derive the whole scheme from
    // several distinct hues of the wallpaper, not a single average color.
    applyAccent(palette.first(), true, palette);
}


void SettingsTab::on_Data_recordDataBox_clicked()
{
    emit recordDataChanged(ui->Data_recordDataBox->isChecked());
}


void SettingsTab::on_Data_mergeTimestampBox_clicked()
{
    emit mergeTimestampChanged(ui->Data_mergeTimestampBox->isChecked());
}


void SettingsTab::on_Data_mergeTimestampIntervalBox_valueChanged(int arg1)
{
    emit timestampIntervalChanged(arg1);
}


void SettingsTab::on_General_simultaneousClearBox_clicked()
{
    bool clearBoth = ui->General_simultaneousClearBox->isChecked();
    m_settings->beginGroup("SerialTest");
    m_settings->setValue("ClearBothRxDataAndGraph", clearBoth);
    m_settings->endGroup();
    emit clearBehaviorChanged(clearBoth);
}


void SettingsTab::setTouchScroll(bool enabled)
{
    if(enabled)
    {
        QScroller::grabGesture(ui->scrollArea);
    }
    else
    {
        QScroller::ungrabGesture(ui->scrollArea);
    }
}
