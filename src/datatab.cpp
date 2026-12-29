#include "datatab.h"
#include "util.h"
#include "ui_datatab.h"
#include "miuixstyle.h"

#include <QApplication>
#include <QTextBlock>
#include <QPlainTextEdit>
#include <QFontMetrics>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextCharFormat>
#include <QTextBlockFormat>
#include <QTextFragment>
#include <QTextOption>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QMenu>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QMessageBox>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTabWidget>
#include <QHeaderView>
#include <QPushButton>

#include <QTimer>
#include <QTextCodec>
#include <QMessageBox>
#include <QClipboard>
#include <QFileDialog>
#include <QSerialPort>
#include <QDateTime>
#include <QDebug>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QScopedValueRollback>

static const int kLogMaxChars = 300000;

namespace
{
// Compact in-cell editor so CAN frame cells edit directly in place instead of
// showing a large rounded floating input over neighbouring cells.
class CanCellDelegate : public QStyledItemDelegate
{
public:
    explicit CanCellDelegate(QObject *parent = nullptr) : QStyledItemDelegate(parent) {}
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        QLineEdit *edit = new QLineEdit(parent);
        edit->setFrame(false);
        // Opaque cell-colored background: without it the item text painted by
        // the view stays visible underneath and overlaps the editor text.
        const bool dark = qApp->property("miuixDark").toBool();
        const QColor base = dark ? QColor("#26262D") : QColor("#FFFFFF");
        const QColor text = dark ? QColor("#F2F3F7") : QColor("#141820");
        QColor accent = qApp->property("miuixAccent").value<QColor>();
        if(!accent.isValid())
            accent = QColor("#3482FF");
        edit->setStyleSheet(QString("QLineEdit, QLineEdit:hover, QLineEdit:focus {"
            " background-color: %1; color: %2; border: 1px solid %3; border-radius: 5px;"
            " padding: 0 4px; margin: 0; min-height: 0; }")
            .arg(base.name(QColor::HexRgb), text.name(QColor::HexRgb), accent.name(QColor::HexRgb)));
        return edit;
    }
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        editor->setGeometry(option.rect);
    }
};

// Trigger-mode editor (Manual / Cyclic) for the CAN transmit table.
class CanTriggerDelegate : public QStyledItemDelegate
{
public:
    explicit CanTriggerDelegate(QObject *parent = nullptr) : QStyledItemDelegate(parent) {}
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        QComboBox *cb = new QComboBox(parent);
        // Fully opaque in-cell styling so the underlying cell text does not
        // bleed through and overlap the combo text.
        const bool dark = qApp->property("miuixDark").toBool();
        const QColor base = dark ? QColor("#26262D") : QColor("#FFFFFF");
        const QColor text = dark ? QColor("#F2F3F7") : QColor("#141820");
        QColor accent = qApp->property("miuixAccent").value<QColor>();
        if(!accent.isValid())
            accent = QColor("#3482FF");
        cb->setStyleSheet(QString(
            "QComboBox, QComboBox:hover, QComboBox:focus {"
            " background-color: %1; color: %2; border: 1px solid %3; border-radius: 5px;"
            " padding: 0 18px 0 6px; margin: 0; min-height: 0; }"
            "QComboBox::drop-down { width: 16px; border: none; background: transparent; }"
            "QComboBox QLineEdit { background: transparent; border: none; padding: 0; min-height: 0; }")
            .arg(base.name(QColor::HexRgb), text.name(QColor::HexRgb), accent.name(QColor::HexRgb)));
        cb->addItem(QObject::tr("Manual"), false);
        cb->addItem(QObject::tr("Cyclic"), true);
        return cb;
    }
    void setEditorData(QWidget *editor, const QModelIndex &index) const override
    {
        QComboBox *cb = qobject_cast<QComboBox *>(editor);
        if(!cb)
            return;
        const bool cyclic = index.data(Qt::UserRole).toBool();
        cb->setCurrentIndex(cyclic ? 1 : 0);
    }
    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override
    {
        QComboBox *cb = qobject_cast<QComboBox *>(editor);
        if(!cb)
            return;
        // DataTab::onCanTxItemChanged applies the period/trigger rules.
        model->setData(index, cb->currentText(), Qt::EditRole);
    }
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        editor->setGeometry(option.rect);
    }
};

quint64 canRowKey(const CanFrame &frame)
{
    return (static_cast<quint64>(frame.id) << 2) | (frame.extended ? 1 : 0) | (frame.fd ? 2 : 0);
}

QString canIdText(const CanFrame &frame)
{
    return QString("%1h").arg(frame.id, frame.extended ? 8 : 3, 16, QLatin1Char('0')).toUpper();
}

QString canTypeText(const CanFrame &frame)
{
    QString type = frame.fd ? QObject::tr("CAN FD") : QObject::tr("CAN");
    if(frame.extended)
        type += " " + QObject::tr("Ext");
    if(frame.rtr)
        type += " RTR";
    return type;
}

bool parseHexBytes(const QString &text, QByteArray *out)
{
    QString hex = text;
    hex.remove(QRegularExpression("\\s+"));
    hex.remove("0x", Qt::CaseInsensitive);
    if(hex.size() % 2 != 0 || !QRegularExpression("^[0-9A-Fa-f]*$").match(hex).hasMatch())
        return false;
    if(out)
        *out = QByteArray::fromHex(hex.toLatin1());
    return true;
}

// Hex display is wrapped into short lines: a single multi-megabyte line makes
// QPlainTextEdit's layout extremely slow and also prevents per-line trimming.
QString hexDumpText(const QByteArray &raw, int bytesPerLine = 32)
{
    if(raw.isEmpty())
        return QString();
    const int lineLen = bytesPerLine * 3 - 1;
    QString out;
    out.reserve(raw.size() * 3 + raw.size() / bytesPerLine + 1);
    for(int off = 0; off < raw.size(); off += bytesPerLine)
    {
        if(off > 0)
            out += QStringLiteral("\n  ");
        const QByteArray chunk = raw.mid(off, bytesPerLine);
        const QString hex = QString::fromLatin1(chunk.toHex(' '));
        out += hex.left(qMin(lineLen, hex.size()));
    }
    return out;
}
} // namespace

