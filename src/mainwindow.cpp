#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "util.h"
#include "protocoltab.h"
#include "miuixstyle.h"
#ifdef Q_OS_WIN
#include "pcanbackend.h"
#endif

#include <QDateTime>
#include <QBluetoothLocalDevice>
#include <QPalette>
#include <QStyleFactory>
#include <QGraphicsDropShadowEffect>
#include <QGroupBox>
#include <QPlainTextEdit>
#include <QAbstractItemView>
#include <QHash>
#include <QStringList>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

namespace
{
QString formatCanBitrate(double bps)
{
    if(bps >= 1e6)
    {
        const double m = bps / 1e6;
        if(qAbs(m - qRound(m)) < 0.02)
            return QString::number(qRound(m)) + QStringLiteral(" Mbit/s");
        return QString::number(m, 'f', 2) + QStringLiteral(" Mbit/s");
    }
    return QString::number(qRound(bps / 1000.0)) + QStringLiteral(" kbit/s");
}

// Decode SJA1000 style BTR0/BTR1 registers (8 MHz PCAN clock) to a bitrate text.
QString classicBtrBitrateText(quint32 btr)
{
    const int btr0 = (btr >> 8) & 0xFF;
    const int btr1 = btr & 0xFF;
    const int brp = (btr0 & 0x3F) + 1;
    const int tseg1 = (btr1 & 0x0F) + 1;
    const int tseg2 = ((btr1 >> 4) & 0x07) + 1;
    const int nq = 1 + tseg1 + tseg2;
    if(brp <= 0 || nq <= 0)
        return QString();
    return formatCanBitrate(8000000.0 / (brp * nq));
}

// Parse PCAN FD bit-timing strings ("f_clock_mhz=80,nom_brp=...,data_brp=...")
// and return "nominal / data" bitrates, e.g. "500 kbit/s / 2 Mbit/s".
QString fdBitrateSummary(const QString &text)
{
    QHash<QString, int> kv;
    const QStringList parts = text.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for(const QString &part : parts)
    {
        const int eq = part.indexOf(QLatin1Char('='));
        if(eq <= 0)
            continue;
        bool ok = false;
        const int v = part.mid(eq + 1).trimmed().toInt(&ok);
        if(ok)
            kv.insert(part.left(eq).trimmed().toLower(), v);
    }
    const int clockMhz = kv.value(QStringLiteral("f_clock_mhz"), 0);
    auto calc = [&](const QString &prefix) -> QString
    {
        const int brp = kv.value(prefix + QStringLiteral("_brp"), 0);
        const int tseg1 = kv.value(prefix + QStringLiteral("_tseg1"), 0);
        const int tseg2 = kv.value(prefix + QStringLiteral("_tseg2"), 0);
        if(clockMhz <= 0 || brp <= 0 || tseg1 <= 0 || tseg2 <= 0)
            return QString();
        const double bps = static_cast<double>(clockMhz) * 1e6 / (brp * (1 + tseg1 + tseg2));
        return formatCanBitrate(bps);
    };
    const QString nominal = calc(QStringLiteral("nom"));
    const QString data = calc(QStringLiteral("data"));
    if(nominal.isEmpty() && data.isEmpty())
        return QString();
    if(data.isEmpty())
        return nominal;
    return nominal + QStringLiteral(" / ") + data;
}
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    MiuixStyle::install(qApp);
    ui->setupUi(this);
    // might not be empty(specified by -stylesheet option)
    m_appDefaultQss = qApp->styleSheet();
    contextMenu = new QMenu();

    settings = MySettings::defaultSettings();
    IOConnection = new Connection();
    protocolEngine = new ProtocolEngine(this);
    // Keep the user's loaded protocol configuration across restarts so the
    // rule selectors (log filter and encode/send) always show the loaded rules.
    connect(protocolEngine, &ProtocolEngine::configChanged, this, [this]()
    {
        if(!settings || !protocolEngine)
            return;
        QJsonObject obj = protocolEngine->config();
        obj["enabled"] = protocolEngine->isEnabled();
        settings->beginGroup("SerialTest");
        settings->setValue("ProtocolConfig", QJsonDocument(obj).toJson(QJsonDocument::Compact));
        settings->endGroup();
    });
    QString protoErr;
    bool protoLoaded = false;
    if(settings)
    {
        settings->beginGroup("SerialTest");
        const QByteArray savedConfig = settings->value("ProtocolConfig").toByteArray();
        settings->endGroup();
        if(!savedConfig.isEmpty())
        {
            QJsonParseError parseErr;
            const QJsonDocument doc = QJsonDocument::fromJson(savedConfig, &parseErr);
            if(parseErr.error == QJsonParseError::NoError && doc.isObject())
                protoLoaded = protocolEngine->loadConfig(doc.object(), &protoErr);
        }
    }
    if(!protoLoaded)
    {
        protocolEngine->loadConfig(ProtocolTab::exampleConfig(), &protoErr);
        protocolEngine->setEnabled(true);
    }
    if(!protoErr.isEmpty())
        qDebug() << "Protocol config error:" << protoErr;
    connect(IOConnection, &Connection::connected, this, &MainWindow::onIODeviceConnected);
    connect(IOConnection, &Connection::disconnected, this, &MainWindow::onIODeviceDisconnected);
    connect(IOConnection, QOverload<const QString&>::of(&Connection::connectFailed), this, QOverload<const QString&>::of(&MainWindow::onIODeviceConnectFailed));
    connect(IOConnection, QOverload<const QStringList&>::of(&Connection::connectFailed), this, QOverload<const QStringList&>::of(&MainWindow::onIODeviceConnectFailed));
    connect(IOConnection, &Connection::stateChanged, this, &MainWindow::updateStatusBar);

