#ifndef SETTINGSTAB_H
#define SETTINGSTAB_H

#include <QWidget>
#include <QColor>

#include "mysettings.h"
#include <QVector>
#include <QLabel>

namespace Ui
{
class SettingsTab;
}

class SettingsTab : public QWidget
{
    Q_OBJECT

public:
    explicit SettingsTab(QWidget *parent = nullptr);
    ~SettingsTab();

    void initSettings();
public slots:
    void setTouchScroll(bool enabled);
private slots:
    void on_Opacity_Box_valueChanged(int arg1);

    void on_Font_setButton_clicked();

    void on_Conf_clearButton_clicked();

    void on_Conf_createInCWDButton_clicked();

    void on_Conf_createInConfDirButton_clicked();

    void on_DataFont_setButton_clicked();

    void savePreference();
    void loadPreference();

    void on_Conf_setMaxHistoryButton_clicked();

    void on_Conf_clearHistoryButton_clicked();

    void on_Lang_setButton_clicked();

    void on_Conf_importButton_clicked();

    void on_Conf_exportButton_clicked();

    void on_Theme_setButton_clicked();

    void on_Accent_pickButton_clicked();

    void on_Accent_wallpaperButton_clicked();

    void on_Data_recordDataBox_clicked();

    void on_Data_mergeTimestampBox_clicked();

    void on_Data_mergeTimestampIntervalBox_valueChanged(int arg1);

    void on_General_simultaneousClearBox_clicked();

    void on_General_touchScrollBox_clicked();

private:
    Ui::SettingsTab *ui;
    MySettings* m_settings;
    QColor m_accentColor;
    QVector<QColor> m_schemeSeeds;
    QVector<QLabel*> m_schemeSwatches;
    void applyAccent(const QColor &color, bool persist, const QVector<QColor> &seeds = QVector<QColor>());
    void updateAccentUi(const QColor &color);
    QColor defaultAccentForTheme(const QString &themeName) const;
    void createConfFile(const QString &path, bool overwrite = false);
signals:
    void themeChanged(const QString& themeName);
    void accentChanged(const QColor& color);
    void opacityChanged(qreal value);
    void fontChanged(QFont font);
    void TouchScrollStateChanged(bool enabled);
    // keep the default parameter the same as DeviceTab::getAvailableTypes()
    void updateAvailableDeviceTypes(bool useFirstValid = false);
    void recordDataChanged(bool enabled);
    void mergeTimestampChanged(bool enabled);
    void timestampIntervalChanged(int interval);
    void clearBehaviorChanged(bool clearBoth);
};

#endif // SETTINGSTAB_H