DataTab::DataTab(QByteArray* RxBuf, QVector<Metadata>* RxMetadataBuf, QByteArray* TxBuf, QWidget *parent) :
    QWidget(parent),
    ui(new Ui::DataTab),
    rawReceivedData(RxBuf),
    RxMetadata(RxMetadataBuf),
    rawSendedData(TxBuf)
{
    ui->setupUi(this);
    repeatTimer = new QTimer();
    RxSlider = ui->logEdit->verticalScrollBar();
    ui->logEdit->setLineWrapMode(QPlainTextEdit::NoWrap);
    ui->logEdit->document()->setMaximumBlockCount(6000); // bound UI document size
    connect(ui->logEdit, &QPlainTextEdit::selectionChanged, this, &DataTab::onLogSelectionChanged);

    ui->dataDisplayCard->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    ui->dataStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    if(QVBoxLayout *rootLayout = qobject_cast<QVBoxLayout *>(layout()))
        rootLayout->setStretchFactor(ui->dataDisplayCard, 1);

    // Keep the four option cards compact and visually consistent. The group
    // box stylesheet already supplies the card padding, so the inner layouts
    // use no margins: this centres the controls vertically inside the white
    // card (instead of pushing them towards the bottom edge).
    const QList<QGroupBox *> optionBoxes = {ui->data_suffixBox, ui->data_repeatBox, ui->data_flowControlBox, ui->data_encodingBox};
    for(QGroupBox *box : optionBoxes)
    {
        box->setFixedHeight(70);
        box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        ui->horizontalLayout_7->setStretchFactor(box, 1);
        if(QHBoxLayout *inner = qobject_cast<QHBoxLayout *>(box->layout()))
        {
            inner->setContentsMargins(0, 0, 0, 0);
            inner->setSpacing(6);
            for(int i = 0; i < inner->count(); ++i)
            {
                if(QWidget *w = inner->itemAt(i)->widget())
                    inner->setAlignment(w, Qt::AlignVCenter);
            }
        }
    }
    ui->horizontalLayout_7->setSpacing(8);
    // Minimum sizes derived from the actual contents so labels and encoding
    // names are never clipped when the panel gets narrow.
    ui->data_suffixCheckBox->setFixedWidth(22);
    ui->data_unescapeBox->setFixedWidth(22);
    ui->data_suffixTypeBox->setMinimumWidth(92);
    ui->repeatDelayEdit->setFixedWidth(72);
    ui->data_encodingNameBox->setMinimumWidth(98);
    ui->data_suffixBox->setMinimumWidth(140);
    ui->data_repeatBox->setMinimumWidth(174);
    ui->data_flowControlBox->setMinimumWidth(136);
    ui->data_encodingBox->setMinimumWidth(232);

    // CAN frame tables (PCAN-View style). Use fixed/interactive widths rather
    // than ResizeToContents for the live receive tables: Qt recalculating the
    // width of every column for every incoming frame was the main cause of UI
    // stalls under high bus load. The Data column takes the remaining width.
    for(QTableWidget *table : {ui->canRxTable, ui->canTxTable})
    {
        table->horizontalHeader()->setMinimumHeight(32);
        table->verticalHeader()->setVisible(false);
        table->verticalHeader()->setDefaultSectionSize(28);
        table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
    }
    const QFontMetrics canFm = ui->canRxTable->fontMetrics();
    auto canWidth = [&canFm](QTableWidget *table, int col, const QString &sample)
    {
        const QString header = table->horizontalHeaderItem(col) ? table->horizontalHeaderItem(col)->text() : QString();
        return qMax(56, qMax(canFm.horizontalAdvance(sample), canFm.horizontalAdvance(header)) + 32);
    };
    QHeaderView *rxHeader = ui->canRxTable->horizontalHeader();
    for(int c : {0, 1, 2, 4, 5})
        rxHeader->setSectionResizeMode(c, QHeaderView::Interactive);
    rxHeader->setSectionResizeMode(3, QHeaderView::Stretch);
    ui->canRxTable->setColumnWidth(0, canWidth(ui->canRxTable, 0, QStringLiteral("00000000h")));
    ui->canRxTable->setColumnWidth(1, canWidth(ui->canRxTable, 1, QStringLiteral("CAN FD Ext RTR")));
    ui->canRxTable->setColumnWidth(2, canWidth(ui->canRxTable, 2, QStringLiteral("64")));
    ui->canRxTable->setColumnWidth(4, canWidth(ui->canRxTable, 4, QStringLiteral("9999 ms")));
    ui->canRxTable->setColumnWidth(5, canWidth(ui->canRxTable, 5, QStringLiteral("999999")));
    QHeaderView *txHeader = ui->canTxTable->horizontalHeader();
    for(int c : {0, 1, 2, 5})
        txHeader->setSectionResizeMode(c, QHeaderView::Interactive);
    txHeader->setSectionResizeMode(3, QHeaderView::Stretch);
    txHeader->setSectionResizeMode(7, QHeaderView::Stretch);
    // Give Period and Trigger enough room to read and edit comfortably.
    txHeader->setSectionResizeMode(4, QHeaderView::Fixed);
    txHeader->setSectionResizeMode(6, QHeaderView::Fixed);
    ui->canTxTable->setColumnWidth(0, canWidth(ui->canTxTable, 0, QStringLiteral("00000000h")));
    ui->canTxTable->setColumnWidth(1, canWidth(ui->canTxTable, 1, QStringLiteral("CAN FD Ext RTR")));
    ui->canTxTable->setColumnWidth(2, canWidth(ui->canTxTable, 2, QStringLiteral("64")));
    ui->canTxTable->setColumnWidth(5, canWidth(ui->canTxTable, 5, QStringLiteral("999999")));
    ui->canTxTable->setColumnWidth(4, qMax(84, canWidth(ui->canTxTable, 4, QStringLiteral("9999 ms"))));
    ui->canTxTable->setColumnWidth(6, qMax(84, canWidth(ui->canTxTable, 6, QStringLiteral("Manual"))));
    ui->canTxTable->setEditTriggers(QAbstractItemView::DoubleClicked
                                   | QAbstractItemView::EditKeyPressed
                                   | QAbstractItemView::AnyKeyPressed);
    ui->canTxTable->setItemDelegate(new CanCellDelegate(ui->canTxTable));
    ui->canTxTable->setItemDelegateForColumn(6, new CanTriggerDelegate(ui->canTxTable));
    connect(ui->canTxTable, &QTableWidget::itemChanged, this, &DataTab::onCanTxItemChanged);
    m_canTxTimer = new QTimer(this);
    m_canTxTimer->setInterval(5);
    connect(m_canTxTimer, &QTimer::timeout, this, &DataTab::onCanTxTimer);
    m_canFlushTimer = new QTimer(this);
    m_canFlushTimer->setSingleShot(true);
    m_canFlushTimer->setInterval(30);
    connect(m_canFlushTimer, &QTimer::timeout, this, &DataTab::flushCanFrames);
    ui->canTxTable->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->canTxTable, &QTableWidget::customContextMenuRequested, this, &DataTab::onCanTxContextMenu);

    // PCAN-View style tabs: the classic Receive / Transmit tables plus a
    // chronological Trace of every frame (both directions interleaved).
    if(ui->canViewPage && ui->canViewPage->layout())
    {
        QVBoxLayout *canLayout = qobject_cast<QVBoxLayout *>(ui->canViewPage->layout());
        if(canLayout)
        {
            canLayout->removeWidget(ui->canSplitter);
            m_canModeTabs = new QTabWidget(ui->canViewPage);
            m_canModeTabs->setObjectName("canModeTabs");
            m_canModeTabs->setDocumentMode(true);
            QWidget *rxTxPage = new QWidget(m_canModeTabs);
            QVBoxLayout *rxTxLayout = new QVBoxLayout(rxTxPage);
            rxTxLayout->setContentsMargins(0, 6, 0, 0);
            rxTxLayout->setSpacing(0);
            rxTxLayout->addWidget(ui->canSplitter);
            m_canModeTabs->addTab(rxTxPage, tr("Receive / Transmit"));

            QWidget *tracePage = new QWidget(m_canModeTabs);
            QVBoxLayout *traceLayout = new QVBoxLayout(tracePage);
            traceLayout->setContentsMargins(0, 6, 0, 0);
            traceLayout->setSpacing(0);
            m_canTraceTable = new QTableWidget(tracePage);
            m_canTraceTable->setObjectName("canTraceTable");
            m_canTraceTable->setColumnCount(6);
            m_canTraceTable->setHorizontalHeaderLabels({tr("Time"), tr("Direction"), tr("CAN-ID"), tr("Type"), tr("Length"), tr("Data")});
            m_canTraceTable->horizontalHeader()->setMinimumHeight(32);
            m_canTraceTable->verticalHeader()->setVisible(false);
            m_canTraceTable->verticalHeader()->setDefaultSectionSize(28);
            m_canTraceTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            m_canTraceTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
            m_canTraceTable->setSelectionBehavior(QAbstractItemView::SelectRows);
            m_canTraceTable->setSelectionMode(QAbstractItemView::SingleSelection);
            m_canTraceTable->setAlternatingRowColors(false);
            QHeaderView *traceHeader = m_canTraceTable->horizontalHeader();
            for(int c : {0, 1, 2, 3, 4})
                traceHeader->setSectionResizeMode(c, QHeaderView::Interactive);
            traceHeader->setSectionResizeMode(5, QHeaderView::Stretch);
            const QFontMetrics traceFm = m_canTraceTable->fontMetrics();
            auto traceWidth = [&](int col, const QString &sample)
            {
                const QString header = m_canTraceTable->horizontalHeaderItem(col) ? m_canTraceTable->horizontalHeaderItem(col)->text() : QString();
                return qMax(56, qMax(traceFm.horizontalAdvance(sample), traceFm.horizontalAdvance(header)) + 32);
            };
            m_canTraceTable->setColumnWidth(0, traceWidth(0, QStringLiteral("00:00:00.000")));
            m_canTraceTable->setColumnWidth(1, traceWidth(1, QString::fromUtf8("← Rx")));
            m_canTraceTable->setColumnWidth(2, traceWidth(2, QStringLiteral("00000000h")));
            m_canTraceTable->setColumnWidth(3, traceWidth(3, QStringLiteral("CAN FD Ext RTR")));
            m_canTraceTable->setColumnWidth(4, traceWidth(4, QStringLiteral("64")));
            traceLayout->addWidget(m_canTraceTable);
            m_canModeTabs->addTab(tracePage, tr("Trace"));
            QPushButton *clearCanLogButton = new QPushButton(tr("Clear CAN Log"), m_canModeTabs);
            clearCanLogButton->setObjectName("canClearLogButton");
            clearCanLogButton->setCursor(Qt::PointingHandCursor);
            connect(clearCanLogButton, &QPushButton::clicked, this, &DataTab::clearCanLog);
            m_canModeTabs->setCornerWidget(clearCanLogButton, Qt::TopRightCorner);
            canLayout->addWidget(m_canModeTabs);
        }
    }
    ui->dataStack->setCurrentIndex(0);

    connect(ui->sendEdit, &QLineEdit::returnPressed, this, &DataTab::on_sendButton_clicked);
    connect(repeatTimer, &QTimer::timeout, this, &DataTab::on_sendButton_clicked);
}

DataTab::~DataTab()
{
    delete ui;
}

void DataTab::onConnTypeChanged(Connection::Type type)
{
    const bool isCan = (type == Connection::PCAN);
    ui->data_flowControlBox->setVisible(type == Connection::SerialPort);
    if(ui->dataStack)
        ui->dataStack->setCurrentIndex(isCan ? 1 : 0);
    if(ui->dataToolbarWidget)
        ui->dataToolbarWidget->setVisible(!isCan);
    if(ui->sendInputWidget)
        ui->sendInputWidget->setVisible(!isCan);
    if(ui->dataOptionsWidget)
        ui->dataOptionsWidget->setVisible(!isCan);
}