    IOConnection->setType(Connection::SerialPort);

    stateButton = new QPushButton();
    TxLabel = new QLabel();
    RxLabel = new QLabel();
    connArgsLabel = new QLabel;
    serialPinout = new SerialPinout();
    connect(IOConnection, &Connection::SP_signalsChanged, serialPinout, &SerialPinout::setPinout);
    connect(serialPinout, &SerialPinout::enableStateChanged, IOConnection, &Connection::setPolling);
    serialPinout->initSettings();

    deviceTab = new DeviceTab();
    deviceTab->setConnection(IOConnection);
    connect(deviceTab, &DeviceTab::connTypeChanged, this, &MainWindow::updateStatusBar);
    connect(deviceTab, &DeviceTab::connTypeChanged, this, &MainWindow::updateWindowTitle);
    connect(deviceTab, &DeviceTab::argumentChanged, this, &MainWindow::updateStatusBar);
    connect(deviceTab, &DeviceTab::clientCountChanged, this, &MainWindow::updateStatusBar);
    connect(IOConnection, &Connection::BT_clientConnected, deviceTab, &DeviceTab::onClientCountChanged);
    connect(IOConnection, &Connection::TCP_clientConnected, deviceTab, &DeviceTab::onClientCountChanged);
    connect(IOConnection, &Connection::BT_clientDisconnected, deviceTab, &DeviceTab::onClientCountChanged);
    connect(IOConnection, &Connection::TCP_clientDisconnected, deviceTab, &DeviceTab::onClientCountChanged);
    ui->funcTab->insertTab(0, deviceTab, tr("Connect"));

    dataTab = new DataTab(&rawReceivedData, &RxMetadata, &rawSendedData);
    dataTab->setConnection(IOConnection);
    connect(deviceTab, &DeviceTab::connTypeChanged, dataTab, &DataTab::onConnTypeChanged);
    connect(dataTab, &DataTab::send, this, &MainWindow::sendData);
    connect(dataTab, &DataTab::updateRxTxLen, this, &MainWindow::updateRxTxLen);
    connect(dataTab, &DataTab::clearReceivedData, this, &MainWindow::clearReceivedData);
    connect(dataTab, &DataTab::clearSendedData, this, &MainWindow::clearSendedData);
    connect(dataTab, &DataTab::setTxDataRecording, this, &MainWindow::setTxDataRecording);
    connect(dataTab, &DataTab::showUpTab, this, &MainWindow::showUpTab);
    connect(dataTab, &DataTab::canFrameSendRequest, this, [this](const CanFrame &frame)
    {
        if(IOConnection && IOConnection->isConnected() && IOConnection->type() == Connection::PCAN)
            IOConnection->writeCanFrame(frame);
    });
    ui->funcTab->insertTab(1, dataTab, tr("Data"));

    plotTab = new PlotTab();
    plotTab->setProtocolEngine(protocolEngine);
    connect(dataTab, &DataTab::setPlotDecoder, plotTab, &PlotTab::setDecoder);
    connect(dataTab, &DataTab::clearGraph, plotTab, &PlotTab::onClearSignalReceived);
    connect(plotTab, &PlotTab::clearRxData, dataTab, &DataTab::onRxClearSignalReceived);
    ui->funcTab->insertTab(2, plotTab, tr("Plot"));

    ctrlTab = new CtrlTab();
    connect(ctrlTab, &CtrlTab::send, this, &MainWindow::sendData);
    connect(ctrlTab, &CtrlTab::sendFrameRequest, this, &MainWindow::sendProtocolFrame);
    connect(dataTab, &DataTab::setDataCodec, ctrlTab, &CtrlTab::setDataCodec);
    ctrlTab->setProtocolEngine(protocolEngine);
    connect(protocolEngine, &ProtocolEngine::frameDecoded, ctrlTab, &CtrlTab::onFrameDecoded);
    ui->funcTab->insertTab(3, ctrlTab, tr("Control"));

