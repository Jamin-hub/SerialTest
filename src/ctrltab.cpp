#include "ctrltab.h"
#include "ui_ctrltab.h"

#include "controlitem.h"
#include "protocol.h"
#include "util.h"

#include <QDateTime>
#include <QFileDialog>
#include <QMessageBox>
#include <QJsonDocument>
#include <QJsonArray>
#include <QScroller>
#include <QMimeData>

CtrlTab::CtrlTab(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::CtrlTab)
{
    ui->setupUi(this);

    connect(ui->ctrl_addCMDButton, &QPushButton::clicked, this, &CtrlTab::addCtrlItem);
    connect(ui->ctrl_addSliderButton, &QPushButton::clicked, this, &CtrlTab::addCtrlItem);
    connect(ui->ctrl_addCheckBoxButton, &QPushButton::clicked, this, &CtrlTab::addCtrlItem);
    connect(ui->ctrl_addSpinBoxButton, &QPushButton::clicked, this, &CtrlTab::addCtrlItem);

    commentRegExp = new QRegularExpression("^#.+$", QRegularExpression::MultilineOption);
    commentRegExp->optimize();

    ui->ctrl_dataEdit->hide();
}

CtrlTab::~CtrlTab()
{
    delete ui;
}

void CtrlTab::setDataCodec(QTextCodec *codec)
{
    dataCodec = codec;
    emit newDataCodec(dataCodec);
}

// remember to change on_ctrl_importButton_clicked() if related code is changed
void CtrlTab::addCtrlItem()
{
    ControlItem::Type type = ControlItem::Command;
    QString buttonName = sender()->objectName();
    if(buttonName.contains("CMD"))
        type = ControlItem::Command;
    else if(buttonName.contains("Slider"))
        type = ControlItem::Slider;
    else if(buttonName.contains("CheckBox"))
        type = ControlItem::CheckBox;
    else if(buttonName.contains("SpinBox"))
        type = ControlItem::SpinBox;
    QBoxLayout* p = static_cast<QBoxLayout*>(ui->ctrl_itemContents->layout());
    ControlItem* c = new ControlItem(type);
    bindControlItem(c);
    c->setDataCodec(dataCodec);
    p->insertWidget(ctrlItemCount++, c);
}

void CtrlTab::bindControlItem(ControlItem *c)
{
    connect(c, &ControlItem::send, this, &CtrlTab::send);
    connect(c, &ControlItem::sendFrameRequest, this, &CtrlTab::onControlFrameRequest);
    connect(c, &ControlItem::destroyed, this, &CtrlTab::onCtrlItemDestroyed);
    connect(this, &CtrlTab::newDataCodec, c, &ControlItem::setDataCodec);
    c->setAvailableBindings(m_ruleNames, m_fieldsByRule, m_ruleDirections);
}

void CtrlTab::setProtocolEngine(ProtocolEngine *engine)
{
    m_protocol = engine;
    if(m_protocol)
        connect(m_protocol, &ProtocolEngine::configChanged, this, &CtrlTab::onProtocolChanged);
    onProtocolChanged();
}

void CtrlTab::onProtocolChanged()
{
    m_ruleNames.clear();
    m_fieldsByRule.clear();
    m_ruleDirections.clear();
    if(m_protocol)
    {
        for(const auto &r : m_protocol->rules())
        {
            m_ruleNames << r.name;
            QStringList fields;
            for(const auto &f : r.fields)
                fields << f.name;
            m_fieldsByRule[r.name] = fields;
            m_ruleDirections[r.name] = r.direction;
        }
        ui->ctrl_protoLabel->setText(tr("Protocol rules: %1").arg(m_ruleNames.size()));
    }
    else
        ui->ctrl_protoLabel->clear();

    const QList<ControlItem*> list = ui->ctrl_itemContents->findChildren<ControlItem*>(QString(), Qt::FindDirectChildrenOnly);
    for(ControlItem *c : list)
        c->setAvailableBindings(m_ruleNames, m_fieldsByRule, m_ruleDirections);
}

void CtrlTab::onControlFrameRequest(const QString& rule, const QVariantMap& values)
{
    emit sendFrameRequest(rule, values);
}