void DataTab::initSettings()
{
    settings = MySettings::defaultSettings();
    loadPreference();

    connect(ui->receivedHexBox, &QCheckBox::clicked, this, &DataTab::saveDataPreference);
    connect(ui->receivedLatestBox, &QCheckBox::clicked, this, &DataTab::saveDataPreference);
    connect(ui->receivedTimestampBox, &QCheckBox::clicked, this, &DataTab::saveDataPreference);
    connect(ui->receivedRealtimeBox, &QCheckBox::clicked, this, &DataTab::saveDataPreference);
    connect(ui->sendedEnableBox, &QCheckBox::clicked, this, &DataTab::saveDataPreference);
    connect(ui->data_unescapeBox, &QCheckBox::clicked, this, &DataTab::saveDataPreference);
    connect(ui->data_suffixCheckBox, &QCheckBox::clicked, this, &DataTab::saveDataPreference);
    connect(ui->data_suffixTypeBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &DataTab::saveDataPreference);
    connect(ui->data_suffixEdit, &QLineEdit::editingFinished, this, &DataTab::saveDataPreference);
    // this might be changed by the program, so use stateChanged() rather than clicked()
    connect(ui->data_repeatCheckBox, &QCheckBox::stateChanged, this, &DataTab::saveDataPreference);
    connect(ui->repeatDelayEdit, &QLineEdit::editingFinished, this, &DataTab::saveDataPreference);
    connect(ui->data_flowDTRBox, &QCheckBox::clicked, this, &DataTab::saveDataPreference);
    connect(ui->data_flowRTSBox, &QCheckBox::clicked, this, &DataTab::saveDataPreference);
}

void DataTab::on_data_encodingSetButton_clicked()
{
    QTextCodec* newCodec;
    QComboBox* box;
    box = ui->data_encodingNameBox;
    newCodec = QTextCodec::codecForName(box->currentText().toLatin1());
    if(newCodec != nullptr)
    {
        if(RxDecoder != nullptr)
            delete RxDecoder;
        dataCodec = newCodec;
        box->setCurrentText(dataCodec->name());
        emit setDataCodec(dataCodec);
        RxDecoder = dataCodec->makeDecoder(); // clear state machine
        emit setPlotDecoder(dataCodec->makeDecoder());// clear state machine, standalone decoder for DataTab/PlotTab
        settings->beginGroup("SerialTest_Data");
        settings->setValue("Encoding_Name", ui->data_encodingNameBox->currentText());
        settings->endGroup();
    }
    else
    {
        QMessageBox::information(this, tr("Info"), ui->data_encodingNameBox->currentText() + " " + tr("is not a valid encoding."));
        if(dataCodec != nullptr)
            box->setCurrentText(dataCodec->name());
        else
        {
            box->setCurrentText("UTF-8");
            on_data_encodingSetButton_clicked();
        }
    }
}

void DataTab::saveDataPreference()
{
    if(settings->group() != "")
        return;
    settings->beginGroup("SerialTest_Data");
    settings->setValue("Recv_Hex", ui->receivedHexBox->isChecked());
    settings->setValue("Recv_Latest", ui->receivedLatestBox->isChecked());
    settings->setValue("Recv_Timestamp", ui->receivedTimestampBox->isChecked());
    settings->setValue("Recv_Realtime", ui->receivedRealtimeBox->isChecked());
    settings->setValue("Send_Hex", ui->receivedHexBox->isChecked());
    settings->setValue("Send_Enabled", ui->sendedEnableBox->isChecked());
    settings->setValue("Send_Unescape", ui->data_unescapeBox->isChecked());
    settings->setValue("Suffix_Enabled", ui->data_suffixCheckBox->isChecked());
    settings->setValue("Suffix_Type", ui->data_suffixTypeBox->currentIndex());
    settings->setValue("Suffix_Context", ui->data_suffixEdit->text());
    settings->setValue("Repeat_Enabled", ui->data_repeatCheckBox->isChecked());
    settings->setValue("Repeat_Delay", ui->repeatDelayEdit->text());
    settings->setValue("Flow_DTR", ui->data_flowDTRBox->isChecked());
    settings->setValue("Flow_RTS", ui->data_flowRTSBox->isChecked());
    //Encoding_Name will not be saved there, because it need to be verified
    settings->endGroup();
}

// settings->setValue\((.+), ui->(.+)->currentIndex.+
// ui->$2->setCurrentIndex(settings->value($1).toInt());
// settings->setValue\((.+), ui->(.+)->text.+
// ui->$2->setText(settings->value($1).toString());

void DataTab::loadPreference()
{
    // default preferences are defined there
    // setChecked() will trigger on_xxx_stateChanged(), but on_xxx_clicked() will not be triggered
    settings->beginGroup("SerialTest_Data");
    ui->receivedHexBox->setChecked(settings->value("Recv_Hex", false).toBool());
    ui->receivedLatestBox->setChecked(settings->value("Recv_Latest", true).toBool());
    ui->receivedTimestampBox->setChecked(settings->value("Recv_Timestamp", false).toBool());
    ui->receivedRealtimeBox->setChecked(settings->value("Recv_Realtime", true).toBool());
    ui->sendedEnableBox->setChecked(settings->value("Send_Enabled", true).toBool());
    ui->data_unescapeBox->setChecked(settings->value("Send_Unescape", false).toBool());
    ui->data_suffixCheckBox->setChecked(settings->value("Suffix_Enabled", false).toBool());
    ui->data_suffixTypeBox->setCurrentIndex(settings->value("Suffix_Type", 2).toInt());
    ui->data_suffixEdit->setText(settings->value("Suffix_Context", "").toString());
    ui->data_repeatCheckBox->setChecked(settings->value("Repeat_Enabled", false).toBool());
    ui->repeatDelayEdit->setText(settings->value("Repeat_Delay", 1000).toString());
    ui->data_flowDTRBox->setChecked(settings->value("Flow_DTR", false).toBool());
    ui->data_flowRTSBox->setChecked(settings->value("Flow_RTS", false).toBool());
    ui->data_encodingNameBox->setCurrentText(settings->value("Encoding_Name", "UTF-8").toString());
    ui->sendEdit->setText(settings->value("Data", "").toString());
    settings->endGroup();
    on_data_encodingSetButton_clicked();
}

void DataTab::on_data_suffixTypeBox_currentIndexChanged(int index)
{
    ui->data_suffixEdit->setVisible(index != 2 && index != 3);
    ui->data_suffixEdit->setPlaceholderText(tr("Suffix") + ((index == 1) ? "(Hex)" : ""));
}

void DataTab::on_receivedHexBox_stateChanged(int arg1)
{
    // Only affects data received from now on; existing log entries stay as-is
    // (rebuilding the whole log on every toggle caused visible freezes).
    isReceivedDataHex = (arg1 == Qt::Checked);
    isSendedDataHex = isReceivedDataHex;
}


void DataTab::on_receivedTimestampBox_stateChanged(int arg1)
{
    // Only affects data received from now on (no full log rebuild).
    RxTimestampEnabled = (arg1 == Qt::Checked);
}

void DataTab::on_receivedClearButton_clicked()
{
    lastReceivedByte = '\0'; // anything but '\r'
    emit clearReceivedData();
    emit clearSendedData();
    m_logEntries.clear();
    m_logEntryBytes = 0;
    rebuildLog();
    clearCanTables();
    emit clearGraph();
}

void DataTab::on_sendEdit_textChanged(const QString &arg1)
{
    Q_UNUSED(arg1);
    repeatTimer->stop();
    ui->data_repeatCheckBox->setChecked(false);
}

void DataTab::on_data_repeatCheckBox_stateChanged(int arg1)
{
    if(arg1 == Qt::Checked)
    {
        repeatTimer->setInterval(ui->repeatDelayEdit->text().toInt());
        repeatTimer->start();
    }
    else
        repeatTimer->stop();
}

void DataTab::on_receivedCopyButton_clicked()
{
    QString selection = ui->logEdit->textCursor().selectedText();
    if(selection.isEmpty())
        QApplication::clipboard()->setText(ui->logEdit->toPlainText());
    else
        QApplication::clipboard()->setText(selection.replace(QChar(0x2029), '\n'));
}

void DataTab::on_receivedExportButton_clicked()
{
    bool flag = true;
    QString fileName, selection;
    fileName = QFileDialog::getSaveFileName(this, tr("Export data"), "data_" + QDateTime::currentDateTime().toString("yyyy-MM-dd_hh-mm-ss") + ".txt");
    if(fileName.isEmpty())
        return;
    QFile file(fileName);
    selection = ui->logEdit->textCursor().selectedText();
    flag &= file.open(QFile::WriteOnly | QFile::Text);
    if(selection.isEmpty())
        flag &= file.write(ui->logEdit->toPlainText().toUtf8()) != -1;
    else
        flag &= file.write(dataCodec->fromUnicode(selection.replace(QChar(0x2029), '\n'))) != -1;
    file.close();
    QMessageBox::information(this, tr("Info"), flag ? tr("Successed!") : tr("Failed!"));
}

void DataTab::on_receivedUpdateButton_clicked()
{
    // "Realtime" off buffers incoming bytes; Update shows everything received so far.
    flushPendingReceivedData();
    if(ui->receivedLatestBox->isChecked())
        RxSlider->setValue(RxSlider->maximum());
}

void DataTab::on_receivedRealtimeBox_stateChanged(int arg1)
{
    if(arg1 == Qt::Checked)
        flushPendingReceivedData();
}