    settingsTab = new SettingsTab();
    connect(settingsTab, &SettingsTab::themeChanged, this, &MainWindow::onThemeChanged);
    connect(settingsTab, &SettingsTab::accentChanged, this, &MainWindow::onAccentChanged);
    connect(settingsTab, &SettingsTab::opacityChanged, this, &MainWindow::onOpacityChanged); // not a slot function, but works fine.
    connect(settingsTab, &SettingsTab::TouchScrollStateChanged, deviceTab, &DeviceTab::setTouchScroll);
    connect(settingsTab, &SettingsTab::TouchScrollStateChanged, ctrlTab, &CtrlTab::setTouchScroll);
    connect(settingsTab, &SettingsTab::TouchScrollStateChanged, settingsTab, &SettingsTab::setTouchScroll);
    connect(settingsTab, &SettingsTab::updateAvailableDeviceTypes, deviceTab, &DeviceTab::getAvailableTypes);
    connect(settingsTab, &SettingsTab::themeChanged, plotTab, &PlotTab::onThemeChanged);
    connect(settingsTab, &SettingsTab::recordDataChanged, dataTab, &DataTab::onRecordDataChanged);
    connect(settingsTab, &SettingsTab::mergeTimestampChanged, this, &MainWindow::onMergeTimestampChanged);
    connect(settingsTab, &SettingsTab::timestampIntervalChanged, this, &MainWindow::onTimestampIntervalChanged);
    connect(settingsTab, &SettingsTab::clearBehaviorChanged, dataTab, &DataTab::onClearBehaviorChanged);
    connect(settingsTab, &SettingsTab::clearBehaviorChanged, plotTab, &PlotTab::onClearBehaviorChanged);
    ui->funcTab->insertTab(4, settingsTab, tr("Settings"));

    protocolTab = new ProtocolTab();
    protocolTab->setReceiveBuffer(&protocolRxData);
    protocolTab->setProtocolEngine(protocolEngine);
    connect(protocolTab, &ProtocolTab::sendFrameRequest, this, &MainWindow::sendProtocolFrame);
    connect(IOConnection, &Connection::canFrameReceived, protocolTab, &ProtocolTab::onCanFrameReceived);
    connect(protocolEngine, &ProtocolEngine::frameDecoded, protocolTab, &ProtocolTab::onFrameDecoded);
    connect(protocolEngine, &ProtocolEngine::frameDecoded, this, &MainWindow::onFrameDecoded);
    ui->funcTab->insertTab(5, protocolTab, tr("Protocol"));

    deviceTab->getAvailableTypes(true);
    initTabs();

    updateUITimer = new QTimer();
    updateUITimer->setInterval(20);

    connect(IOConnection, &Connection::readyRead, this, &MainWindow::readData, Qt::QueuedConnection);
    connect(IOConnection, &Connection::canFrameReceived, this, &MainWindow::onCanFrameReceived);
    connect(IOConnection, &Connection::canFrameSent, this, [this](const CanFrame& frame)
    {
        if(dataTab)
            dataTab->appendCanFrame(frame, true);
    });
    connect(updateUITimer, &QTimer::timeout, this, &MainWindow::updateRxUI);
    connect(stateButton, &QPushButton::clicked, this, &MainWindow::onStateButtonClicked);

    initUI();


    dockAllWindows = new QAction(tr("Dock all windows"), this);
    connect(dockAllWindows, &QAction::triggered, [ = ]()
    {
        for(int i = 0; i < dockList.size(); i++)
            dockList[i]->setFloating(false);
    });
    contextMenu->addAction(dockAllWindows);
    contextMenu->addSeparator();

    myInfo = new QAction("Jamin-hub", this);
    // APP_VERSION is defined in the .pro file
    currVersion = new QAction(tr("Ver: ") + APP_VERSION, this);
    checkUpdate = new QAction(tr("Check Update"), this);
    connect(myInfo, &QAction::triggered, [ = ]()
    {
        QDesktopServices::openUrl(QUrl("https://github.com/Jamin-hub"));
    });
    connect(checkUpdate, &QAction::triggered, [ = ]()
    {
        QDesktopServices::openUrl(QUrl("https://github.com/Jamin-hub/SerialTest/releases"));
    });

    contextMenu->addAction(myInfo);
    currVersion->setEnabled(false);
    contextMenu->addAction(currVersion);
    contextMenu->addAction(checkUpdate);

}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::initTabs()
{
    // these functions must be called after class initialization with fixed order
    deviceTab->initSettings();
    dataTab->initSettings();
    plotTab->initQCP();
    plotTab->initSettings();
    settingsTab->initSettings();
}

void MainWindow::contextMenuEvent(QContextMenuEvent *event)
{
    contextMenu->exec(event->globalPos());
}

void MainWindow::keyReleaseEvent(QKeyEvent* e)
{
    QMainWindow::keyReleaseEvent(e);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    Q_UNUSED(event);
    const QString windowStateData = QString::fromLatin1(saveState().toBase64());
    settings->beginGroup("SerialTest");
    settings->setValue("WindowState", windowStateData);
    settings->endGroup();
}