void CtrlTab::onFrameDecoded(const DecodedFrame& frame)
{
    const QList<ControlItem*> list = ui->ctrl_itemContents->findChildren<ControlItem*>(QString(), Qt::FindDirectChildrenOnly);
    for(ControlItem *c : list)
    {
        if(c->isBindingEnabled() && c->bindRule() == frame.ruleName && c->bindDirection() != "tx")
        {
            for(const QString &field : c->bindFields())
            {
                if(frame.fields.contains(field))
                {
                    c->applyRxValue(frame.fields.value(field));
                    break;
                }
            }
        }
    }
}

void CtrlTab::onCtrlItemDestroyed()
{
    ctrlItemCount--;
}


void CtrlTab::on_ctrl_clearButton_clicked()
{
    const QList<ControlItem*> list = ui->ctrl_itemContents->findChildren<ControlItem*>(QString(), Qt::FindDirectChildrenOnly);
    for(auto it = list.begin(); it != list.end(); ++it)
        (*it)->deleteLater();
}

// remember to change addCtrlItem() if related code is changed
void CtrlTab::on_ctrl_importButton_clicked()
{
    bool flag = true;
    QString fileName;
    fileName = QFileDialog::getOpenFileName(this, tr("Import Control Panel"), QString(), tr("Config files") + " (*.json);;" + tr("All files") + " (*.*)");
    if(fileName.isEmpty())
        return;
    QFile file(fileName);
    flag &= file.open(QFile::ReadOnly | QFile::Text);
    loadCtrlPanel(QString::fromUtf8(file.readAll()));
    file.close();
    QMessageBox::information(this, tr("Info"), flag ? tr("Successed!") : tr("Failed!"));
}

void CtrlTab::loadCtrlPanel(const QString& data)
{
    QBoxLayout* p = static_cast<QBoxLayout*>(ui->ctrl_itemContents->layout());
    QString dataStr = data;
    dataStr.remove(*commentRegExp);
    QJsonArray dataArray = QJsonDocument::fromJson(dataStr.toUtf8()).array();
    for(auto it = dataArray.begin(); it != dataArray.end(); ++it)
    {
        ControlItem* c = new ControlItem();
        c->setDataCodec(dataCodec);
        p->insertWidget(ctrlItemCount++, c);
        if(c->load(it->toObject()))
            bindControlItem(c);
        else
            c->deleteLater();
    }
}

void CtrlTab::on_ctrl_exportButton_clicked()
{
    if(ctrlItemCount == 0)
    {
        QMessageBox::information(this, tr("Info"), tr("Please add item first"));
        return;
    }
    bool flag = true;
    const QList<ControlItem*> list = ui->ctrl_itemContents->findChildren<ControlItem*>(QString(), Qt::FindDirectChildrenOnly);
    QString fileName;
    fileName = QFileDialog::getSaveFileName(this, tr("Export Control Panel"), "ctrl_" + QDateTime::currentDateTime().toString("yyyy-MM-dd_hh-mm-ss") + ".json", tr("Config files") + " (*.json);;" + tr("All files") + " (*.*)");
    if(fileName.isEmpty())
        return;
    QFile file(fileName);
    flag &= file.open(QFile::WriteOnly | QFile::Text);
    QJsonArray dataArray;
    for(auto it = list.begin(); it != list.end(); ++it)
        dataArray.append((*it)->save());
    QJsonDocument jsonData;
    jsonData.setArray(dataArray);
    flag &= file.write(jsonData.toJson()) != -1;
    file.close();
    QMessageBox::information(this, tr("Info"), flag ? tr("Successed!") : tr("Failed!"));
}

void CtrlTab::dragEnterEvent(QDragEnterEvent *event)
{
    QList<QUrl> urlList = event->mimeData()->urls();
    if(urlList.size() == 1 && !Util::getValidLocalFilename(urlList).isEmpty())
        event->acceptProposedAction();
}

void CtrlTab::dropEvent(QDropEvent *event)
{
    QString filename = Util::getValidLocalFilename(event->mimeData()->urls());
    if(!filename.isEmpty())
    {
        if(filename.isEmpty())
            return;
        QFile file(filename);
        file.open(QFile::ReadOnly | QFile::Text);
        loadCtrlPanel(QString::fromUtf8(file.readAll()));
        file.close();
    }
}

void CtrlTab::setTouchScroll(bool enabled)
{
    if(enabled)
    {
        QScroller::grabGesture(ui->ctrl_itemArea);
    }
    else
    {
        QScroller::ungrabGesture(ui->ctrl_itemArea);
    }
}