void DataTab::queueReceivedData(const QByteArray &data, const QVector<Metadata> &metadata)
{
    if(data.isEmpty())
        return;
    m_pendingRx += data;
    m_pendingRxMetadata += metadata;
    if(m_pendingRx.size() > 4 * 1024 * 1024) // bound buffered data
    {
        const int drop = m_pendingRx.size() - 2 * 1024 * 1024;
        m_pendingRx.remove(0, drop);
        qint64 toDrop = drop;
        while(toDrop > 0 && !m_pendingRxMetadata.isEmpty())
        {
            toDrop -= m_pendingRxMetadata.first().len;
            m_pendingRxMetadata.removeFirst();
        }
    }
}

void DataTab::flushPendingReceivedData()
{
    if(m_pendingRx.isEmpty())
        return;
    const QByteArray data = m_pendingRx;
    const QVector<Metadata> metadata = m_pendingRxMetadata;
    m_pendingRx.clear();
    m_pendingRxMetadata.clear();
    appendReceivedData(data, metadata);
}

void DataTab::clearPendingReceivedData()
{
    m_pendingRx.clear();
    m_pendingRxMetadata.clear();
}

void DataTab::on_sendButton_clicked()
{
    QByteArray data;
    if(isSendedDataHex)
        data = QByteArray::fromHex(ui->sendEdit->text().toLatin1());
    else
    {
        if(unescapeSendedData)
            data = Util::unescape(ui->sendEdit->text(), dataCodec);
        else
            data = dataCodec->fromUnicode(ui->sendEdit->text());
    }
    if(ui->data_suffixCheckBox->isChecked())
    {
        if(ui->data_suffixTypeBox->currentIndex() == 0)
        {
            if(unescapeSendedData)
                data += Util::unescape(ui->data_suffixEdit->text(), dataCodec);
            else
                data += dataCodec->fromUnicode(ui->data_suffixEdit->text());
        }
        else if(ui->data_suffixTypeBox->currentIndex() == 1)
            data += QByteArray::fromHex(ui->data_suffixEdit->text().toLatin1());
        else if(ui->data_suffixTypeBox->currentIndex() == 2)
            data += "\r\n";
        else if(ui->data_suffixTypeBox->currentIndex() == 3)
            data += "\n";
    }

    emit send(data);
}

void DataTab::syncReceivedEditWithData()
{
    rebuildLog();
}

void DataTab::syncSendedEditWithData()
{
    rebuildLog();
}

void DataTab::setConnection(Connection* conn)
{
    m_connection = conn;
}

void DataTab::onConnEstablished()
{
    if(m_connection->type() == Connection::SerialPort)
    {
        ui->data_flowRTSBox->setVisible(m_connection->getSerialPortArgument().flowControl != QSerialPort::HardwareControl);
        // sync states from serial to UI
        // ui->data_flowRTSBox->setChecked(m_connection->SP_isRequestToSend());
        // ui->data_flowDTRBox->setChecked(m_connection->SP_isDataTerminalReady());

        // sync states from UI to serial
        //
        // Some devices, such as Quectel EC200U/EC600U/EG912U, may not support getting or setting the DTR/RTS signals.
        // When attempting these operations on such devices, they may report QSerialPort::UnknownError instead of QSerialPort::UnsupportedOperationError.
        // This can cause the Connection class to close the device unexpectedly.
        // These errors should be ignored when syncing the DTR/RTS state with the device.

        const auto oldErrorList = m_connection->SP_getIgnoredErrorList();
        auto errorList = oldErrorList;
        errorList.append(QSerialPort::UnknownError);
        m_connection->SP_setIgnoredErrorList(errorList);
        if(ui->data_flowDTRBox->isChecked() != m_connection->SP_isDataTerminalReady())
            on_data_flowDTRBox_clicked(ui->data_flowDTRBox->isChecked());
        if(ui->data_flowRTSBox->isChecked() != m_connection->SP_isRequestToSend())
            on_data_flowRTSBox_clicked(ui->data_flowRTSBox->isChecked());
        m_connection->SP_setIgnoredErrorList(oldErrorList);
    }
}

void DataTab::setRepeat(bool state)
{
    ui->data_repeatCheckBox->setChecked(state);
    // stateChanged() will be emitted
}

bool DataTab::getRxRealtimeState()
{
    return ui->receivedRealtimeBox->isChecked();
}


static QColor blendColor(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(a.redF() * (1.0 - t) + b.redF() * t,
                            a.greenF() * (1.0 - t) + b.greenF() * t,
                            a.blueF() * (1.0 - t) + b.blueF() * t);
}

QColor DataTab::logSendColor() const
{
    return logArrowColor(true);
}

QColor DataTab::logReceiveColor() const
{
    return logDataColor();
}

QColor DataTab::logDataColor() const
{
    // Message bodies always use the default text color (both directions).
    const MiuixStyle::ColorScheme scheme = MiuixStyle::currentScheme();
    if(scheme.onSurface.isValid())
        return scheme.onSurface;
    return qApp->property("miuixDark").toBool() ? QColor("#E8EAF2") : QColor("#232832");
}

QColor DataTab::logArrowColor(bool sent) const
{
    // Sent arrows use the primary accent, received arrows the tertiary color.
    const MiuixStyle::ColorScheme scheme = MiuixStyle::currentScheme();
    if(sent)
    {
        if(scheme.primary.isValid())
            return scheme.primary;
        QColor c = qApp->property("miuixAccent").value<QColor>();
        if(!c.isValid())
            c = QColor("#3482FF");
        if(qApp->property("miuixDark").toBool())
            c = c.lighter(122);
        return c;
    }
    if(scheme.tertiary.isValid())
        return scheme.tertiary;
    return qApp->property("miuixDark").toBool() ? QColor("#6FD3C7") : QColor("#0F8A7E");
}

QColor DataTab::logTimestampColor(bool sent) const
{
    // Muted variant of the direction color: distinct from the bright arrow
    // and from the default-colored data body.
    const MiuixStyle::ColorScheme scheme = MiuixStyle::currentScheme();
    const QColor surface = scheme.surface.isValid()
        ? scheme.surface
        : (qApp->property("miuixDark").toBool() ? QColor("#1B1B20") : QColor("#F4F6FA"));
    return blendColor(logArrowColor(sent), surface, 0.45);
}

QString DataTab::logBody(const LogEntry &entry) const
{
    if(entry.sent)
        return isSendedDataHex ? hexDumpText(entry.raw) : entry.text;
    if(isReceivedDataHex)
        return hexDumpText(entry.raw);
    return entry.text;
}

void DataTab::appendLogToDocument(bool sent, qint64 timestamp, bool withTimestamp, const QString &text, bool forceNewLine, bool arrowEveryLine)
{
    if(text.isEmpty())
        return;
    QTextDocument *doc = ui->logEdit->document();
    QTextCursor cur(doc);
    cur.movePosition(QTextCursor::End);

    const int dirValue = sent ? 2 : 1;
    const bool atLineStartBefore = doc->isEmpty() || (cur.positionInBlock() == 0);
    if(!doc->isEmpty() && !atLineStartBefore)
    {
        const int lastDir = doc->lastBlock().blockFormat().property(QTextFormat::UserProperty).toInt();
        if(forceNewLine || lastDir != dirValue)
            cur.insertBlock();
    }

    // New blocks inherit the block format, so set the direction property once.
    QTextBlockFormat directionFormat = cur.blockFormat();
    directionFormat.setProperty(QTextFormat::UserProperty, dirValue);
    cur.setBlockFormat(directionFormat);

    QStringList lines = text.split(QLatin1Char('\n'));
    for(QString &line : lines)
    {
        if(line.endsWith(QLatin1Char('\r')))
            line.chop(1);
    }

    QTextCharFormat dataFmt;
    dataFmt.setForeground(logDataColor());
    QTextCharFormat arrowFmt;
    arrowFmt.setForeground(logArrowColor(sent));
    arrowFmt.setFontWeight(QFont::DemiBold);
    QTextCharFormat tsFmt;
    tsFmt.setForeground(logTimestampColor(sent));
    const QString arrow = sent ? QStringLiteral("→ ") : QStringLiteral("← ");
    const QString tsPrefix = withTimestamp ? stringWithTimestamp(QString(), timestamp) : QString();

    const bool needFirstArrow = doc->isEmpty() || cur.positionInBlock() == 0;
    for(int i = 0; i < lines.size(); ++i)
    {
        const QString &line = lines.at(i);
        if(i > 0)
        {
            cur.insertBlock();
            QTextBlockFormat bf = cur.blockFormat();
            bf.setProperty(QTextFormat::UserProperty, dirValue);
            cur.setBlockFormat(bf);
        }
        const bool needArrow = (i > 0 ? arrowEveryLine : needFirstArrow) && !line.isEmpty();
        if(needArrow)
            cur.insertText(arrow, arrowFmt);
        if(i == 0 && withTimestamp)
            cur.insertText(tsPrefix, tsFmt);
        if(!line.isEmpty())
            cur.insertText(line, dataFmt);
    }
}

void DataTab::appendLogEntryVisual(const LogEntry &entry, bool forceNewLine)
{
    const QString body = logBody(entry);
    const bool withTs = RxTimestampEnabled;
    const bool newLine = forceNewLine || entry.sent || withTs;
    const bool isHex = entry.sent ? isSendedDataHex : isReceivedDataHex;
    appendLogToDocument(entry.sent, entry.timestamp, withTs, body, newLine, !isHex);
}