void MainWindow::onStateButtonClicked()
{
    if(IOConnection->state() != Connection::Unconnected)
    {
        IOConnection->close();
    }
    else
    {
        if(!IOConnection->reopen())
        {
            QMessageBox::warning(this, tr("Error"), tr("Please connect to something first."));
            return;
        }
    }
}

void MainWindow::initUI()
{
    statusBar()->addPermanentWidget(stateButton, 0);
    statusBar()->addPermanentWidget(connArgsLabel, 1);
    statusBar()->addPermanentWidget(RxLabel, 0);
    statusBar()->addPermanentWidget(TxLabel, 0);
    statusBar()->addPermanentWidget(serialPinout, 0);
    onTopBox = new QCheckBox(tr("On Top"));
    connect(onTopBox, &QCheckBox::clicked, this, &MainWindow::onTopBoxClicked);

    settings->beginGroup("SerialTest");
    bool checked = settings->value("OnTop", false).toBool();
    settings->endGroup();
    onTopBox->setChecked(checked);

    statusBar()->addPermanentWidget(onTopBox, 0);
    QTimer::singleShot(0, this, &MainWindow::onTopBoxClicked); // run it after UI initialization

    dockInit();

    stateButton->setMinimumHeight(1);
    stateButton->setStyleSheet("*{text-align:left;}");

    updateStatusBar();
}

void MainWindow::updateStatusBar()
{
    Connection::Type type;
    QString connArgsText;
    type = IOConnection->type();
    if(type == Connection::SerialPort)
    {
        serialPinout->show();
        if(IOConnection->isConnected())
        {
            const QString stopbits[4] = {"", tr("OneStop"), tr("TwoStop"), tr("OneAndHalfStop")};
            const QString parities[6] = {tr("NoParity"), "", tr("EvenParity"), tr("OddParity"), tr("SpaceParity"), tr("MarkParity")};

            Connection::SerialPortArgument arg = IOConnection->getSerialPortArgument();
            connArgsText.append((tr("Port") + ": %1 ").arg(arg.name));
            connArgsText.append((tr("BaudRate") + ": %1 ").arg(arg.baudRate));
            connArgsText.append((tr("DataBits") + ": %1 ").arg(arg.dataBits));
            connArgsText.append(tr("StopBits") + ": " + stopbits[(int)arg.stopBits] + " ");
            connArgsText.append(tr("Parity") + ": " + parities[(int)arg.parity] + " ");
            // the value of flowcontrol is not specified
        }
    }
    else if(type == Connection::BT_Client || type == Connection::BLE_Central)
    {
        serialPinout->hide();
        if(IOConnection->isConnected())
        {
            QString remoteName = IOConnection->BT_remoteName();
            connArgsText.append((tr("Remote") + ": %1 ").arg(IOConnection->getBTArgument().deviceAddress.toString()));
            if(!remoteName.isEmpty())
                connArgsText.append((tr("Remote Name") + ": %1 ").arg(IOConnection->BT_remoteName()));
            if(true)
            {
                connArgsText.append((tr("Local") + ": %1 ").arg(IOConnection->BT_localAddress().toString()));
            }
        }
    }
    else if(type == Connection::BT_Server)
    {
        serialPinout->hide();
        if(IOConnection->state() != Connection::Unconnected)
        {
            if(true)
            {
                connArgsText.append((tr("Local") + ": %1 ").arg(IOConnection->BT_localAddress().toString()));
            }
        }
        connArgsText.append((tr("Connected Clients") + ": %1 ").arg(IOConnection->BTServer_clientCount()));
    }
    else if(type == Connection::BLE_Peripheral)
    {
        serialPinout->hide();
    }
    else if(type == Connection::TCP_Client)
    {
        serialPinout->hide();
        if(IOConnection->isConnected())
        {
            Connection::NetworkArgument netArg = IOConnection->getNetworkArgument();
            connArgsText.append((tr("Local") + ": (%1, %2) ").arg(netArg.localAddress.toString()).arg(netArg.localPort));
            connArgsText.append((tr("Remote") + ": (%1, %2) ").arg(netArg.remoteName).arg(netArg.remotePort));
        }
    }
    else if(type == Connection::TCP_Server)
    {
        serialPinout->hide();
        if(IOConnection->state() != Connection::Unconnected)
        {
            Connection::NetworkArgument netArg = IOConnection->getNetworkArgument();
            QString localAddr = netArg.localAddress == QHostAddress::Any ? tr("Any") : netArg.localAddress.toString();
            connArgsText.append((tr("Local") + ": (%1, %2) ").arg(localAddr).arg(netArg.localPort));
        }
        connArgsText.append((tr("Connected Clients") + ": %1 ").arg(IOConnection->TCPServer_clientCount()));
    }
    else if(type == Connection::UDP)
    {
        serialPinout->hide();
        Connection::NetworkArgument netArg = IOConnection->getNetworkArgument();
        if(IOConnection->isConnected())
        {
            QString localAddr = netArg.localAddress == QHostAddress::Any ? tr("Any") : netArg.localAddress.toString();
            connArgsText.append((tr("Local") + ": (%1, %2) ").arg(localAddr).arg(netArg.localPort));
        }
        connArgsText.append((tr("Remote") + ": (%1, %2) ").arg(netArg.remoteName).arg(netArg.remotePort));
    }
#ifdef Q_OS_WIN
    else if(type == Connection::PCAN)
    {
        serialPinout->hide();
        if(IOConnection->isConnected())
        {
            const Connection::PCANArgument arg = IOConnection->getPCANArgument();
            QStringList parts;
            if(arg.fd)
            {
                parts << tr("CAN FD");
                const QString br = fdBitrateSummary(arg.fdBitrate);
                if(!br.isEmpty())
                    parts << br;
            }
            else
            {
                parts << tr("Classic CAN");
                const QString br = classicBtrBitrateText(arg.baudRate);
                if(!br.isEmpty())
                    parts << br;
            }
            connArgsText = parts.join(QStringLiteral(" · "));
        }
    }
#endif
    // PCAN info belongs to the bottom-right side of the status bar; other
    // connection types keep their details next to the state indicator.
    connArgsLabel->setAlignment(type == Connection::PCAN
                                    ? (Qt::AlignRight | Qt::AlignVCenter)
                                    : (Qt::AlignLeft | Qt::AlignVCenter));
    connArgsLabel->setText(connArgsText);
    Connection::State currState = IOConnection->state();
    if(currState == Connection::Connected)
        stateButton->setText(tr("State") + ": OK");
    else if(currState == Connection::Bound || currState == Connection::Connecting)
        stateButton->setText(tr("State") + ": ...");
    else
        stateButton->setText(tr("State") + ": X");
    updateRxTxLen();
}

