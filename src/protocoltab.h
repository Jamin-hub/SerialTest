#ifndef PROTOCOLTAB_H
#define PROTOCOLTAB_H

#include <QWidget>
#include <QJsonObject>
#include <QVector>
#include "protocol.h"

class QTimer;
class QTableWidgetItem;
class ProtocolEngine;

namespace Ui
{
class ProtocolTab;
}

class ProtocolTab : public QWidget
{
    Q_OBJECT
public:
    explicit ProtocolTab(QWidget *parent = nullptr);
    ~ProtocolTab();

    static QJsonObject exampleConfig();
    void setReceiveBuffer(QByteArray *buffer);
public slots:
    void refreshFromReceivedData();
    void setProtocolEngine(ProtocolEngine *engine);
    void onFrameDecoded(const DecodedFrame& frame);
    void onCanFrameReceived(const CanFrame& frame);
    void onRawDataReceived(const QByteArray &data);
    void onReceiveBufferCleared();
protected:
    void showEvent(QShowEvent *event) override;
private slots:
    void on_proto_enableBox_toggled(bool checked);
    void on_proto_loadButton_clicked();
    void on_proto_saveButton_clicked();
    void on_proto_exampleButton_clicked();
    void on_proto_newButton_clicked();
    void on_proto_fieldsButton_clicked();
    void on_proto_testButton_clicked();
    void on_proto_clearLogButton_clicked();
    void on_proto_reparseButton_clicked();
    void on_proto_sendButton_clicked();
    void on_proto_ruleBox_currentTextChanged(const QString& text);
    void on_proto_logRuleBox_currentIndexChanged(int index);
    void onProtocolChanged();
    void flushLog();
    void updateParseStatus();
    void onFieldItemChanged(QTableWidgetItem *item);
signals:
    void sendFrameRequest(const QString& rule, const QVariantMap& values);
private:
    Ui::ProtocolTab *ui;
    ProtocolEngine* m_engine = nullptr;
    void refreshRuleList();
    void refreshFieldTable();
    void appendLog(const DecodedFrame& frame);
    void appendLogRow(const DecodedFrame& frame);
    void loadConfig(const QJsonObject& obj);
    QVector<DecodedFrame> m_pendingLog;
    QVector<DecodedFrame> m_logFrames; // cached frames for rule filtering
    void refilterLog();
    bool logRuleMatches(const DecodedFrame &frame) const;
    QTimer* m_logTimer = nullptr;
    QByteArray* m_rxBuffer = nullptr;
    QVector<CanFrame> m_canRawHistory;
    qint64 m_canFramesSinceReset = 0;
    bool m_hasLastCanFrame = false;
    CanFrame m_lastCanFrame;
    QTimer* m_statusTimer = nullptr;
    qint64 m_bytesSinceReset = 0;
    qint64 m_framesSinceReset = 0;
    QByteArray m_previewBuf;
    QString describeRules() const;
    QString describeRuleList(const QVector<ProtocolRule> &rules) const;
    void reparseReceivedData();
    bool m_updatingFieldTable = false;
};

#endif // PROTOCOLTAB_H