void DataTab::appendLogEntry(const LogEntry &entry, bool forceNewLine)
{
    m_logEntries.append(entry);
    m_logEntryBytes += entry.raw.size();
    int drop = 0;
    if(m_logEntries.size() > 6000)
        drop = m_logEntries.size() - 5000;
    const qint64 maxEntryBytes = 8 * 1024 * 1024;
    int dropBytes = 0;
    if(m_logEntryBytes > maxEntryBytes)
    {
        qint64 bytes = m_logEntryBytes;
        while(dropBytes < m_logEntries.size() - 1 && bytes > maxEntryBytes / 2)
        {
            bytes -= m_logEntries.at(dropBytes).raw.size();
            ++dropBytes;
        }
    }
    drop = qMax(drop, dropBytes);
    if(drop > 0)
    {
        for(int i = 0; i < drop; ++i)
            m_logEntryBytes -= m_logEntries.at(i).raw.size();
        m_logEntries.remove(0, drop);
    }
    appendLogEntryVisual(entry, forceNewLine);
}

void DataTab::trimLogDocument(int maxChars)
{
    // QTextDocument's block limit alone does not bound a single huge block
    // (e.g. HEX output without newlines). Drop whole leading blocks, then trim
    // characters from the first block if one block alone is still too large.
    QTextDocument *doc = ui->logEdit->document();
    if(!doc || doc->characterCount() <= maxChars)
        return;
    QTextCursor cur(doc);
    cur.beginEditBlock();
    while(doc->characterCount() > maxChars && doc->blockCount() > 1)
    {
        const int target = doc->characterCount() - maxChars;
        QTextBlock b = doc->firstBlock();
        int removed = 0;
        while(b.next().isValid() && removed < target)
        {
            removed += b.length();
            b = b.next();
        }
        const int cut = b.position();
        if(cut <= 0)
            break;
        cur.setPosition(0);
        cur.setPosition(cut, QTextCursor::KeepAnchor);
        cur.removeSelectedText();
    }
    while(doc->characterCount() > maxChars && doc->blockCount() == 1)
    {
        const int over = doc->characterCount() - maxChars;
        cur.setPosition(0);
        cur.setPosition(over, QTextCursor::KeepAnchor);
        cur.removeSelectedText();
    }
    cur.endEditBlock();
}

void DataTab::rebuildLog()
{
    // Disable repaints/undo while the whole document is regenerated, otherwise
    // toggling HEX/timestamps on a large log freezes the UI.
    QTextDocument *doc = ui->logEdit->document();
    ui->logEdit->blockSignals(true);
    ui->logEdit->setUpdatesEnabled(false);
    const bool undoEnabled = doc->isUndoRedoEnabled();
    doc->setUndoRedoEnabled(false);
    ui->logEdit->clear();
    {
        QTextCursor batch(doc);
        batch.beginEditBlock();
        for(const LogEntry &entry : qAsConst(m_logEntries))
            appendLogEntryVisual(entry);
        batch.endEditBlock();
    }
    trimLogDocument(kLogMaxChars);
    doc->setUndoRedoEnabled(undoEnabled);
    ui->logEdit->setUpdatesEnabled(true);
    ui->logEdit->blockSignals(false);
    if(ui->receivedLatestBox->isChecked())
        RxSlider->setValue(RxSlider->maximum());
}

void DataTab::clearLogDirection(bool sent)
{
    QVector<LogEntry> keep;
    keep.reserve(m_logEntries.size());
    for(const LogEntry &entry : qAsConst(m_logEntries))
    {
        if(entry.sent != sent)
            keep.append(entry);
    }
    m_logEntries = keep;
    m_logEntryBytes = 0;
    for(const LogEntry &e : qAsConst(m_logEntries))
        m_logEntryBytes += e.raw.size();
    rebuildLog();
}

QString DataTab::logTextForDirection(bool sent) const
{
    QStringList lines;
    const QTextDocument *doc = ui->logEdit->document();
    for(QTextBlock block = doc->begin(); block.isValid(); block = block.next())
    {
        const int dir = block.blockFormat().property(QTextFormat::UserProperty).toInt();
        if((dir == 2) == sent)
            lines.append(block.text());
    }
    return lines.join(QLatin1Char('\n'));
}

void DataTab::refreshLogColors()
{
    if(!ui || !ui->logEdit)
        return;
    const QColor dataColor = logDataColor();
    const QColor sentArrow = logArrowColor(true);
    const QColor recvArrow = logArrowColor(false);
    const QColor sentTs = logTimestampColor(true);
    const QColor recvTs = logTimestampColor(false);
    if(dataColor == m_lastDataColor && sentArrow == m_lastSentArrow && recvArrow == m_lastRecvArrow
       && sentTs == m_lastSentTs && recvTs == m_lastRecvTs)
        return;
    m_lastDataColor = dataColor;
    m_lastSentArrow = sentArrow;
    m_lastRecvArrow = recvArrow;
    m_lastSentTs = sentTs;
    m_lastRecvTs = recvTs;

    QTextDocument *doc = ui->logEdit->document();
    QTextCursor edit(doc);
    ui->logEdit->setUpdatesEnabled(false);
    edit.beginEditBlock();
    // 1) Whole document gets the default data color in one operation.
    QTextCharFormat base;
    base.setForeground(dataColor);
    edit.select(QTextCursor::Document);
    edit.mergeCharFormat(base);
    // 2) Re-color only arrows and timestamps block by block.
    for(QTextBlock block = doc->begin(); block.isValid(); block = block.next())
    {
        const bool sent = block.blockFormat().property(QTextFormat::UserProperty).toInt() == 2;
        const QString text = block.text();
        int pos = 0;
        const QString arrow = sent ? QStringLiteral("→ ") : QStringLiteral("← ");
        if(text.startsWith(arrow))
        {
            QTextCursor c(doc);
            c.setPosition(block.position());
            c.setPosition(block.position() + arrow.size(), QTextCursor::KeepAnchor);
            QTextCharFormat f;
            f.setForeground(sent ? sentArrow : recvArrow);
            f.setFontWeight(QFont::DemiBold);
            c.mergeCharFormat(f);
            pos = arrow.size();
        }
        if(pos < text.size() && text.at(pos) == QLatin1Char('['))
        {
            const int close = text.indexOf(QLatin1Char(']'), pos);
            if(close > pos)
            {
                int end = close + 1;
                if(end < text.size() && text.at(end) == QLatin1Char(' '))
                    ++end;
                QTextCursor c(doc);
                c.setPosition(block.position() + pos);
                c.setPosition(block.position() + end, QTextCursor::KeepAnchor);
                QTextCharFormat f;
                f.setForeground(sent ? sentTs : recvTs);
                c.mergeCharFormat(f);
            }
        }
    }
    edit.endEditBlock();
    ui->logEdit->setUpdatesEnabled(true);
}

void DataTab::appendSendedData(const QByteArray& data)
{
    if(data.isEmpty())
        return;
    LogEntry entry;
    entry.sent = true;
    entry.timestamp = QDateTime::currentMSecsSinceEpoch();
    entry.raw = data;
    entry.text = dataCodec ? dataCodec->toUnicode(data) : QString::fromLatin1(data);
    ui->logEdit->setUpdatesEnabled(false);
    {
        QTextCursor batch(ui->logEdit->document());
        batch.beginEditBlock();
        appendLogEntry(entry, true);
        batch.endEditBlock();
    }
    trimLogDocument(kLogMaxChars);
    ui->logEdit->setUpdatesEnabled(true);
    RxSlider->setValue(RxSlider->maximum());
}