void MainWindow::updateWindowTitle(Connection::Type type)
{
    setWindowTitle("SerialTest - " + Connection::getTypeName(type));
}

void MainWindow::clearSendedData()
{
    rawSendedData.clear();
    m_TxCount = 0;
    updateRxTxLen(false, true);
}

void MainWindow::clearReceivedData()
{
    rawReceivedData.clear();
    protocolRxData.clear();
    RxMetadata.clear();
    m_RxCount = 0;
    if(dataTab)
        dataTab->clearPendingReceivedData();
    if(protocolTab)
        protocolTab->onReceiveBufferCleared();
    updateRxTxLen(true, false);
}

void MainWindow::setTxDataRecording(bool enabled)
{
    m_TxDataRecording = enabled;
}

void MainWindow::showUpTab(int tabID)
{
    if(ui->funcTab->isVisible())
        ui->funcTab->setCurrentIndex(tabID);
    else
    {
        dockList[tabID]->setVisible(true);
        dockList[tabID]->raise();
    }
}

void MainWindow::setFullScreen(bool isFullScreen)
{
    if(isFullScreen)
    {
        setWindowState(windowState() | Qt::WindowFullScreen);
        showFullScreen();
    }
    else
    {
        setWindowState(windowState() & ~Qt::WindowFullScreen);
        showNormal();
        show();
    }
}

void MainWindow::updateRxTxLen(bool updateRx, bool updateTx)
{
    if(updateRx)
        RxLabel->setText(tr("Rx") + ": " + QString::number(m_RxCount));
    if(updateTx)
        TxLabel->setText(tr("Tx") + ": " + QString::number(m_TxCount));
}

void MainWindow::onIODeviceConnected()
{
    qDebug() << "IODevice Connected";
    updateUITimer->start();
    Connection::Type type = IOConnection->type();
    if(type == Connection::SerialPort)
    {
        if(serialPinout->getEnableState())
            IOConnection->setPolling(true);

        Connection::SerialPortArgument arg;
        arg = IOConnection->getSerialPortArgument();
        deviceTab->saveSPPreference(arg);
    }
    else if(type == Connection::TCP_Client)
    {
        Connection::NetworkArgument arg;
        // get raw user input
        arg = IOConnection->getNetworkArgument(false, false);
        deviceTab->saveTCPClientPreference(arg);
    }
    else if(type == Connection::UDP)
    {
        Connection::NetworkArgument arg;
        // get raw user input
        arg = IOConnection->getNetworkArgument(false, false);
        deviceTab->saveUDPPreference(arg);
    }
    updateStatusBar();
    dataTab->onConnEstablished();
    if(type == Connection::PCAN)
    {
        dataTab->onConnTypeChanged(type);
        showUpTab(1);
    }
}

void MainWindow::onIODeviceDisconnected()
{
    qDebug() << "IODevice Disconnected";
    updateUITimer->stop();
    updateStatusBar();
    updateRxUI();
}

