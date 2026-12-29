#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>

#include <QDebug>
#include <QList>
#include <QPushButton>
#include <QLabel>
#include <QTimer>

#include <QSerialPort>
#include <QSerialPortInfo>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothUuid>
#include <QBluetoothSocket>
#include <QDockWidget>

#include "mysettings.h"
#include "plottab.h"
#include "ctrltab.h"
#include "datatab.h"
#include "devicetab.h"
#include "settingstab.h"
#include "serialpinout.h"
#include "connection.h"
#include "metadata.h"
#include "protocol.h"

class ProtocolEngine;
class ProtocolTab;

QT_BEGIN_NAMESPACE
namespace Ui
{
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

public slots:
    void sendData(const QByteArray &data);
    void updateStatusBar();
    void updateWindowTitle(Connection::Type type);
    void updateRxTxLen(bool updateRx = true, bool updateTx = true);
    void clearSendedData();
    void clearReceivedData();
    void setTxDataRecording(bool enabled);
    void showUpTab(int tabID);
    void setFullScreen(bool isFullScreen);
    void onOpacityChanged(qreal value);
    void onThemeChanged(const QString& themeName);
    void onAccentChanged(const QColor& color);
    void onDockTopLevelChanged(bool topLevel); // for opacity
    void onMergeTimestampChanged(bool enabled);
    void onTimestampIntervalChanged(int interval);
    void onCanFrameReceived(const CanFrame& frame);
    void onFrameDecoded(const DecodedFrame& frame);
    void sendProtocolFrame(const QString& rule, const QVariantMap& values);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void closeEvent(QCloseEvent* event) override;
private slots:
    void readData();
    void onStateButtonClicked();
    void updateRxUI();

    void onTopBoxClicked();

    void onIODeviceConnected();
    void onIODeviceDisconnected();
    void onIODeviceConnectFailed(const QString& info);
    void onIODeviceConnectFailed(const QStringList& infoList);
private:
    Ui::MainWindow *ui;
    void initUI();

    QMenu* contextMenu;
    QAction* dockAllWindows;
    QAction* myInfo;
    QAction* currVersion;
    QAction* checkUpdate;

    Connection* IOConnection = nullptr;

    QPushButton* stateButton;
    QLabel* TxLabel;
    QLabel* RxLabel;
    QLabel* connArgsLabel;
    SerialPinout* serialPinout;

    bool m_TxDataRecording = true;
    QByteArray rawReceivedData;
    QByteArray protocolRxData;
    QVector<Metadata> RxMetadata;
    qint64 m_RxCount = 0;
    bool m_rxLabelDirty = false;
    QByteArray rawSendedData;
    qint64 m_TxCount = 0;
    QByteArray RxUIBuf;
    QVector<Metadata> RxUIMetadataBuf;

    bool m_mergeTimestamp = true;
    int m_timestampInterval = 10;

    QTimer* updateUITimer;

    MySettings* settings;
    PlotTab* plotTab;
    CtrlTab* ctrlTab;
    DataTab* dataTab;
    DeviceTab* deviceTab;
    SettingsTab* settingsTab;
    ProtocolTab* protocolTab;
    ProtocolEngine* protocolEngine;
    QList<QDockWidget*> dockList;

    QString m_appDefaultQss;
    QString m_currentTheme = QStringLiteral("miuix_light");
    QString m_lastQss;
    QString m_pendingQss;
    bool m_styleApplyScheduled = false;
    bool m_shadowApplied = false;
    bool m_shadowDark = false;

    QCheckBox* onTopBox;


    void dockInit();
    void initTabs();
};
#endif // MAINWINDOW_H