void DataTab::appendReceivedData(const QByteArray &data, const QVector<Metadata>& metadata)
{
    // Record cursor position and selection
    QTextCursor textCursor = ui->logEdit->textCursor();
    int sliderPos = 0;
    if(!ui->receivedLatestBox->isChecked())
        sliderPos = RxSlider->sliderPosition();

    const auto nextTimestamp = []()
    {
        return QDateTime::currentMSecsSinceEpoch();
    };

    // Batch all document edits of one update tick into a single edit block
    // with repaints suspended; per-entry cursor edits with live updates made
    // QPlainTextEdit layout the document thousands of times per burst.
    QTextDocument *logDoc = ui->logEdit->document();
    ui->logEdit->setUpdatesEnabled(false);
    QTextCursor batchCursor(logDoc);
    batchCursor.beginEditBlock();

    if(isReceivedDataHex)
    {
        qint64 offset = 0;
        if(RxTimestampEnabled)
        {
            for(const Metadata &item : metadata)
            {
                const QByteArray dataItem = data.mid(offset, item.len);
                offset += item.len;
                if(dataItem.isEmpty())
                    continue;
                LogEntry entry;
                entry.sent = false;
                entry.timestamp = item.timestamp;
                entry.raw = dataItem;
                entry.text = hexDumpText(dataItem);
                appendLogEntry(entry, true);
            }
        }
        const QByteArray dataItem = data.mid(offset);
        if(!dataItem.isEmpty())
        {
            LogEntry entry;
            entry.sent = false;
            entry.timestamp = nextTimestamp();
            entry.raw = dataItem;
            entry.text = hexDumpText(dataItem);
            appendLogEntry(entry, RxTimestampEnabled);
        }
        RxHexCounter += dataItem.length();
    }
    else
    {
        qint64 offset = 0;
        if(RxTimestampEnabled)
        {
            for(const Metadata &item : metadata)
            {
                const QByteArray dataItem = data.mid(offset, item.len);
                offset += item.len;
                if(dataItem.isEmpty())
                    continue;
                QString decoded;
                if(lastReceivedByte == '\r' && dataItem.cbegin() != dataItem.cend() && *dataItem.cbegin() == '\n')
                    decoded = RxDecoder->toUnicode(dataItem.right(dataItem.size() - 1));
                else
                    decoded = RxDecoder->toUnicode(dataItem);
                lastReceivedByte = *dataItem.crbegin();
                LogEntry entry;
                entry.sent = false;
                entry.timestamp = item.timestamp;
                entry.raw = dataItem;
                entry.text = decoded;
                appendLogEntry(entry, true);
            }
        }
        const QByteArray dataItem = data.mid(offset);
        if(!dataItem.isEmpty())
        {
            QString decoded;
            if(lastReceivedByte == '\r' && *dataItem.cbegin() == '\n')
                decoded = RxDecoder->toUnicode(dataItem.right(dataItem.size() - 1));
            else
                decoded = RxDecoder->toUnicode(dataItem);
            lastReceivedByte = *dataItem.crbegin();
            LogEntry entry;
            entry.sent = false;
            entry.timestamp = nextTimestamp();
            entry.raw = dataItem;
            entry.text = decoded;
            appendLogEntry(entry, RxTimestampEnabled);
        }
    }

    batchCursor.endEditBlock();
    trimLogDocument(kLogMaxChars);
    ui->logEdit->setUpdatesEnabled(true);

    if(textCursor.position() > logDoc->characterCount())
        textCursor = QTextCursor(logDoc);
    ui->logEdit->setTextCursor(textCursor);
    if(!ui->receivedLatestBox->isChecked())
        RxSlider->setSliderPosition(sliderPos);
    else
        RxSlider->setSliderPosition(RxSlider->maximum());
}

void DataTab::on_data_flowDTRBox_clicked(bool checked)
{
    m_connection->SP_setDataTerminalReady(checked);
    // sync state
    ui->data_flowDTRBox->setCheckState(m_connection->SP_isDataTerminalReady() ? Qt::Checked : Qt::Unchecked);
}

void DataTab::on_data_flowRTSBox_clicked(bool checked)
{
    m_connection->SP_setRequestToSend(checked);
    // sync state
    ui->data_flowRTSBox->setCheckState(m_connection->SP_isRequestToSend() ? Qt::Checked : Qt::Unchecked);
}

void DataTab::on_data_unescapeBox_stateChanged(int arg1)
{
    unescapeSendedData = (arg1 == Qt::Checked);
}

void DataTab::onLogSelectionChanged()
{
    const bool hasSelection = ui->logEdit->textCursor().hasSelection();
    if(hasSelection)
    {
        ui->receivedExportButton->setText(tr("Export Selected"));
        ui->receivedCopyButton->setText(tr("Copy Selected"));
    }
    else
    {
        ui->receivedExportButton->setText(tr("Export"));
        ui->receivedCopyButton->setText(tr("Copy All"));
    }
}

void DataTab::appendCanRow(QTableWidget *table, QHash<quint64, int> &rows, QHash<quint64, qint64> &lastMs, const CanFrame &frame, bool sent)
{
    if(!table)
        return;
    const bool isTx = (table == ui->canTxTable);
    QScopedValueRollback<bool> guard(m_updatingCanTx, true);
    const quint64 key = canRowKey(frame);
    const qint64 now = frame.timestamp ? frame.timestamp : QDateTime::currentMSecsSinceEpoch();
    int row = rows.value(key, -1);
    if(row < 0 || row >= table->rowCount())
    {
        row = table->rowCount();
        table->insertRow(row);
        rows.insert(key, row);
        for(int c = 0; c < table->columnCount(); ++c)
        {
            QTableWidgetItem *cell = new QTableWidgetItem();
            // Editable in the transmit table: CAN-ID, Data, Period, Trigger, Comment.
            if(!isTx || !(c == 0 || c == 3 || c == 4 || c == 6 || c == 7))
                cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);
            table->setItem(row, c, cell);
        }
        table->item(row, 0)->setText(canIdText(frame));
        table->item(row, 1)->setText(canTypeText(frame));
        if(sent && table->columnCount() >= 8)
        {
            table->item(row, 4)->setText(QStringLiteral("0 ms"));
            table->item(row, 4)->setData(Qt::UserRole, 0);
            table->item(row, 6)->setText(tr("Manual"));
            table->item(row, 6)->setData(Qt::UserRole, false);
            table->item(row, 7)->setText(QString());
        }
        if(isTx)
        {
            for(int c : {0, 3, 4, 6, 7})
                if(table->item(row, c))
                    table->item(row, c)->setFlags(table->item(row, c)->flags() | Qt::ItemIsEditable);
            table->item(row, 0)->setData(Qt::UserRole, key);
            if(m_canTxFrames.size() <= row)
                m_canTxFrames.resize(row + 1);
            m_canTxFrames[row] = frame;
            if(m_canTxComments.size() <= row)
                while(m_canTxComments.size() < row + 1) m_canTxComments.append(QString());
        }
    }
    else if(isTx && sent && row < m_canTxFrames.size())
    {
        m_canTxFrames[row] = frame;
    }
    const QString dataText = QString::fromLatin1(frame.data.toHex(' ')).toUpper();
    table->item(row, 0)->setText(canIdText(frame));
    table->item(row, 1)->setText(canTypeText(frame));
    table->item(row, 2)->setText(QString::number(frame.data.size()));
    table->item(row, 3)->setText(dataText);
    table->item(row, 3)->setToolTip(dataText);
    const qint64 delta = lastMs.contains(key) ? qMax<qint64>(0, now - lastMs.value(key)) : 0;
    lastMs.insert(key, now);
    if(!isTx)
        table->item(row, 4)->setText(QString::number(delta) + " ms");
    bool ok = false;
    const int count = table->item(row, 5)->text().toInt(&ok);
    table->item(row, 5)->setText(QString::number(ok ? count + 1 : 1));
}

void DataTab::fillCanTraceRow(int row, const CanFrame &frame, bool sent)
{
    if(!m_canTraceTable)
        return;
    const qint64 ts = frame.timestamp ? frame.timestamp : QDateTime::currentMSecsSinceEpoch();
    const QString timeText = QDateTime::fromMSecsSinceEpoch(ts).toString("HH:mm:ss.zzz");
    const QString dirText = sent ? QStringLiteral("→ Tx") : QStringLiteral("← Rx");
    const QString dataText = QString::fromLatin1(frame.data.toHex(' ')).toUpper();
    QTableWidgetItem *timeItem = new QTableWidgetItem(timeText);
    QTableWidgetItem *dirItem = new QTableWidgetItem(dirText);
    QTableWidgetItem *idItem = new QTableWidgetItem(canIdText(frame));
    QTableWidgetItem *typeItem = new QTableWidgetItem(canTypeText(frame));
    QTableWidgetItem *lenItem = new QTableWidgetItem(QString::number(frame.data.size()));
    QTableWidgetItem *dataItem = new QTableWidgetItem(dataText);
    dataItem->setToolTip(dataText);
    const QColor arrowColor = logArrowColor(sent);
    dirItem->setForeground(arrowColor);
    dirItem->setTextAlignment(Qt::AlignCenter);
    lenItem->setTextAlignment(Qt::AlignCenter);
    m_canTraceTable->setItem(row, 0, timeItem);
    m_canTraceTable->setItem(row, 1, dirItem);
    m_canTraceTable->setItem(row, 2, idItem);
    m_canTraceTable->setItem(row, 3, typeItem);
    m_canTraceTable->setItem(row, 4, lenItem);
    m_canTraceTable->setItem(row, 5, dataItem);
}

void DataTab::flushCanFrames()
{
    if(m_pendingCanFrames.isEmpty())
        return;
    const QVector<PendingCanFrame> pending = m_pendingCanFrames;
    m_pendingCanFrames.clear();

    if(m_canTraceTable)
    {
        const int maxRows = 5000;
        const int first = pending.size() > maxRows ? pending.size() - maxRows : 0;
        const int incoming = pending.size() - first;
        QScrollBar *sb = m_canTraceTable->verticalScrollBar();
        const bool atBottom = (!sb || sb->value() >= sb->maximum() - 2);
        const int excess = qMax(0, m_canTraceTable->rowCount() + incoming - maxRows);
        m_canTraceTable->setUpdatesEnabled(false);
        if(excess > 0)
            m_canTraceTable->model()->removeRows(0, excess);
        const int base = m_canTraceTable->rowCount();
        if(incoming > 0)
        {
            m_canTraceTable->model()->insertRows(base, incoming);
            for(int i = 0; i < incoming; ++i)
                fillCanTraceRow(base + i, pending.at(first + i).frame, pending.at(first + i).sent);
        }
        m_canTraceTable->setUpdatesEnabled(true);
        if(atBottom && m_canTraceTable->isVisible())
            m_canTraceTable->scrollToBottom();
    }

    bool hasRx = false;
    for(const PendingCanFrame &p : pending)
        if(!p.sent)
        {
            hasRx = true;
            break;
        }
    if(hasRx && ui->canRxTable)
    {
        ui->canRxTable->setUpdatesEnabled(false);
        for(const PendingCanFrame &p : pending)
            if(!p.sent)
                appendCanRow(ui->canRxTable, m_canRxRows, m_canRxLastMs, p.frame, false);
        ui->canRxTable->setUpdatesEnabled(true);
    }
}