void MainWindow::onIODeviceConnectFailed(const QString& info)
{
    Connection::Type type = IOConnection->type();
    QString msg;
    if(type == Connection::SerialPort)
    {
        msg = tr("Cannot open the serial port.");
    }
    else if(type == Connection::BT_Client || type == Connection::BLE_Central || type == Connection::TCP_Client)
    {
        msg = tr("Cannot establish the connection.");
    }
    else if(type == Connection::BT_Server || type == Connection::TCP_Server)
    {
        msg = tr("Cannot start the server.");
    }
    else if(type == Connection::UDP)
    {
        msg = tr("Cannot bind to the specified address and port.");
    }
#ifdef Q_OS_WIN
    else if(type == Connection::PCAN)
    {
        msg = tr("Cannot open the PCAN channel.");
    }
#endif
    if(!info.isEmpty())
        msg += "\n" + info;
    QMessageBox::warning(this, tr("Error"), msg);
}

void MainWindow::onIODeviceConnectFailed(const QStringList& infoList)
{
    QString info;
    for(const QString& str : infoList)
        info += str + "\n";
    onIODeviceConnectFailed(info.trimmed());
}

// Rx/Tx Data
// **********************************************************************************************************************************************

void MainWindow::readData()
{
    QByteArray newData = IOConnection->readAll();
    if(newData.isEmpty())
        return;

    const bool isPcan = (IOConnection->type() == Connection::PCAN);
    Metadata metadata(rawReceivedData.length(), newData.length(), QDateTime::currentMSecsSinceEpoch());
    if(m_mergeTimestamp && !RxMetadata.isEmpty() && metadata.timestamp - RxMetadata.last().timestamp < m_timestampInterval)
        RxMetadata.last().len += metadata.len;
    else
    {
        RxMetadata.append(metadata);
        if(!isPcan)
            RxUIMetadataBuf += metadata;
    }

    rawReceivedData += newData;
    m_RxCount += newData.length();
    m_rxLabelDirty = true;
    if(!isPcan)
    {
        // CAN payloads are shown in the CAN tables/trace; feeding every byte
        // into the serial text log as well wasted huge amounts of UI time.
        RxUIBuf += newData;
        protocolRxData += newData;
        if(protocolTab)
            protocolTab->onRawDataReceived(newData);
        protocolEngine->feedBytes(newData);
    }
}

void MainWindow::onCanFrameReceived(const CanFrame& frame)
{
    if(dataTab)
        dataTab->appendCanFrame(frame, false);
    protocolEngine->feedCanFrame(frame);
}

void MainWindow::onFrameDecoded(const DecodedFrame& frame)
{
    if(plotTab)
        plotTab->onProtocolFrameDecoded(frame);
}

void MainWindow::sendProtocolFrame(const QString& rule, const QVariantMap& values)
{
    if(!IOConnection->isConnected())
    {
        QMessageBox::warning(this, tr("Error"), tr("No port is opened."));
        return;
    }
    QByteArray bytes;
    CanFrame canFrame;
    QString err;
    if(!protocolEngine->encode(rule, values, &bytes, &canFrame, &err))
    {
        QMessageBox::warning(this, tr("Error"), tr("Protocol encode failed: %1").arg(err));
        return;
    }
    ProtocolRule protoRule;
    protocolEngine->findRule(rule, &protoRule);
    qint64 len = 0;
    QByteArray recorded;
    if(protoRule.type == ProtocolRule::Can)
    {
        len = IOConnection->writeCanFrame(canFrame);
        recorded = canFrame.data;
    }
    else
    {
        len = IOConnection->write(bytes);
        recorded = bytes;
    }
    if(len <= 0)
        return;
    if(m_TxDataRecording)
    {
        rawSendedData += recorded;
        dataTab->appendSendedData(recorded);
    }
    m_TxCount += len;
    updateRxTxLen(false, true);
}

void MainWindow::sendData(const QByteArray& data)
{
    if(!IOConnection->isConnected())
    {
        QMessageBox::warning(this, tr("Error"), tr("No port is opened."));
        dataTab->setRepeat(false);
        return;
    }
    qint64 len = IOConnection->write(data);
    // this happens if an error occurred,
    // or the Tx switch of all clients are disabled.
    if(len <= 0)
        return;
    if(m_TxDataRecording)
    {
        rawSendedData += data;
        dataTab->appendSendedData(data);
    }
    m_TxCount += len;
    updateRxTxLen(false, true);
}

// TODO:
// use the same RxDecoder for edit/plot
// maybe standalone decoder?
void MainWindow::updateRxUI()
{
    if(m_rxLabelDirty)
    {
        m_rxLabelDirty = false;
        updateRxTxLen(true, false);
    }
    if(RxUIBuf.isEmpty())
        return;
    if(dataTab->getRxRealtimeState())
        dataTab->appendReceivedData(RxUIBuf, RxUIMetadataBuf);
    else
        dataTab->queueReceivedData(RxUIBuf, RxUIMetadataBuf);
    if(plotTab->enabled())
        plotTab->newData(RxUIBuf);
    RxUIBuf.clear();
    RxUIMetadataBuf.clear();
}


