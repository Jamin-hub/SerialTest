#ifndef CTRLTAB_H
#define CTRLTAB_H

#include <QWidget>
#include <QTextCodec>
#include <QRegularExpression>
#include <QMap>
#include "protocol.h"

class ProtocolEngine;
class ControlItem;

namespace Ui
{
class CtrlTab;
}

class CtrlTab : public QWidget
{
    Q_OBJECT

public:
    explicit CtrlTab(QWidget *parent = nullptr);
    ~CtrlTab();

public slots:
    void setDataCodec(QTextCodec *codec);
    void setTouchScroll(bool enabled);
    void setProtocolEngine(ProtocolEngine *engine);
    void onFrameDecoded(const DecodedFrame& frame);
    void loadCtrlPanel(const QString& data);
protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
private slots:
    void onCtrlItemDestroyed();
    void onProtocolChanged();
    void onControlFrameRequest(const QString& rule, const QVariantMap& values);
    void on_ctrl_clearButton_clicked();
    void on_ctrl_importButton_clicked();
    void on_ctrl_exportButton_clicked();
    void addCtrlItem();
private:
    Ui::CtrlTab *ui;

    int ctrlItemCount = 0;
    QTextCodec* dataCodec = nullptr;
    QRegularExpression* commentRegExp = nullptr;
    ProtocolEngine* m_protocol = nullptr;
    QStringList m_ruleNames;
    QMap<QString, QStringList> m_fieldsByRule;
    QMap<QString, QString> m_ruleDirections;
    void bindControlItem(ControlItem *c);
signals:
    void send(const QByteArray& data);
    void sendFrameRequest(const QString& rule, const QVariantMap& values);
    void newDataCodec(QTextCodec *codec);
};

#endif // CTRLTAB_H