void DataTab::appendCanFrame(const CanFrame &frame, bool sent)
{
    // High bus load can deliver thousands of frames per second. Updating the
    // table widgets synchronously for every frame froze the UI, so UI work is
    // coalesced and applied in batches by flushCanFrames().
    if(sent)
    {
        // Transmit rows are edited/added interactively; keep them immediate so
        // the context menu and table edits stay synchronous.
        appendCanRow(ui->canTxTable, m_canTxRows, m_canTxLastMs, frame, true);
    }
    PendingCanFrame pending;
    pending.frame = frame;
    pending.sent = sent;
    m_pendingCanFrames.append(pending);
    if(m_pendingCanFrames.size() >= 20000)
        flushCanFrames(); // bound memory under extreme bursts
    else if(m_canFlushTimer && !m_canFlushTimer->isActive())
        m_canFlushTimer->start();
}

void DataTab::clearCanLog()
{
    // Clears the receive log and trace history while keeping the user's
    // configured transmit frames (and any cyclic sends) intact.
    m_pendingCanFrames.clear();
    if(m_canFlushTimer)
        m_canFlushTimer->stop();
    if(ui->canRxTable)
        ui->canRxTable->setRowCount(0);
    m_canRxRows.clear();
    m_canRxLastMs.clear();
    if(m_canTraceTable)
        m_canTraceTable->setRowCount(0);
    m_canTxLastMs.clear();
    if(ui->canTxTable)
    {
        QScopedValueRollback<bool> guard(m_updatingCanTx, true);
        for(int row = 0; row < ui->canTxTable->rowCount(); ++row)
        {
            if(QTableWidgetItem *countItem = ui->canTxTable->item(row, 5))
                countItem->setText(QStringLiteral("0"));
        }
    }
}

void DataTab::clearCanTables()
{
    m_pendingCanFrames.clear();
    if(m_canFlushTimer)
        m_canFlushTimer->stop();
    if(ui->canRxTable)
        ui->canRxTable->setRowCount(0);
    {
        QScopedValueRollback<bool> guard(m_updatingCanTx, true);
        if(ui->canTxTable)
            ui->canTxTable->setRowCount(0);
    }
    m_canRxRows.clear();
    m_canTxRows.clear();
    m_canRxLastMs.clear();
    m_canTxLastMs.clear();
    m_canTxFrames.clear();
    m_canTxComments.clear();
    m_canTxNextDue.clear();
    if(m_canTraceTable)
        m_canTraceTable->setRowCount(0);
    if(m_canTxTimer)
        m_canTxTimer->stop();
}

void DataTab::rebuildCanTxRows()
{
    m_canTxRows.clear();
    for(int r = 0; r < ui->canTxTable->rowCount(); ++r)
    {
        if(QTableWidgetItem *it = ui->canTxTable->item(r, 0))
            m_canTxRows.insert(it->data(Qt::UserRole).toULongLong(), r);
    }
}

void DataTab::updateCanTxRow(int row)
{
    if(row < 0 || row >= ui->canTxTable->rowCount() || row >= m_canTxFrames.size())
        return;
    QScopedValueRollback<bool> guard(m_updatingCanTx, true);
    const CanFrame &f = m_canTxFrames.at(row);
    auto setText = [&](int col, const QString &text)
    {
        if(QTableWidgetItem *it = ui->canTxTable->item(row, col))
            it->setText(text);
    };
    const QString dataText = QString::fromLatin1(f.data.toHex(' ')).toUpper();
    setText(0, canIdText(f));
    setText(1, canTypeText(f));
    setText(2, QString::number(f.data.size()));
    setText(3, dataText);
    setText(7, row < m_canTxComments.size() ? m_canTxComments.at(row) : QString());
    if(QTableWidgetItem *it = ui->canTxTable->item(row, 0))
        it->setData(Qt::UserRole, canRowKey(f));
    if(QTableWidgetItem *it = ui->canTxTable->item(row, 3))
        it->setToolTip(dataText);
    rebuildCanTxRows();
}

void DataTab::sendCanTxRow(int row)
{
    if(row < 0 || row >= m_canTxFrames.size())
        return;
    CanFrame frame = m_canTxFrames.at(row);
    frame.timestamp = 0;
    emit canFrameSendRequest(frame);
}

void DataTab::deleteCanTxRow(int row)
{
    if(row < 0 || row >= ui->canTxTable->rowCount())
        return;
    if(row < m_canTxFrames.size())
        m_canTxNextDue.remove(canRowKey(m_canTxFrames.at(row)));
    {
        QScopedValueRollback<bool> guard(m_updatingCanTx, true);
        ui->canTxTable->removeRow(row);
    }
    if(row < m_canTxFrames.size())
        m_canTxFrames.remove(row);
    if(row < m_canTxComments.size())
        m_canTxComments.removeAt(row);
    rebuildCanTxRows();
    updateCanTxTimerState();
}

void DataTab::onCanTxItemChanged(QTableWidgetItem *item)
{
    if(m_updatingCanTx || !item || item->tableWidget() != ui->canTxTable)
        return;
    const int row = item->row();
    const int col = item->column();
    if(row < 0 || row >= m_canTxFrames.size())
        return;
    QScopedValueRollback<bool> guard(m_updatingCanTx, true);
    CanFrame &frame = m_canTxFrames[row];
    if(col == 0)
    {
        const quint64 oldKey = canRowKey(frame);
        QString t = item->text().trimmed();
        if(t.endsWith('h', Qt::CaseInsensitive))
            t.chop(1);
        if(t.startsWith("0x", Qt::CaseInsensitive))
            t = t.mid(2);
        bool ok = false;
        const uint id = t.toUInt(&ok, 16);
        if(!ok || id > 0x1FFFFFFF)
        {
            item->setText(canIdText(frame));
            return;
        }
        frame.id = id;
        if(id > 0x7FF)
            frame.extended = true;
        if(oldKey != canRowKey(frame))
        {
            m_canTxNextDue.remove(oldKey);
            m_canTxNextDue.remove(canRowKey(frame));
        }
        item->setText(canIdText(frame));
        item->setData(Qt::UserRole, canRowKey(frame));
        if(QTableWidgetItem *typeItem = ui->canTxTable->item(row, 1))
            typeItem->setText(canTypeText(frame));
        rebuildCanTxRows();
    }
    else if(col == 3)
    {
        QByteArray data;
        if(!parseHexBytes(item->text(), &data) || data.size() > (frame.fd ? 64 : 8))
        {
            item->setText(QString::fromLatin1(frame.data.toHex(' ')).toUpper());
            return;
        }
        frame.data = data;
        const QString dataText = QString::fromLatin1(data.toHex(' ')).toUpper();
        item->setText(dataText);
        item->setToolTip(dataText);
        if(QTableWidgetItem *lenItem = ui->canTxTable->item(row, 2))
            lenItem->setText(QString::number(data.size()));
    }
    else if(col == 4)
    {
        // Period in milliseconds: 0 (or empty) means manual trigger.
        QString t = item->text().trimmed().toLower();
        t.remove(QStringLiteral("ms"));
        t = t.trimmed();
        bool ok = false;
        const int period = t.isEmpty() ? 0 : t.toInt(&ok);
        if(!t.isEmpty() && (!ok || period < 0))
        {
            item->setText(QString::number(canTxPeriodMs(row)) + " ms");
            return;
        }
        const bool cyclic = period > 0;
        item->setData(Qt::UserRole, cyclic ? period : 0);
        item->setText(QString::number(cyclic ? period : 0) + " ms");
        if(QTableWidgetItem *triggerItem = ui->canTxTable->item(row, 6))
        {
            triggerItem->setData(Qt::UserRole, cyclic);
            triggerItem->setText(cyclic ? tr("Cyclic") : tr("Manual"));
        }
        if(row < m_canTxFrames.size())
            m_canTxNextDue.remove(canRowKey(m_canTxFrames.at(row)));
        updateCanTxTimerState();
    }
    else if(col == 6)
    {
        const QString t = item->text().trimmed();
        const bool cyclic = (t.compare(tr("Cyclic"), Qt::CaseInsensitive) == 0
                             || t.compare(QStringLiteral("Cyclic"), Qt::CaseInsensitive) == 0);
        const bool manual = (t.compare(tr("Manual"), Qt::CaseInsensitive) == 0
                             || t.compare(QStringLiteral("Manual"), Qt::CaseInsensitive) == 0);
        if(!cyclic && !manual)
        {
            item->setText(canTxIsCyclic(row) ? tr("Cyclic") : tr("Manual"));
            return;
        }
        applyCanTxTrigger(row, cyclic);
    }
    else if(col == 7)
    {
        if(m_canTxComments.size() <= row)
            while(m_canTxComments.size() < row + 1) m_canTxComments.append(QString());
        m_canTxComments[row] = item->text();
    }
}

int DataTab::canTxPeriodMs(int row) const
{
    if(!ui->canTxTable || row < 0 || row >= ui->canTxTable->rowCount())
        return 0;
    QTableWidgetItem *it = ui->canTxTable->item(row, 4);
    return it ? it->data(Qt::UserRole).toInt() : 0;
}