void MainWindow::onOpacityChanged(qreal value)
{
    setWindowOpacity(value);
    for(auto dock : qAsConst(dockList))
    {
        if(dock->isFloating())
            dock->setWindowOpacity(value);
    }
}

void MainWindow::onAccentChanged(const QColor& color)
{
    Q_UNUSED(color);
    // The accent has already been persisted by SettingsTab; rebuild the theme.
    onThemeChanged(m_currentTheme);
}

static void applyCardShadows(QWidget *root, bool dark)
{
    const QColor shadow = dark ? QColor(0, 0, 0, 145) : QColor(28, 43, 82, 48);
    const QList<QGroupBox *> boxes = root->findChildren<QGroupBox *>();
    for(QGroupBox *box : boxes)
    {
        // Avoid expensive offscreen rendering for cards containing live logs/tables/plots.
        bool hasHeavyChild = false;
        const QList<QWidget *> children = box->findChildren<QWidget *>();
        for(QWidget *child : children)
        {
            if(child->inherits("QPlainTextEdit") || child->inherits("QTextEdit")
               || child->inherits("QAbstractItemView") || child->inherits("QCustomPlot"))
            {
                hasHeavyChild = true;
                break;
            }
        }
        if(hasHeavyChild)
        {
            box->setGraphicsEffect(nullptr);
            continue;
        }
        QGraphicsDropShadowEffect *effect = new QGraphicsDropShadowEffect(box);
        effect->setBlurRadius(dark ? 28 : 24);
        effect->setOffset(0, dark ? 6 : 5);
        effect->setColor(shadow);
        box->setGraphicsEffect(effect);
    }
}

void MainWindow::onThemeChanged(const QString& themeName)
{
    m_currentTheme = themeName;
    const bool dark = (themeName == "miuix_dark" || themeName == "qdss_dark");

    QVector<QColor> seeds;
    QString accentHex;
    if(settings)
    {
        settings->beginGroup("SerialTest");
        const QStringList stored = settings->value("Accent_Scheme", QStringList()).toStringList();
        for(const QString &hex : stored)
        {
            QColor c(hex);
            if(c.isValid())
                seeds.append(c);
        }
        accentHex = settings->value("Accent_Color", "").toString();
        settings->endGroup();
    }
    if(!accentHex.isEmpty())
    {
        QColor storedPrimary(accentHex);
        if(storedPrimary.isValid())
        {
            if(seeds.isEmpty() || seeds.first() != storedPrimary)
                seeds.prepend(storedPrimary);
        }
    }
    if(seeds.isEmpty())
        seeds.append(MiuixStyle::defaultAccent(dark));
    const MiuixStyle::ColorScheme scheme = MiuixStyle::schemeFromSeeds(dark, seeds);
    const QColor accent = scheme.primary;

    const QString qssString = MiuixStyle::buildStyleSheet(dark, scheme);
    const QColor onAccent = scheme.onPrimary;
    const QColor surface = scheme.surface;
    const QColor onSurface = scheme.onSurface;

    qApp->setProperty("miuixAccent", accent);
    qApp->setProperty("miuixDark", dark);

    if(qApp->style() == nullptr || qApp->style()->objectName().compare("fusion", Qt::CaseInsensitive) != 0)
        qApp->setStyle(QStyleFactory::create("Fusion"));

    // Repolishing the whole application is expensive: only do it when the
    // stylesheet actually changes (accent/theme), and only rebuild card
    // shadows when switching between light and dark.
    const bool styleChanged = (qssString != m_lastQss);
    QPalette pal;
    if(dark)
    {
        pal.setColor(QPalette::Window, surface);
        pal.setColor(QPalette::WindowText, onSurface);
        pal.setColor(QPalette::Base, QColor("#1E1E24"));
        pal.setColor(QPalette::AlternateBase, QColor("#24242B"));
        pal.setColor(QPalette::ToolTipBase, QColor("#F0F1F6"));
        pal.setColor(QPalette::ToolTipText, QColor("#1F2329"));
        pal.setColor(QPalette::Text, QColor("#F2F3F7"));
        pal.setColor(QPalette::Button, QColor("#2A2A31"));
        pal.setColor(QPalette::ButtonText, QColor("#F2F3F7"));
        pal.setColor(QPalette::BrightText, QColor("#FFFFFF"));
        pal.setColor(QPalette::Link, accent);
        pal.setColor(QPalette::Highlight, accent);
        pal.setColor(QPalette::HighlightedText, onAccent);
        pal.setColor(QPalette::Disabled, QPalette::Text, QColor("#6E7382"));
        pal.setColor(QPalette::Disabled, QPalette::WindowText, QColor("#6E7382"));
        pal.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#6E7382"));
    }
    else
    {
        pal.setColor(QPalette::Window, surface);
        pal.setColor(QPalette::WindowText, onSurface);
        pal.setColor(QPalette::Base, QColor("#FFFFFF"));
        pal.setColor(QPalette::AlternateBase, QColor("#F6F7FB"));
        pal.setColor(QPalette::ToolTipBase, QColor("#20242E"));
        pal.setColor(QPalette::ToolTipText, QColor("#FFFFFF"));
        pal.setColor(QPalette::Text, QColor("#1F2329"));
        pal.setColor(QPalette::Button, QColor("#E9ECF2"));
        pal.setColor(QPalette::ButtonText, QColor("#1F2329"));
        pal.setColor(QPalette::BrightText, QColor("#FFFFFF"));
        pal.setColor(QPalette::Link, accent);
        pal.setColor(QPalette::Highlight, accent);
        pal.setColor(QPalette::HighlightedText, onAccent);
        pal.setColor(QPalette::Disabled, QPalette::Text, QColor("#A9AFBD"));
        pal.setColor(QPalette::Disabled, QPalette::WindowText, QColor("#A9AFBD"));
        pal.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#A9AFBD"));
    }
    if(styleChanged)
    {
        qApp->setPalette(pal);
        if(!isVisible())
        {
            qApp->setStyleSheet(qssString);
            m_lastQss = qssString;
        }
        else
        {
            // Let the click / swatch repaint first, then repolish once with the
            // newest colors (QSS repolish of all widgets is inherently heavy).
            m_pendingQss = qssString;
            if(!m_styleApplyScheduled)
            {
                m_styleApplyScheduled = true;
                QTimer::singleShot(0, this, [this]()
                {
                    m_styleApplyScheduled = false;
                    if(m_pendingQss.isEmpty() || m_pendingQss == m_lastQss)
                        return;
                    qApp->setStyleSheet(m_pendingQss);
                    m_lastQss = m_pendingQss;
                });
            }
        }
    }
    if(!m_shadowApplied || m_shadowDark != dark)
    {
        applyCardShadows(this, dark);
        m_shadowApplied = true;
        m_shadowDark = dark;
    }
    if(dataTab)
        dataTab->refreshLogColors();
}

