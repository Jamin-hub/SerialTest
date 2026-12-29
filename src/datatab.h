#ifndef DATATAB_H
#define DATATAB_H

#include <QWidget>
#include <QScrollBar>
#include <QTextDecoder>


#include "mysettings.h"
#include "connection.h"
#include "metadata.h"
#include "protocol.h"
#include <QHash>
#include <QStringList>

namespace Ui
{
class DataTab;
}
class QTableWidget;
class QTableWidgetItem;
class QTabWidget;
class QTimer;

class DataTab : public QWidget
{
    Q_OBJECT

public:
    explicit DataTab(QByteArray* RxBuf, QVector<Metadata>* RxMetadataBuf, QByteArray* TxBuf, QWidget *parent = nullptr);
    ~DataTab();

    void appendSendedData(const QByteArray &data);
    void appendReceivedData(const QByteArray &data, const QVector<Metadata>& metadata);
    void queueReceivedData(const QByteArray &data, const QVector<Metadata>& metadata);
    void flushPendingReceivedData();
    void clearPendingReceivedData();
    void syncReceivedEditWithData();
    void syncSendedEditWithData();
    void setConnection(Connection* conn);
    void refreshLogColors();
    void appendCanFrame(const CanFrame &frame, bool sent);
    void clearCanLog();
    void clearCanTables();

    void setRepeat(bool state);
    bool getRxRealtimeState();
    void initSettings();

public slots:
    void onConnTypeChanged(Connection::Type type);
    void onConnEstablished();
    void onRecordDataChanged(bool enabled);
    void onClearBehaviorChanged(bool clearBoth);
    void onRxClearSignalReceived();

private slots:
    void saveDataPreference();
    void on_data_encodingSetButton_clicked();
    void on_sendButton_clicked();
    void on_receivedHexBox_stateChanged(int arg1);
    void on_receivedClearButton_clicked();
    void on_sendEdit_textChanged(const QString &arg1);
    void on_data_repeatCheckBox_stateChanged(int arg1);
    void on_receivedCopyButton_clicked();
    void on_receivedExportButton_clicked();
    void on_data_suffixTypeBox_currentIndexChanged(int index);
    void on_receivedUpdateButton_clicked();
    void on_data_flowDTRBox_clicked(bool checked);
    void on_data_flowRTSBox_clicked(bool checked);
    void on_data_unescapeBox_stateChanged(int arg1);

    void onLogSelectionChanged();

    void on_sendedEnableBox_stateChanged(int arg1);
    void onCanTxContextMenu(const QPoint &pos);

    void on_receivedTimestampBox_stateChanged(int arg1);
    void on_receivedRealtimeBox_stateChanged(int arg1);
    void onCanTxItemChanged(QTableWidgetItem *item);

    void recordDataToBeSent();
private:
    Ui::DataTab *ui;

    QIODevice* IODevice;
    Connection* m_connection = nullptr;
    MySettings* settings;
    QTimer* repeatTimer;

    QScrollBar* RxSlider;

    bool isReceivedDataHex = false;
    bool isSendedDataHex = false;
    bool RxTimestampEnabled = false;
    bool TxTimestampEnabled = false;
    bool unescapeSendedData = false;

    QTextCodec* dataCodec = nullptr; // for Tx and generating Rx decoder
    QTextDecoder* RxDecoder = nullptr; // for Rx UI, a multi-byte character might be split.
    char lastReceivedByte = '\0';
    int RxHexCounter = 0, TxHexCounter = 0;
    QByteArray* rawReceivedData = nullptr;
    QVector<Metadata>* RxMetadata;
    QByteArray* rawSendedData = nullptr;

    bool acceptClearSignal = false;

    struct LogEntry
    {
        bool sent = false;
        qint64 timestamp = 0;
        QByteArray raw;
        QString text;
    };
    QVector<LogEntry> m_logEntries;
    qint64 m_logEntryBytes = 0;
    QByteArray m_pendingRx;
    QVector<Metadata> m_pendingRxMetadata;
    QColor m_lastDataColor, m_lastSentArrow, m_lastRecvArrow, m_lastSentTs, m_lastRecvTs;

    QColor logSendColor() const;
    QColor logReceiveColor() const;
    QColor logDataColor() const;
    QColor logArrowColor(bool sent) const;
    QColor logTimestampColor(bool sent) const;
    QString logBody(const LogEntry &entry) const;
    void appendLogEntryVisual(const LogEntry &entry, bool forceNewLine = false);
    void appendLogToDocument(bool sent, qint64 timestamp, bool withTimestamp, const QString &text, bool forceNewLine, bool arrowEveryLine = true);
    void appendLogEntry(const LogEntry &entry, bool forceNewLine = false);
    void trimLogDocument(int maxChars);
    void rebuildLog();
    void clearLogDirection(bool sent);
    QString logTextForDirection(bool sent) const;

    QHash<quint64, int> m_canRxRows, m_canTxRows;
    QHash<quint64, qint64> m_canRxLastMs, m_canTxLastMs;
    QVector<CanFrame> m_canTxFrames;
    QStringList m_canTxComments;
    bool m_updatingCanTx = false;
    bool editCanFrameDialog(CanFrame *frame, QString *comment, bool addMode);
    void updateCanTxRow(int row);
    void sendCanTxRow(int row);
    void deleteCanTxRow(int row);
    void rebuildCanTxRows();
    int canTxPeriodMs(int row) const;
    bool canTxIsCyclic(int row) const;
    void applyCanTxTrigger(int row, bool cyclic);
    void updateCanTxTimerState();
    void onCanTxTimer();
    QTimer *m_canTxTimer = nullptr;
    QHash<quint64, qint64> m_canTxNextDue;
    void appendCanRow(QTableWidget *table, QHash<quint64, int> &rows, QHash<quint64, qint64> &lastMs, const CanFrame &frame, bool sent);
    struct PendingCanFrame
    {
        CanFrame frame;
        bool sent = false;
    };
    QVector<PendingCanFrame> m_pendingCanFrames;
    QTimer *m_canFlushTimer = nullptr;
    void flushCanFrames();
    void fillCanTraceRow(int row, const CanFrame &frame, bool sent);
    QTabWidget *m_canModeTabs = nullptr;
    QTableWidget *m_canTraceTable = nullptr;
    void loadPreference();
    void showUpTabHelper(int tabID);
    inline QString stringWithTimestamp(const QString& str, qint64 timestamp) const;

    void clearRxData();
signals:
    void send(const QByteArray& data);
    void setDataCodec(QTextCodec* codec);
    void setPlotDecoder(QTextDecoder* decoder);
    void updateRxTxLen(bool updateRx, bool updateTx);
    void clearSendedData();
    void clearReceivedData();
    void canFrameSendRequest(const CanFrame &frame);
    void clearGraph();
    void setTxDataRecording(bool enabled);
    void showUpTab(int tabID);
};

#endif // DATATAB_H