bool DataTab::canTxIsCyclic(int row) const
{
    if(!ui->canTxTable || row < 0 || row >= ui->canTxTable->rowCount())
        return false;
    QTableWidgetItem *it = ui->canTxTable->item(row, 6);
    return it && it->data(Qt::UserRole).toBool();
}

void DataTab::applyCanTxTrigger(int row, bool cyclic)
{
    if(!ui->canTxTable || row < 0 || row >= ui->canTxTable->rowCount())
        return;
    QScopedValueRollback<bool> guard(m_updatingCanTx, true);
    QTableWidgetItem *periodItem = ui->canTxTable->item(row, 4);
    QTableWidgetItem *triggerItem = ui->canTxTable->item(row, 6);
    if(!periodItem || !triggerItem)
        return;
    int period = periodItem->data(Qt::UserRole).toInt();
    if(cyclic && period <= 0)
        period = 100; // default cycle time when switching to Cyclic
    if(!cyclic)
        period = 0;
    periodItem->setData(Qt::UserRole, period);
    periodItem->setText(QString::number(period) + " ms");
    triggerItem->setData(Qt::UserRole, cyclic);
    triggerItem->setText(cyclic ? tr("Cyclic") : tr("Manual"));
    if(row < m_canTxFrames.size())
        m_canTxNextDue.remove(canRowKey(m_canTxFrames.at(row)));
    updateCanTxTimerState();
}

void DataTab::updateCanTxTimerState()
{
    if(!m_canTxTimer || !ui->canTxTable)
        return;
    bool any = false;
    for(int row = 0; row < ui->canTxTable->rowCount(); ++row)
    {
        if(canTxIsCyclic(row) && canTxPeriodMs(row) > 0)
        {
            any = true;
            break;
        }
    }
    if(any && !m_canTxTimer->isActive())
        m_canTxTimer->start();
    if(!any)
    {
        m_canTxTimer->stop();
        m_canTxNextDue.clear();
    }
}

void DataTab::onCanTxTimer()
{
    if(!ui->canTxTable)
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool any = false;
    for(int row = 0; row < ui->canTxTable->rowCount() && row < m_canTxFrames.size(); ++row)
    {
        if(!canTxIsCyclic(row))
            continue;
        const int period = canTxPeriodMs(row);
        if(period <= 0)
            continue;
        any = true;
        const quint64 key = canRowKey(m_canTxFrames.at(row));
        const qint64 due = m_canTxNextDue.value(key, 0);
        if(due == 0 || now >= due)
        {
            CanFrame frame = m_canTxFrames.at(row);
            frame.timestamp = 0;
            emit canFrameSendRequest(frame);
            m_canTxNextDue[key] = now + period;
        }
    }
    if(!any)
        m_canTxTimer->stop();
}

bool DataTab::editCanFrameDialog(CanFrame *frame, QString *comment, bool addMode)
{
    if(!frame)
        return false;
    QDialog dlg(this);
    dlg.setWindowTitle(addMode ? tr("Add CAN Frame") : tr("Edit CAN Frame"));
    QFormLayout form(&dlg);
    QLineEdit idEdit(canIdText(*frame), &dlg);
    QLineEdit dataEdit(QString::fromLatin1(frame->data.toHex(' ')).toUpper(), &dlg);
    dataEdit.setPlaceholderText("11 22 33 44 55 66 77 88");
    QLineEdit commentEdit(comment ? *comment : QString(), &dlg);
    QCheckBox fdBox(tr("CAN FD"), &dlg);
    fdBox.setChecked(frame->fd);
    QCheckBox extBox(tr("Extended Frame"), &dlg);
    extBox.setChecked(frame->extended);
    form.addRow(tr("CAN-ID (hex):"), &idEdit);
    form.addRow(tr("Data (hex):"), &dataEdit);
    form.addRow(QString(), &fdBox);
    form.addRow(QString(), &extBox);
    form.addRow(tr("Comment:"), &commentEdit);
    QDialogButtonBox bb(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form.addRow(&bb);
    connect(&bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(&bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    while(dlg.exec() == QDialog::Accepted)
    {
        QString idText = idEdit.text().trimmed();
        if(idText.endsWith('h', Qt::CaseInsensitive))
            idText.chop(1);
        if(idText.startsWith("0x", Qt::CaseInsensitive))
            idText = idText.mid(2);
        bool ok = false;
        const uint id = idText.toUInt(&ok, 16);
        if(!ok || id > 0x1FFFFFFF)
        {
            QMessageBox::warning(&dlg, dlg.windowTitle(), tr("Invalid CAN-ID."));
            continue;
        }
        QByteArray data;
        if(!parseHexBytes(dataEdit.text(), &data))
        {
            QMessageBox::warning(&dlg, dlg.windowTitle(), tr("Invalid data hex."));
            continue;
        }
        const int maxLen = fdBox.isChecked() ? 64 : 8;
        if(data.size() > maxLen)
        {
            QMessageBox::warning(&dlg, dlg.windowTitle(), tr("Data length cannot exceed %1 bytes.").arg(maxLen));
            continue;
        }
        frame->id = id;
        frame->extended = extBox.isChecked() || id > 0x7FF;
        frame->fd = fdBox.isChecked();
        frame->data = data;
        if(comment)
            *comment = commentEdit.text();
        return true;
    }
    return false;
}

void DataTab::onCanTxContextMenu(const QPoint &pos)
{
    if(!ui->canTxTable)
        return;
    const int row = ui->canTxTable->indexAt(pos).row();
    QMenu menu(this);
    QAction *addAction = menu.addAction(tr("Add Frame..."));
    QAction *editAction = nullptr;
    QAction *sendAction = nullptr;
    QAction *deleteAction = nullptr;
    if(row >= 0)
    {
        menu.addSeparator();
        editAction = menu.addAction(tr("Edit Frame..."));
        sendAction = menu.addAction(tr("Send This Frame"));
        deleteAction = menu.addAction(tr("Delete Frame"));
    }
    QAction *chosen = menu.exec(ui->canTxTable->viewport()->mapToGlobal(pos));
    if(chosen == addAction)
    {
        CanFrame frame;
        frame.id = 0x100;
        QString comment;
        if(!editCanFrameDialog(&frame, &comment, true))
            return;
        frame.timestamp = QDateTime::currentMSecsSinceEpoch();
        appendCanFrame(frame, true);
        const int newRow = m_canTxFrames.size() - 1;
        if(newRow >= 0)
        {
            if(m_canTxComments.size() <= newRow)
                while(m_canTxComments.size() < newRow + 1) m_canTxComments.append(QString());
            m_canTxComments[newRow] = comment;
            QScopedValueRollback<bool> guard(m_updatingCanTx, true);
            if(QTableWidgetItem *it = ui->canTxTable->item(newRow, 7))
                it->setText(comment);
        }
        emit canFrameSendRequest(frame);
    }
    else if(chosen == editAction && row >= 0 && row < m_canTxFrames.size())
    {
        CanFrame frame = m_canTxFrames.at(row);
        QString comment = row < m_canTxComments.size() ? m_canTxComments.at(row) : QString();
        if(!editCanFrameDialog(&frame, &comment, false))
            return;
        frame.timestamp = 0;
        m_canTxNextDue.remove(canRowKey(m_canTxFrames.at(row)));
        m_canTxNextDue.remove(canRowKey(frame));
        m_canTxFrames[row] = frame;
        if(m_canTxComments.size() <= row)
            while(m_canTxComments.size() < row + 1) m_canTxComments.append(QString());
        m_canTxComments[row] = comment;
        updateCanTxRow(row);
        updateCanTxTimerState();
        emit canFrameSendRequest(frame);
    }
    else if(chosen == sendAction && row >= 0)
    {
        sendCanTxRow(row);
    }
    else if(chosen == deleteAction && row >= 0)
    {
        deleteCanTxRow(row);
    }
}

void DataTab::on_sendedEnableBox_stateChanged(int arg1)
{
    emit setTxDataRecording(arg1 == Qt::Checked);
}

void DataTab::showUpTabHelper(int tabID)
{
    emit showUpTab(tabID);
}

inline QString DataTab::stringWithTimestamp(const QString& str, qint64 timestamp) const
{
    return ('[' + QDateTime::fromMSecsSinceEpoch(timestamp).toString(Qt::ISODateWithMs) + "] " + str);
}

void DataTab::onRecordDataChanged(bool enabled)
{
    if(enabled)
    {
        connect(ui->sendEdit, &QLineEdit::editingFinished, this, &DataTab::recordDataToBeSent);
        recordDataToBeSent();
    }
    else
    {
        disconnect(ui->sendEdit, &QLineEdit::editingFinished, this, &DataTab::recordDataToBeSent);
        settings->beginGroup("SerialTest_Data");
        settings->remove("Data");
        settings->endGroup();
    }
}

void DataTab::onClearBehaviorChanged(bool clearBoth)
{
    acceptClearSignal = clearBoth;
}

void DataTab::onRxClearSignalReceived()
{
    if(acceptClearSignal)
    {
        on_receivedClearButton_clicked();
    }
}

void DataTab::recordDataToBeSent()
{
    settings->beginGroup("SerialTest_Data");
    settings->setValue("Data", ui->sendEdit->text());
    settings->endGroup();
}