void MainWindow::dockInit()
{
    setDockNestingEnabled(true);
    QDockWidget* dock;
    QWidget* widget;
    int count = ui->funcTab->count();
    for(int i = 0; i < count; i++)
    {
        dock = new QDockWidget(ui->funcTab->tabText(0), this);
        qDebug() << "dock name" << ui->funcTab->tabText(0);
        dock->setFeatures(QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetMovable);// movable is necessary, otherwise the dock cannot be dragged
        dock->setAllowedAreas(Qt::AllDockWidgetAreas);
        dock->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        widget = ui->funcTab->widget(0);
        dock->setWidget(widget);
        // For saveState()/restoreState()
        dock->setObjectName(widget->objectName() + "DockWidget");
        connect(dock, &QDockWidget::topLevelChanged, this, &MainWindow::onDockTopLevelChanged);
        connect(dock, &QDockWidget::visibilityChanged, this, [this, widget](bool visible)
        {
            if(visible && widget && widget == protocolTab)
                protocolTab->refreshFromReceivedData();
        });
        dock->installEventFilter(this);
        addDockWidget(Qt::BottomDockWidgetArea, dock);
        if(!dockList.isEmpty())
            tabifyDockWidget(dockList[0], dock);
        dockList.append(dock);
    }
    ui->funcTab->hide();
    ui->centralwidget->hide();
    dockList[0]->setVisible(true);
    dockList[0]->raise();

    // Restore the geometry and the state of dock widgets
    settings->beginGroup("SerialTest");
    const QByteArray windowStateData = QByteArray::fromBase64(settings->value("WindowState", "").toString().toLatin1());
    settings->endGroup();
    if(!windowStateData.isEmpty())
    {
        restoreState(windowStateData);
    }
}


void MainWindow::onDockTopLevelChanged(bool topLevel)
{
    if(topLevel) // some widget is floating now
        onOpacityChanged(windowOpacity());
}

void MainWindow::onMergeTimestampChanged(bool enabled)
{
    m_mergeTimestamp = enabled;
}

void MainWindow::onTimestampIntervalChanged(int interval)
{
    m_timestampInterval = interval;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if(dockList.contains((QDockWidget*)watched))
    {
        QDockWidget* dock = qobject_cast<QDockWidget*>(watched);
        if(event->type() == QEvent::Close && dock->isFloating())
        {
            // ignore Alt+F4, just dock it.
            dock->setFloating(false);
            event->ignore(); // calling ignore() is necessary for QCloseEvent
            return true;
        }
    }
    return false;
}

// platform specific
// **********************************************************************************************************************************************


void MainWindow::onTopBoxClicked()
{
    if(onTopBox == nullptr)
        return;
    bool checked = onTopBox->isChecked();
    setWindowFlag(Qt::WindowStaysOnTopHint, checked);
    show();
    settings->beginGroup("SerialTest");
    settings->setValue("OnTop", checked);
    settings->endGroup();
}


