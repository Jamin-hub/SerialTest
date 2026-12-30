#include "protocoltab.h"
#include "ui_protocoltab.h"
#include "protocol.h"

#include <QDateTime>
#include <QFileDialog>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QMessageBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QShowEvent>
#include <QTimer>
#include <QInputDialog>
#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QRegularExpression>
#include <QSet>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <algorithm>

namespace
{
// Editors for the value column must stay inside the cell: the global Miuix
// QLineEdit style (padding, radius, min-height) would otherwise draw a large
// floating input box over neighbouring cells.
class InCellDelegate : public QStyledItemDelegate
{
public:
    explicit InCellDelegate(QObject *parent = nullptr) : QStyledItemDelegate(parent) {}

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        QLineEdit *edit = new QLineEdit(parent);
        edit->setFrame(false);
        edit->setContentsMargins(0, 0, 0, 0);
        edit->setStyleSheet(QStringLiteral(
            "QLineEdit, QLineEdit:hover, QLineEdit:focus {"
            " background: transparent; border: none; border-radius: 0;"
            " padding: 0 3px; min-height: 0; }"));
        return edit;
    }

    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        editor->setGeometry(option.rect);
    }
};

QString hexBytesText(const QByteArray &bytes)
{
    return bytes.isEmpty() ? QString() : QString::fromLatin1(bytes.toHex(' ')).toUpper().trimmed();
}

bool parseHexFieldText(const QString &text, QByteArray *out, QString *error)
{
    QString s = text.trimmed();
    if(s.compare(QStringLiteral("none"), Qt::CaseInsensitive) == 0 || s.isEmpty())
    {
        if(out) out->clear();
        return true;
    }
    s.remove(QRegularExpression(QStringLiteral("\\s+")));
    s.remove(QStringLiteral("0x"), Qt::CaseInsensitive);
    if(s.size() % 2 != 0 || !QRegularExpression(QStringLiteral("^[0-9A-Fa-f]*$")).match(s).hasMatch())
    {
        if(error) *error = QObject::tr("Enter valid HEX bytes (for example AA 55), or None to clear.");
        return false;
    }
    if(out) *out = QByteArray::fromHex(s.toLatin1());
    return true;
}

bool parseBoolToken(const QString &value, bool *out)
{
    const QString v = value.trimmed().toLower();
    if(v == QLatin1String("1") || v == QLatin1String("true") || v == QLatin1String("yes") || v == QLatin1String("on"))
    {
        *out = true;
        return true;
    }
    if(v == QLatin1String("0") || v == QLatin1String("false") || v == QLatin1String("no") || v == QLatin1String("off"))
    {
        *out = false;
        return true;
    }
    return false;
}

QString fixedDisplayValue(const ProtocolRule &rule, const QString &key)
{
    if(key == QLatin1String("header"))
        return rule.header.isEmpty() ? QStringLiteral("None") : hexBytesText(rule.header);
    if(key == QLatin1String("tail"))
        return rule.footer.isEmpty() ? QStringLiteral("None") : hexBytesText(rule.footer);
    if(key == QLatin1String("can"))
    {
        const QString type = rule.matchCanType ? (rule.canExtended ? QStringLiteral("ext") : QStringLiteral("std"))
                                               : QStringLiteral("any");
        return QStringLiteral("0x%1 / 0x%2 / %3")
                .arg(QString::number(rule.canId, 16).toUpper(),
                     QString::number(rule.canIdMask, 16).toUpper(), type);
    }
    if(key == QLatin1String("length"))
    {
        return QStringLiteral("offset=%1, size=%2, endian=%3, header=%4, checksum=%5, extra=%6")
                .arg(rule.lengthOffset).arg(rule.lengthSize).arg(rule.lengthEndian)
                .arg(rule.lengthIncludesHeader ? 1 : 0).arg(rule.lengthIncludesChecksum ? 1 : 0)
                .arg(rule.lengthExtra);
    }
    if(key == QLatin1String("checksum"))
    {
        if(rule.checksum == ChecksumType::None)
            return QStringLiteral("none");
        return QStringLiteral("%1, %2, start=%3, end=%4, offset=%5")
                .arg(ProtocolEngine::checksumToString(rule.checksum), rule.checksumEndian)
                .arg(rule.checksumStart).arg(rule.checksumEnd).arg(rule.checksumOffset);
    }
    return QString();
}

bool applyFixedEdit(QJsonObject *ruleObj, const QString &ruleType, const QString &key,
                    const QString &text, QString *error)
{
    if(!ruleObj)
        return false;
    if(key == QLatin1String("header") || key == QLatin1String("tail"))
    {
        QByteArray bytes;
        if(!parseHexFieldText(text, &bytes, error))
            return false;
        QJsonObject framing = ruleObj->value(QStringLiteral("framing")).toObject();
        const QString prop = key == QLatin1String("header") ? QStringLiteral("header") : QStringLiteral("footer");
        if(bytes.isEmpty())
            framing.remove(prop);
        else
            framing[prop] = QString::fromLatin1(bytes.toHex().toUpper());
        if(framing.isEmpty())
            ruleObj->remove(QStringLiteral("framing"));
        else
            (*ruleObj)[QStringLiteral("framing")] = framing;
        return true;
    }
    if(key == QLatin1String("can"))
    {
        const QStringList parts = text.split(QRegularExpression(QStringLiteral("[/,;]")), Qt::SkipEmptyParts);
        if(parts.isEmpty())
        {
            if(error) *error = QObject::tr("Enter: ID / Mask / Type (any, std, ext).");
            return false;
        }
        auto parseId = [](const QString &raw, quint32 *value) -> bool
        {
            QString s = raw.trimmed();
            bool ok = false;
            const quint32 v = s.toUInt(&ok, 0);
            if(!ok)
                return false;
            *value = v;
            return true;
        };
        quint32 id = 0;
        if(!parseId(parts.at(0), &id) || id > 0x1FFFFFFF)
        {
            if(error) *error = QObject::tr("Invalid CAN ID. Enter a value such as 0x123.");
            return false;
        }
        quint32 mask = 0x1FFFFFFF;
        bool matchType = ruleObj->value(QStringLiteral("matchCanType")).toBool(false);
        bool extended = ruleObj->value(QStringLiteral("extended")).toBool(false);
        if(parts.size() >= 2 && !parseId(parts.at(1), &mask))
        {
            if(error) *error = QObject::tr("Invalid CAN mask. Enter a value such as 0x7FF.");
            return false;
        }
        if(parts.size() >= 3)
        {
            const QString t = parts.at(2).trimmed().toLower();
            if(t == QLatin1String("any") || t == QStringLiteral("任意") || t == QStringLiteral("任意帧"))
                matchType = false;
            else if(t == QLatin1String("std") || t == QLatin1String("standard")
                    || t == QStringLiteral("标准") || t == QStringLiteral("标准帧"))
            {
                matchType = true;
                extended = false;
            }
            else if(t == QLatin1String("ext") || t == QLatin1String("extended")
                    || t == QStringLiteral("扩展") || t == QStringLiteral("扩展帧"))
            {
                matchType = true;
                extended = true;
            }
            else
            {
                if(error) *error = QObject::tr("CAN frame type must be any, std or ext.");
                return false;
            }
        }
        (*ruleObj)[QStringLiteral("canId")] = QStringLiteral("0x") + QString::number(id, 16);
        (*ruleObj)[QStringLiteral("canIdMask")] = QStringLiteral("0x") + QString::number(mask, 16);
        (*ruleObj)[QStringLiteral("matchCanType")] = matchType;
        (*ruleObj)[QStringLiteral("extended")] = extended;
        return true;
    }
    if(key == QLatin1String("length"))
    {
        QJsonObject framing = ruleObj->value(QStringLiteral("framing")).toObject();
        QJsonObject len = framing.value(QStringLiteral("length")).toObject();
        int offset = len.value(QStringLiteral("offset")).toInt(2);
        int size = len.value(QStringLiteral("size")).toInt(1);
        QString endian = len.value(QStringLiteral("endian")).toString(QStringLiteral("big"));
        bool incHeader = len.value(QStringLiteral("includesHeader")).toBool(false);
        bool incChecksum = len.value(QStringLiteral("includesChecksum")).toBool(true);
        int extra = len.value(QStringLiteral("extra")).toInt(0);
        const QStringList parts = text.split(QLatin1Char(','), Qt::SkipEmptyParts);
        if(parts.isEmpty())
        {
            if(error) *error = QObject::tr("Enter length settings, for example: offset=2, size=1, endian=big, header=0, checksum=1, extra=0");
            return false;
        }
        for(const QString &rawPart : parts)
        {
            const QString part = rawPart.trimmed();
            if(part.compare(QStringLiteral("big"), Qt::CaseInsensitive) == 0
               || part.compare(QStringLiteral("little"), Qt::CaseInsensitive) == 0)
            {
                endian = part.toLower();
                continue;
            }
            const int eq = part.indexOf(QLatin1Char('='));
            if(eq <= 0)
            {
                if(error) *error = QObject::tr("Length setting \"%1\" must use key=value form.").arg(part);
                return false;
            }
            const QString k = part.left(eq).trimmed().toLower();
            const QString v = part.mid(eq + 1).trimmed();
            bool ok = false;
            if(k == QLatin1String("offset") || k == QLatin1String("lengthoffset"))
            {
                offset = v.toInt(&ok);
                if(!ok || offset < 0 || offset > 65535) { if(error) *error = QObject::tr("Invalid length offset."); return false; }
            }
            else if(k == QLatin1String("size") || k == QLatin1String("lengthsize"))
            {
                size = v.toInt(&ok);
                if(!ok || (size != 1 && size != 2)) { if(error) *error = QObject::tr("Length size must be 1 or 2."); return false; }
            }
            else if(k == QLatin1String("endian"))
            {
                if(v.compare(QStringLiteral("big"), Qt::CaseInsensitive) != 0
                   && v.compare(QStringLiteral("little"), Qt::CaseInsensitive) != 0)
                { if(error) *error = QObject::tr("Endian must be big or little."); return false; }
                endian = v.toLower();
            }
            else if(k == QLatin1String("header") || k == QLatin1String("includesheader"))
            {
                if(!parseBoolToken(v, &incHeader)) { if(error) *error = QObject::tr("Use 0/1 for includes header."); return false; }
            }
            else if(k == QLatin1String("checksum") || k == QLatin1String("includeschecksum"))
            {
                if(!parseBoolToken(v, &incChecksum)) { if(error) *error = QObject::tr("Use 0/1 for includes checksum."); return false; }
            }
            else if(k == QLatin1String("extra"))
            {
                extra = v.toInt(&ok);
                if(!ok || extra < -1000 || extra > 1000) { if(error) *error = QObject::tr("Invalid length extra value."); return false; }
            }
            else
            {
                if(error) *error = QObject::tr("Unknown length setting: %1").arg(k);
                return false;
            }
        }
        len[QStringLiteral("enabled")] = true;
        len[QStringLiteral("offset")] = offset;
        len[QStringLiteral("size")] = size;
        len[QStringLiteral("endian")] = endian;
        len[QStringLiteral("includesHeader")] = incHeader;
        len[QStringLiteral("includesChecksum")] = incChecksum;
        len[QStringLiteral("extra")] = extra;
        framing[QStringLiteral("length")] = len;
        (*ruleObj)[QStringLiteral("framing")] = framing;
        return true;
    }
    if(key == QLatin1String("checksum"))
    {
        const QStringList parts = text.split(QLatin1Char(','), Qt::SkipEmptyParts);
        if(parts.isEmpty())
        {
            if(error) *error = QObject::tr("Enter none, or a checksum type such as crc16-modbus, little.");
            return false;
        }
        const QString typeText = parts.at(0).trimmed();
        const QString typeLower = typeText.toLower();
        const ChecksumType cs = ProtocolEngine::checksumFromString(typeText);
        if(typeLower == QLatin1String("none") || typeLower.isEmpty())
        {
            ruleObj->remove(QStringLiteral("checksum"));
            return true;
        }
        if(cs == ChecksumType::None)
        {
            if(error) *error = QObject::tr("Unknown checksum type: %1").arg(typeText);
            return false;
        }
        const QJsonObject oldChk = ruleObj->value(QStringLiteral("checksum")).toObject();
        QString endian = oldChk.value(QStringLiteral("endian")).toString(QStringLiteral("little"));
        int start = oldChk.value(QStringLiteral("start")).toInt(0);
        int end = oldChk.value(QStringLiteral("end")).toInt(-1);
        int offset = oldChk.value(QStringLiteral("offset")).toInt(-1);
        for(int i = 1; i < parts.size(); ++i)
        {
            const QString part = parts.at(i).trimmed();
            if(part.compare(QStringLiteral("big"), Qt::CaseInsensitive) == 0
               || part.compare(QStringLiteral("little"), Qt::CaseInsensitive) == 0)
            {
                endian = part.toLower();
                continue;
            }
            const int eq = part.indexOf(QLatin1Char('='));
            if(eq <= 0)
            {
                if(error) *error = QObject::tr("Checksum setting \"%1\" must use key=value form.").arg(part);
                return false;
            }
            const QString k = part.left(eq).trimmed().toLower();
            const QString v = part.mid(eq + 1).trimmed();
            bool ok = false;
            if(k == QLatin1String("endian"))
            {
                if(v.compare(QStringLiteral("big"), Qt::CaseInsensitive) != 0
                   && v.compare(QStringLiteral("little"), Qt::CaseInsensitive) != 0)
                { if(error) *error = QObject::tr("Endian must be big or little."); return false; }
                endian = v.toLower();
            }
            else if(k == QLatin1String("start")) { start = v.toInt(&ok); if(!ok || start < 0) { if(error) *error = QObject::tr("Invalid checksum start byte."); return false; } }
            else if(k == QLatin1String("end")) { end = v.toInt(&ok); if(!ok || end < -1) { if(error) *error = QObject::tr("Invalid checksum end byte."); return false; } }
            else if(k == QLatin1String("offset")) { offset = v.toInt(&ok); if(!ok || offset < -1) { if(error) *error = QObject::tr("Invalid checksum offset."); return false; } }
            else { if(error) *error = QObject::tr("Unknown checksum setting: %1").arg(k); return false; }
        }
        if(end >= 0 && end < start)
        {
            if(error) *error = QObject::tr("The checksum range must run from a lower byte to a higher byte.");
            return false;
        }
        QJsonObject chk;
        chk[QStringLiteral("type")] = ProtocolEngine::checksumToString(cs);
        chk[QStringLiteral("endian")] = endian;
        if(offset >= 0) chk[QStringLiteral("offset")] = offset;
        if(start != 0) chk[QStringLiteral("start")] = start;
        if(end >= 0) chk[QStringLiteral("end")] = end;
        (*ruleObj)[QStringLiteral("checksum")] = chk;
        return true;
    }
    Q_UNUSED(ruleType)
    if(error) *error = QObject::tr("This fixed field cannot be edited.");
    return false;
}
} // namespace

ProtocolTab::ProtocolTab(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ProtocolTab)
{
    ui->setupUi(this);
    ui->protoMainLayout->setStretch(0, 0);
    ui->protoMainLayout->setStretch(1, 1);
    ui->protoSplitter->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    ui->proto_fieldTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->proto_logTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    ui->proto_logTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    ui->proto_logTable->verticalHeader()->setVisible(false);
    ui->proto_logTable->verticalHeader()->setDefaultSectionSize(28);
    ui->proto_fieldTable->verticalHeader()->setVisible(false);
    ui->proto_fieldTable->verticalHeader()->setDefaultSectionSize(28);
    ui->proto_fieldTable->setEditTriggers(QAbstractItemView::DoubleClicked
                                         | QAbstractItemView::EditKeyPressed
                                         | QAbstractItemView::AnyKeyPressed);
    ui->proto_fieldTable->setItemDelegateForColumn(1, new InCellDelegate(ui->proto_fieldTable));
    connect(ui->proto_fieldTable, &QTableWidget::itemChanged, this, &ProtocolTab::onFieldItemChanged);
    ui->protoSplitter->setSizes({320, 580});
    // Batch table updates so high-rate CAN traffic cannot flood the UI event loop.
    m_logTimer = new QTimer(this);
    m_logTimer->setSingleShot(true);
    m_logTimer->setInterval(120);
    connect(m_logTimer, &QTimer::timeout, this, &ProtocolTab::flushLog);

    m_statusTimer = new QTimer(this);
    m_statusTimer->setSingleShot(true);
    m_statusTimer->setInterval(150);
    connect(m_statusTimer, &QTimer::timeout, this, &ProtocolTab::updateParseStatus);
    updateParseStatus();
}

ProtocolTab::~ProtocolTab()
{
    delete ui;
}

QJsonObject ProtocolTab::exampleConfig()
{
    const QString json = QStringLiteral(R"({
  "name": "SerialTest Example Protocol",
  "enabled": true,
  "rules": [
    {
      "name": "JsonTelemetry",
      "type": "line",
      "direction": "rx",
      "delimiter": "\\n",
      "format": "json",
      "fields": [
        {"name": "temperature", "key": "t", "type": "double"},
        {"name": "voltage", "key": "v", "type": "double"}
      ]
    },
    {
      "name": "CsvLine",
      "type": "line",
      "direction": "rx",
      "delimiter": "\\n",
      "format": "csv",
      "separator": ",",
      "fields": [
        {"name": "ch0", "type": "double"},
        {"name": "ch1", "type": "double"},
        {"name": "ch2", "type": "double"}
      ]
    },
    {
      "name": "ModbusHoldingRead",
      "type": "modbus",
      "direction": "both",
      "slave": 1,
      "function": 3,
      "fields": [
        {"name": "address", "type": "uint16", "offset": 0, "endian": "big"},
        {"name": "count", "type": "uint16", "offset": 2, "endian": "big"}
      ]
    },
    {
      "name": "CanTelemetry",
      "type": "can",
      "direction": "rx",
      "canId": "0x123",
      "canIdMask": "0x7FF",
      "matchCanType": false,
      "fields": [
        {"name": "word0", "type": "uint16", "offset": 0, "endian": "little"},
        {"name": "word1", "type": "uint16", "offset": 2, "endian": "little"},
        {"name": "word2", "type": "uint16", "offset": 4, "endian": "little"},
        {"name": "word3", "type": "uint16", "offset": 6, "endian": "little"}
      ]
    },
    {
      "name": "JustFloat",
      "type": "justfloat",
      "direction": "rx",
      "tail": "0000807F",
      "fields": [
        {"name": "ch0", "type": "float"},
        {"name": "ch1", "type": "float"},
        {"name": "ch2", "type": "float"},
        {"name": "ch3", "type": "float"}
      ]
    }
  ]
})");
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &err);
    return (err.error == QJsonParseError::NoError) ? doc.object() : QJsonObject();
}

void ProtocolTab::setProtocolEngine(ProtocolEngine *engine)
{
    m_engine = engine;
    if(m_engine)
        connect(m_engine, &ProtocolEngine::configChanged, this, &ProtocolTab::onProtocolChanged);
    onProtocolChanged();
}

void ProtocolTab::onProtocolChanged()
{
    if(!m_engine)
        return;
    ui->proto_enableBox->blockSignals(true);
    ui->proto_enableBox->setChecked(m_engine->isEnabled());
    ui->proto_enableBox->blockSignals(false);
    ui->proto_statusLabel->setText(tr("%1 rule(s) loaded").arg(m_engine->rules().size()));
    refreshRuleList();
    refreshFieldTable();
    reparseReceivedData();
}

void ProtocolTab::setReceiveBuffer(QByteArray *buffer)
{
    m_rxBuffer = buffer;
}

void ProtocolTab::refreshFromReceivedData()
{
    reparseReceivedData();
}

void ProtocolTab::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reparseReceivedData();
}

void ProtocolTab::onRawDataReceived(const QByteArray &data)
{
    if(data.isEmpty())
        return;
    m_bytesSinceReset += data.size();
    m_previewBuf.append(data);
    if(m_previewBuf.size() > 32)
        m_previewBuf = m_previewBuf.right(32);
    if(m_statusTimer && !m_statusTimer->isActive())
        m_statusTimer->start();
}

void ProtocolTab::onReceiveBufferCleared()
{
    m_bytesSinceReset = 0;
    m_framesSinceReset = 0;
    m_previewBuf.clear();
    m_canRawHistory.clear();
    m_canFramesSinceReset = 0;
    m_hasLastCanFrame = false;
    if(m_statusTimer)
        m_statusTimer->stop();
    updateParseStatus();
}

QString ProtocolTab::describeRules() const
{
    return m_engine ? describeRuleList(m_engine->rules()) : QString();
}

QString ProtocolTab::describeRuleList(const QVector<ProtocolRule> &rules) const
{
    QStringList lines;
    for(const ProtocolRule &rule : rules)
    {
        if(rule.direction == "tx")
            continue;
        switch(rule.type)
        {
        case ProtocolRule::JustFloat:
        {
            const QByteArray tail = rule.justFloatTail.isEmpty() ? QByteArray::fromHex("0000807F") : rule.justFloatTail;
            lines << tr("%1: JustFloat float32 stream (little-endian), frame tail %2")
                         .arg(rule.name, QString::fromLatin1(tail.toHex(' ')).toUpper().trimmed());
            break;
        }
        case ProtocolRule::Line:
        {
            QString delim = QString::fromLatin1(rule.delimiter);
            delim.replace("\n", "\\n").replace("\r", "\\r");
            lines << tr("%1: lines separated by \"%2\" (JSON / CSV / key=value)").arg(rule.name, delim);
            break;
        }
        case ProtocolRule::Modbus:
            lines << tr("%1: Modbus RTU, slave=%2, function=%3")
                         .arg(rule.name,
                              rule.slave ? QString::number(rule.slave) : tr("any"),
                              rule.function ? QString::number(rule.function) : tr("any"));
            break;
        case ProtocolRule::Binary:
        {
            QString desc = tr("%1: binary frame, header %2")
                               .arg(rule.name, rule.header.isEmpty() ? tr("none")
                                                                       : QString::fromLatin1(rule.header.toHex(' ')).toUpper().trimmed());
            if(rule.hasLength)
                desc += tr(", length field at byte %1 (%2 byte(s))").arg(rule.lengthOffset).arg(rule.lengthSize);
            if(rule.fixedFrameLength > 0)
                desc += tr(", fixed length %1").arg(rule.fixedFrameLength);
            if(rule.checksum != ChecksumType::None)
            {
                const QString range = (rule.checksumEnd >= 0)
                    ? tr("bytes %1..%2").arg(rule.checksumStart).arg(rule.checksumEnd)
                    : tr("byte %1 to byte before checksum").arg(rule.checksumStart);
                desc += tr(", checksum %1 over %2")
                            .arg(ProtocolEngine::checksumDisplayName(rule.checksum), range);
            }
            lines << desc;
            break;
        }
        case ProtocolRule::Can:
            lines << tr("%1: CAN frame, ID=%2").arg(rule.name, QStringLiteral("0x%1").arg(rule.canId, 0, 16));
            break;
        }
    }
    return lines.join(QLatin1Char('\n'));
}

void ProtocolTab::updateParseStatus()
{
    if(!ui || !ui->proto_statusLabel)
        return;
    const int ruleCount = m_engine ? m_engine->rules().size() : 0;
    const bool enabled = m_engine && m_engine->isEnabled();
    if(enabled)
        ui->proto_statusLabel->setText(tr("%1 rule(s) · %2 byte(s) received · %3 frame(s) parsed")
                                           .arg(ruleCount).arg(m_bytesSinceReset).arg(m_framesSinceReset));
    else
        ui->proto_statusLabel->setText(tr("%1 rule(s) · parsing paused · %2 byte(s) received")
                                           .arg(ruleCount).arg(m_bytesSinceReset));

    QString hint;
    if(ui->proto_logTable->rowCount() == 0 && m_framesSinceReset == 0)
    {
        if(ruleCount == 0)            hint = tr("No rules loaded. Click \"New\" or \"Load Example\".");
        else if(!enabled)
            hint = tr("Parsing is paused. Tick \"Enable Protocol Parsing\" to parse received data automatically.");
        else if(m_bytesSinceReset == 0 && m_canFramesSinceReset == 0)
            hint = tr("Parsing is running automatically — waiting for incoming data…");
        else if(m_canFramesSinceReset > 0)
        {
            bool hasCanRule = false;
            if(m_engine)
            {
                for(const ProtocolRule &r : m_engine->rules())
                    if(r.type == ProtocolRule::Can && r.direction != "tx")
                    {
                        hasCanRule = true;
                        break;
                    }
            }
            if(!hasCanRule)
                hint = tr("Received %1 CAN frame(s), but no CAN rule is configured. Click \"New\" → \"CAN Frame\" and set the CAN ID / mask in \"Fields...\".")
                           .arg(m_canFramesSinceReset);
            else
                hint = tr("Received %1 CAN frame(s), but none matched the current CAN rules yet.\nExpected formats:\n%2")
                           .arg(m_canFramesSinceReset)
                           .arg(describeRules());
            if(m_hasLastCanFrame)
            {
                const QString typeText = m_lastCanFrame.fd ? QStringLiteral("CAN FD") : QStringLiteral("CAN");
                const QString extText = m_lastCanFrame.extended ? QStringLiteral(" Ext") : QString();
                hint += QLatin1Char('\n') + tr("Latest CAN frame: ID=0x%1 · %2%3 · %4 byte(s) · %5")
                                                .arg(m_lastCanFrame.id, 0, 16)
                                                .arg(typeText, extText)
                                                .arg(m_lastCanFrame.data.size())
                                                .arg(QString::fromLatin1(m_lastCanFrame.data.toHex(' ')).toUpper().trimmed());
            }
        }
        else
        {
            hint = tr("Received %1 byte(s), but no complete frame matched the current rules yet.\nExpected formats:\n%2")
                       .arg(m_bytesSinceReset)
                       .arg(describeRules());
            if(!m_previewBuf.isEmpty())
            {
                const QString hex = QString::fromLatin1(m_previewBuf.toHex(' ')).toUpper().trimmed();
                QString text;
                for(char c : m_previewBuf)
                    text += (c >= 32 && c < 127) ? QLatin1Char(c) : QLatin1Char('.');
                hint += QLatin1Char('\n') + tr("Latest data (HEX): %1").arg(hex);
                hint += QLatin1Char('\n') + tr("Latest data (text): %1").arg(text);
            }
        }
    }
    else if(ui->proto_logTable->rowCount() == 0 && !ui->proto_logRuleBox->currentData().toString().isEmpty())
    {
        hint = tr("No decoded frames for rule \"%1\" yet. Select \"All Rules\" to show every rule.")
                   .arg(ui->proto_logRuleBox->currentData().toString());
    }
    ui->proto_hintLabel->setVisible(!hint.isEmpty());
    if(!hint.isEmpty())
        ui->proto_hintLabel->setText(hint);
}

void ProtocolTab::reparseReceivedData()
{
    if(!m_engine || !ui)
        return;
    m_pendingLog.clear();
    m_logFrames.clear();
    if(m_logTimer)
        m_logTimer->stop();
    if(m_statusTimer)
        m_statusTimer->stop();
    ui->proto_logTable->setRowCount(0);
    m_bytesSinceReset = 0;
    m_framesSinceReset = 0;
    m_previewBuf.clear();

    QVector<DecodedFrame> frames;
    if(m_rxBuffer && !m_rxBuffer->isEmpty())
    {
        m_bytesSinceReset = m_rxBuffer->size();
        m_previewBuf = m_rxBuffer->right(32);
        if(m_engine->isEnabled())
        {
            ProtocolEngine tmp;
            QJsonObject cfg = m_engine->config();
            cfg["enabled"] = true;
            QString err;
            if(tmp.loadConfig(cfg, &err))
            {
                QObject::connect(&tmp, &ProtocolEngine::frameDecoded, [&frames](const DecodedFrame &frame)
                {
                    frames.append(frame);
                });
                tmp.feedBytes(*m_rxBuffer);
            }
        }
    }
    if(m_engine->isEnabled() && !m_canRawHistory.isEmpty())
    {
        ProtocolEngine tmp;
        QJsonObject cfg = m_engine->config();
        cfg["enabled"] = true;
        QString err;
        if(tmp.loadConfig(cfg, &err))
        {
            QObject::connect(&tmp, &ProtocolEngine::frameDecoded, [&frames](const DecodedFrame &frame)
            {
                frames.append(frame);
            });
            for(const CanFrame &can : qAsConst(m_canRawHistory))
                tmp.feedCanFrame(can);
        }
    }
    std::sort(frames.begin(), frames.end(), [](const DecodedFrame &a, const DecodedFrame &b)
    {
        return a.timestamp < b.timestamp;
    });
    for(const DecodedFrame &frame : frames)
        appendLog(frame);
    m_framesSinceReset = frames.size();
    ui->proto_logTable->scrollToBottom();
    updateParseStatus();
}

void ProtocolTab::refreshRuleList()
{
    const QString old = ui->proto_ruleBox->currentText();
    ui->proto_ruleBox->blockSignals(true);
    ui->proto_ruleBox->clear();
    if(m_engine)
        ui->proto_ruleBox->addItems(m_engine->ruleNames());
    int idx = ui->proto_ruleBox->findText(old);
    ui->proto_ruleBox->setCurrentIndex(idx >= 0 ? idx : 0);
    ui->proto_ruleBox->blockSignals(false);

    const QString oldFilter = ui->proto_logRuleBox->currentText();
    ui->proto_logRuleBox->blockSignals(true);
    ui->proto_logRuleBox->clear();
    ui->proto_logRuleBox->addItem(tr("All Rules"), QString());
    if(m_engine)
    {
        for(const QString &name : m_engine->ruleNames())
            ui->proto_logRuleBox->addItem(name, name);
    }
    int filterIdx = ui->proto_logRuleBox->findText(oldFilter);
    // When only a single protocol is loaded, show it directly instead of the
    // generic "All Rules" entry so the selector always reflects what is loaded.
    if((filterIdx <= 0 || oldFilter.isEmpty()) && m_engine && m_engine->ruleNames().size() == 1)
        filterIdx = 1;
    ui->proto_logRuleBox->setCurrentIndex(filterIdx >= 0 ? filterIdx : 0);
    ui->proto_logRuleBox->blockSignals(false);
}

void ProtocolTab::on_proto_logRuleBox_currentIndexChanged(int index)
{
    Q_UNUSED(index)
    refilterLog();
    updateParseStatus();
}

bool ProtocolTab::logRuleMatches(const DecodedFrame &frame) const
{
    const QString rule = ui->proto_logRuleBox->currentData().toString();
    return rule.isEmpty() || frame.ruleName == rule;
}

void ProtocolTab::refilterLog()
{
    ui->proto_logTable->setRowCount(0);
    for(const DecodedFrame &frame : qAsConst(m_logFrames))
    {
        if(logRuleMatches(frame))
            appendLogRow(frame);
    }
    ui->proto_logTable->scrollToBottom();
}

void ProtocolTab::refreshFieldTable()
{
    QSignalBlocker blocker(ui->proto_fieldTable);
    m_updatingFieldTable = true;
    ui->proto_fieldTable->setRowCount(0);
    if(!m_engine)
    {
        m_updatingFieldTable = false;
        return;
    }
    ProtocolRule rule;
    if(!m_engine->findRule(ui->proto_ruleBox->currentText(), &rule))
    {
        m_updatingFieldTable = false;
        return;
    }
    if(rule.type == ProtocolRule::Can)
        ui->proto_fieldTable->setHorizontalHeaderItem(2, new QTableWidgetItem(tr("CAN 0x%1").arg(rule.canId, 8, 16, QLatin1Char('0'))));
    else if(rule.type == ProtocolRule::Modbus)
        ui->proto_fieldTable->setHorizontalHeaderItem(2, new QTableWidgetItem(tr("Modbus FC%1").arg(rule.function)));
    else
        ui->proto_fieldTable->setHorizontalHeaderItem(2, new QTableWidgetItem(tr("Type")));

    auto addFixedRow = [&](const QString &name, const QString &key, const QString &tip)
    {
        const int row = ui->proto_fieldTable->rowCount();
        ui->proto_fieldTable->insertRow(row);
        QTableWidgetItem *n = new QTableWidgetItem(name);
        QTableWidgetItem *v = new QTableWidgetItem(fixedDisplayValue(rule, key));
        QTableWidgetItem *t = new QTableWidgetItem(tr("Fixed Segment"));
        const Qt::ItemFlags readOnly = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        n->setFlags(readOnly);
        v->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
        v->setData(Qt::UserRole, key);
        v->setToolTip(tip);
        t->setFlags(readOnly);
        n->setToolTip(tip);
        ui->proto_fieldTable->setItem(row, 0, n);
        ui->proto_fieldTable->setItem(row, 1, v);
        ui->proto_fieldTable->setItem(row, 2, t);
    };

    if(rule.type == ProtocolRule::Can)
    {
        addFixedRow(tr("CAN Match"), QStringLiteral("can"),
                    tr("Editable fixed field: ID / Mask / Type (any, std, ext), for example 0x123 / 0x7FF / any"));
    }
    if(rule.type == ProtocolRule::Binary)
    {
        addFixedRow(tr("Header"), QStringLiteral("header"),
                    tr("Editable fixed field: HEX bytes (for example AA 55), or None to clear."));
        if(rule.hasLength)
            addFixedRow(tr("Length"), QStringLiteral("length"),
                        tr("Editable fixed field: offset=2, size=1, endian=big, header=0, checksum=1, extra=0"));
    }

    for(const auto &f : rule.fields)
    {
        int row = ui->proto_fieldTable->rowCount();
        ui->proto_fieldTable->insertRow(row);
        QTableWidgetItem *nameItem = new QTableWidgetItem(f.name + (f.unit.isEmpty() ? QString() : " (" + f.unit + ")"));
        QTableWidgetItem *typeItem = new QTableWidgetItem(f.type);
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
        typeItem->setFlags(typeItem->flags() & ~Qt::ItemIsEditable);
        ui->proto_fieldTable->setItem(row, 0, nameItem);
        ui->proto_fieldTable->setItem(row, 1, new QTableWidgetItem(QString()));
        ui->proto_fieldTable->setItem(row, 2, typeItem);
    }
    if(rule.type == ProtocolRule::Binary)
    {
        addFixedRow(tr("Checksum"), QStringLiteral("checksum"),
                    tr("Editable fixed field: type[, endian][, start=N][, end=N][, offset=N], for example crc16-modbus, little, start=0, end=-1"));
        addFixedRow(tr("Tail"), QStringLiteral("tail"),
                    tr("Editable fixed field: HEX bytes (for example 0D 0A), or None to clear."));
    }
    // Extra rows for CAN ID override and Modbus slave/function
    if(rule.type == ProtocolRule::Can)
    {
        int row = ui->proto_fieldTable->rowCount();
        ui->proto_fieldTable->insertRow(row);
        QTableWidgetItem *extraName = new QTableWidgetItem("canId");
        QTableWidgetItem *extraType = new QTableWidgetItem("uint32");
        extraName->setFlags(extraName->flags() & ~Qt::ItemIsEditable);
        extraType->setFlags(extraType->flags() & ~Qt::ItemIsEditable);
        ui->proto_fieldTable->setItem(row, 0, extraName);
        ui->proto_fieldTable->setItem(row, 1, new QTableWidgetItem(QString("0x%1").arg(rule.canId, 0, 16)));
        ui->proto_fieldTable->setItem(row, 2, extraType);
    }
    if(rule.type == ProtocolRule::Modbus)
    {
        int row = ui->proto_fieldTable->rowCount();
        ui->proto_fieldTable->insertRow(row);
        QTableWidgetItem *extraName = new QTableWidgetItem("slave");
        QTableWidgetItem *extraType = new QTableWidgetItem("uint8");
        extraName->setFlags(extraName->flags() & ~Qt::ItemIsEditable);
        extraType->setFlags(extraType->flags() & ~Qt::ItemIsEditable);
        ui->proto_fieldTable->setItem(row, 0, extraName);
        ui->proto_fieldTable->setItem(row, 1, new QTableWidgetItem(QString::number(rule.slave ? rule.slave : 1)));
        ui->proto_fieldTable->setItem(row, 2, extraType);
    }
    m_updatingFieldTable = false;
}

void ProtocolTab::onFieldItemChanged(QTableWidgetItem *item)
{
    if(m_updatingFieldTable || !item || item->column() != 1 || !m_engine)
        return;
    const QString key = item->data(Qt::UserRole).toString();
    if(key.isEmpty())
        return;
    const QString ruleName = ui->proto_ruleBox->currentText();
    ProtocolRule oldRule;
    if(!m_engine->findRule(ruleName, &oldRule))
        return;
    const QString oldText = fixedDisplayValue(oldRule, key);

    QJsonObject cfg = m_engine->config();
    QJsonArray rules = cfg.value(QStringLiteral("rules")).toArray();
    int ruleIndex = -1;
    QJsonObject ruleObj;
    for(int i = 0; i < rules.size(); ++i)
    {
        const QJsonObject candidate = rules.at(i).toObject();
        if(candidate.value(QStringLiteral("name")).toString() == ruleName)
        {
            ruleIndex = i;
            ruleObj = candidate;
            break;
        }
    }
    if(ruleIndex < 0)
        return;
    QString err;
    if(!applyFixedEdit(&ruleObj, ruleObj.value(QStringLiteral("type")).toString(), key, item->text(), &err))
    {
        {
            m_updatingFieldTable = true;
            item->setText(oldText);
            m_updatingFieldTable = false;
        }
        QTimer::singleShot(0, this, [this, err]()
        {
            QMessageBox::warning(this, tr("Field Settings"), err);
        });
        return;
    }
    rules[ruleIndex] = ruleObj;
    cfg[QStringLiteral("rules")] = rules;
    // Validate against a temporary engine before replacing the live config.
    ProtocolEngine validator;
    QString verifyError;
    if(!validator.loadConfig(cfg, &verifyError))
    {
        {
            m_updatingFieldTable = true;
            item->setText(oldText);
            m_updatingFieldTable = false;
        }
        QTimer::singleShot(0, this, [this, verifyError]()
        {
            QMessageBox::warning(this, tr("Field Settings"), verifyError);
        });
        return;
    }
    QTimer::singleShot(0, this, [this, cfg]()
    {
        if(m_engine)
            m_engine->loadConfig(cfg);
    });
}

void ProtocolTab::loadConfig(const QJsonObject& obj)
{
    if(!m_engine)
        return;
    QString err;
    if(!m_engine->loadConfig(obj, &err))
    {
        QMessageBox::warning(this, tr("Error"), tr("Invalid protocol config: %1").arg(err));
        return;
    }
}


void ProtocolTab::on_proto_enableBox_toggled(bool checked)
{
    if(m_engine)
        m_engine->setEnabled(checked);
    updateParseStatus();
}

void ProtocolTab::on_proto_loadButton_clicked()
{
    QString fileName = QFileDialog::getOpenFileName(this, tr("Load Protocol Config"), QString(),
                                                    tr("JSON files") + " (*.json);;" + tr("All files") + " (*.*)");
    if(fileName.isEmpty())
        return;
    QFile file(fileName);
    if(!file.open(QFile::ReadOnly | QFile::Text))
    {
        QMessageBox::warning(this, tr("Error"), tr("Cannot open file."));
        return;
    }
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    file.close();
    if(err.error != QJsonParseError::NoError || !doc.isObject())
    {
        QMessageBox::warning(this, tr("Error"), tr("Invalid JSON: %1").arg(err.errorString()));
        return;
    }
    loadConfig(doc.object());
}

void ProtocolTab::on_proto_saveButton_clicked()
{
    if(!m_engine)
        return;
    QString fileName = QFileDialog::getSaveFileName(this, tr("Save Protocol Config"), "protocol.json",
                                                    tr("JSON files") + " (*.json);;" + tr("All files") + " (*.*)");
    if(fileName.isEmpty())
        return;
    QJsonObject obj = m_engine->config();
    obj["enabled"] = m_engine->isEnabled();
    QFile file(fileName);
    if(!file.open(QFile::WriteOnly | QFile::Text) ||
       file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented)) < 0)
    {
        QMessageBox::warning(this, tr("Error"), tr("Cannot write file."));
        return;
    }
    file.close();
}

void ProtocolTab::on_proto_exampleButton_clicked()
{
    loadConfig(exampleConfig());
}


void ProtocolTab::on_proto_fieldsButton_clicked()
{
    if(!m_engine)
        return;
    const QString ruleName = ui->proto_ruleBox->currentText();
    if(ruleName.isEmpty())
        return;
    QJsonObject cfg = m_engine->config();
    QJsonArray rules = cfg.value("rules").toArray();
    int ruleIdx = -1;
    QJsonObject ruleObj;
    for(int i = 0; i < rules.size(); ++i)
    {
        QJsonObject o = rules.at(i).toObject();
        if(o.value("name").toString() == ruleName)
        {
            ruleIdx = i;
            ruleObj = o;
            break;
        }
    }
    if(ruleIdx < 0)
        return;

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Field Settings") + " - " + ruleName);
    dlg.resize(1220, 660);
    QVBoxLayout *lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(8);

    auto styleCombo = [](QComboBox *cb)
    {
        cb->setMinimumHeight(30);
        cb->setStyleSheet(QStringLiteral(
            "QComboBox { padding: 2px 20px 2px 8px; min-height: 26px; }"
            "QComboBox::drop-down { width: 20px; }"
            "QComboBox QLineEdit { padding: 0; min-height: 0; }"));
    };
    auto styleSpin = [](QAbstractSpinBox *sb)
    {
        sb->setMinimumHeight(30);
        sb->setStyleSheet(QStringLiteral(
            "QSpinBox, QDoubleSpinBox { padding: 2px 14px 2px 6px; min-height: 26px; }"
            "QSpinBox::up-button, QSpinBox::down-button, QDoubleSpinBox::up-button, QDoubleSpinBox::down-button { width: 14px; }"));
    };
    auto styleLine = [](QLineEdit *e)
    {
        e->setMinimumHeight(30);
        e->setStyleSheet(QStringLiteral("QLineEdit { padding: 2px 8px; min-height: 26px; }"));
    };
    auto parseHex = [](const QString &text, bool *ok) -> QByteArray
    {
        QString s = text;
        s.remove(' ');
        s.remove(',');
        s.remove('\t');
        s.remove('\n');
        if(s.startsWith("0x", Qt::CaseInsensitive))
            s = s.mid(2);
        if(ok) *ok = false;
        if(s.size() % 2 != 0)
            return QByteArray();
        for(QChar c : s)
        {
            const bool hexDigit = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
            if(!hexDigit)
                return QByteArray();
        }
        if(ok) *ok = true;
        return QByteArray::fromHex(s.toLatin1());
    };
    auto hexLabel = [](const QByteArray &bytes)
    {
        return QString::fromLatin1(bytes.toHex(' ')).toUpper().trimmed();
    };

    const QString ruleType = ruleObj.value("type").toString();
    const bool isBinary = (ruleType == "binary");
    const bool isCan = (ruleType == "can");
    const QJsonObject framing = ruleObj.value("framing").toObject();
    const QJsonObject lenObj = framing.value("length").toObject();
    const bool hasLength = !lenObj.isEmpty() && lenObj.value("enabled").toBool(true);
    QJsonObject chkObj = ruleObj.value("checksum").toObject();
    if(chkObj.isEmpty() && ruleObj.value("checksum").isString())
        chkObj["type"] = ruleObj.value("checksum");

    // Fixed frame segments: header, tail, length field and checksum (binary rules).
    QGroupBox *segBox = new QGroupBox(tr("Fixed Frame Segments"), &dlg);
    QGridLayout *seg = new QGridLayout(segBox);
    seg->setContentsMargins(14, 24, 14, 10);
    seg->setHorizontalSpacing(10);
    seg->setVerticalSpacing(8);
    seg->setColumnStretch(1, 1);
    seg->setColumnStretch(3, 1);

    QLineEdit *headerEdit = new QLineEdit(hexLabel(QByteArray::fromHex(framing.value("header").toString().toLatin1())), segBox);
    headerEdit->setPlaceholderText(tr("Header bytes, e.g. AA 55"));
    styleLine(headerEdit);
    QLineEdit *tailEdit = new QLineEdit(hexLabel(QByteArray::fromHex(framing.value("footer").toString().toLatin1())), segBox);
    tailEdit->setPlaceholderText(tr("Tail bytes (optional)"));
    styleLine(tailEdit);
    seg->addWidget(new QLabel(tr("Header (HEX):"), segBox), 0, 0);
    seg->addWidget(headerEdit, 0, 1);
    seg->addWidget(new QLabel(tr("Tail (HEX):"), segBox), 0, 2);
    seg->addWidget(tailEdit, 0, 3);

    QHBoxLayout *lenRow = new QHBoxLayout;
    lenRow->setSpacing(6);
    lenRow->addWidget(new QLabel(tr("Length field:"), segBox));
    QSpinBox *lenOffsetSpin = new QSpinBox(segBox);
    lenOffsetSpin->setRange(-1, 65535);
    lenOffsetSpin->setSpecialValueText(tr("None"));
    lenOffsetSpin->setValue(hasLength ? lenObj.value("offset").toInt(2) : -1);
    styleSpin(lenOffsetSpin);
    lenRow->addWidget(lenOffsetSpin);
    lenRow->addWidget(new QLabel(tr("size"), segBox));
    QComboBox *lenSizeCombo = new QComboBox(segBox);
    lenSizeCombo->addItem(tr("1 byte"), 1);
    lenSizeCombo->addItem(tr("2 bytes"), 2);
    lenSizeCombo->setCurrentIndex(lenObj.value("size").toInt(1) == 2 ? 1 : 0);
    styleCombo(lenSizeCombo);
    lenRow->addWidget(lenSizeCombo);
    QComboBox *lenEndianCombo = new QComboBox(segBox);
    lenEndianCombo->addItem(tr("Big Endian"), QStringLiteral("big"));
    lenEndianCombo->addItem(tr("Little Endian"), QStringLiteral("little"));
    lenEndianCombo->setCurrentIndex(lenObj.value("endian").toString("big") == "little" ? 1 : 0);
    styleCombo(lenEndianCombo);
    lenRow->addWidget(lenEndianCombo);
    QCheckBox *incHeaderChk = new QCheckBox(tr("includes header"), segBox);
    incHeaderChk->setChecked(lenObj.value("includesHeader").toBool(false));
    QCheckBox *incChecksumChk = new QCheckBox(tr("includes checksum"), segBox);
    incChecksumChk->setChecked(lenObj.value("includesChecksum").toBool(true));
    lenRow->addWidget(incHeaderChk);
    lenRow->addWidget(incChecksumChk);
    lenRow->addWidget(new QLabel(tr("extra"), segBox));
    QSpinBox *lenExtraSpin = new QSpinBox(segBox);
    lenExtraSpin->setRange(-1000, 1000);
    lenExtraSpin->setValue(lenObj.value("extra").toInt(0));
    styleSpin(lenExtraSpin);
    lenRow->addWidget(lenExtraSpin);
    lenRow->addStretch();
    seg->addLayout(lenRow, 1, 0, 1, 4);

    QHBoxLayout *chkRow = new QHBoxLayout;
    chkRow->setSpacing(6);
    chkRow->addWidget(new QLabel(tr("Checksum:"), segBox));
    QComboBox *chkCombo = new QComboBox(segBox);
    const QVector<QPair<QString, ChecksumType>> chkItems = {
        {tr("None"), ChecksumType::None},
        {QStringLiteral("XOR"), ChecksumType::Xor},
        {QStringLiteral("SUM8"), ChecksumType::Sum8},
        {QStringLiteral("SUM16 (BE)"), ChecksumType::Sum16BE},
        {QStringLiteral("SUM16 (LE)"), ChecksumType::Sum16LE},
        {QStringLiteral("LRC"), ChecksumType::Lrc},
        {QStringLiteral("CRC8 (0x07)"), ChecksumType::Crc8},
        {QStringLiteral("CRC8/MAXIM (0x31)"), ChecksumType::Crc8Maxim},
        {QStringLiteral("CRC16/MODBUS"), ChecksumType::Crc16Modbus},
        {QStringLiteral("CRC16/CCITT-FALSE"), ChecksumType::Crc16Ccitt},
        {QStringLiteral("CRC16/XMODEM"), ChecksumType::Crc16Xmodem},
        {QStringLiteral("CRC16/ARC"), ChecksumType::Crc16Arc},
        {QStringLiteral("CRC32"), ChecksumType::Crc32}
    };
    for(const auto &it : chkItems)
        chkCombo->addItem(it.first, static_cast<int>(it.second));
    const ChecksumType curChk = ProtocolEngine::checksumFromString(chkObj.value("type").toString("none"));
    const int curChkIdx = chkCombo->findData(static_cast<int>(curChk));
    chkCombo->setCurrentIndex(curChkIdx >= 0 ? curChkIdx : 0);
    styleCombo(chkCombo);
    chkRow->addWidget(chkCombo);
    chkRow->addWidget(new QLabel(tr("from byte"), segBox));
    QSpinBox *csStartSpin = new QSpinBox(segBox);
    csStartSpin->setRange(0, 65535);
    csStartSpin->setValue(chkObj.value("start").toInt(0));
    styleSpin(csStartSpin);
    chkRow->addWidget(csStartSpin);
    chkRow->addWidget(new QLabel(tr("to byte"), segBox));
    QSpinBox *csEndSpin = new QSpinBox(segBox);
    csEndSpin->setRange(-1, 65535);
    csEndSpin->setSpecialValueText(tr("Auto"));
    csEndSpin->setValue(chkObj.contains("end") ? chkObj.value("end").toInt(-1) : -1);
    styleSpin(csEndSpin);
    chkRow->addWidget(csEndSpin);
    chkRow->addWidget(new QLabel(tr("at byte"), segBox));
    QSpinBox *csOffsetSpin = new QSpinBox(segBox);
    csOffsetSpin->setRange(-1, 65535);
    csOffsetSpin->setSpecialValueText(tr("Auto"));
    csOffsetSpin->setValue(chkObj.value("offset").toInt(-1));
    styleSpin(csOffsetSpin);
    chkRow->addWidget(csOffsetSpin);
    QComboBox *csEndianCombo = new QComboBox(segBox);
    csEndianCombo->addItem(tr("Little Endian"), QStringLiteral("little"));
    csEndianCombo->addItem(tr("Big Endian"), QStringLiteral("big"));
    csEndianCombo->setCurrentIndex(chkObj.value("endian").toString("little") == "big" ? 1 : 0);
    styleCombo(csEndianCombo);
    chkRow->addWidget(csEndianCombo);
    chkRow->addStretch();
    seg->addLayout(chkRow, 2, 0, 1, 4);

    QLabel *summaryLabel = new QLabel(segBox);
    summaryLabel->setWordWrap(true);
    seg->addWidget(summaryLabel, 3, 0, 1, 4);
    segBox->setVisible(isBinary);
    lay->addWidget(segBox);

    // CAN matching: ID / mask / frame type (only for CAN rules).
    QGroupBox *canBox = new QGroupBox(tr("CAN Match"), &dlg);
    QGridLayout *canLay = new QGridLayout(canBox);
    canLay->setContentsMargins(14, 24, 14, 10);
    canLay->setHorizontalSpacing(10);
    canLay->setVerticalSpacing(8);
    auto jsonUInt = [](const QJsonValue &v, quint32 def) -> quint32
    {
        if(v.isString())
        {
            QString t = v.toString().trimmed();
            if(t.endsWith('h', Qt::CaseInsensitive))
                t.chop(1);
            bool ok = false;
            const uint x = t.toUInt(&ok, 0);
            return ok ? x : def;
        }
        return v.isDouble() ? static_cast<quint32>(v.toDouble()) : def;
    };
    QLineEdit *canIdEdit = new QLineEdit(QStringLiteral("0x") + QString::number(jsonUInt(ruleObj.value("canId"), 0), 16).toUpper(), canBox);
    canIdEdit->setObjectName("can_idEdit");
    canIdEdit->setPlaceholderText("0x123");
    styleLine(canIdEdit);
    QLineEdit *canMaskEdit = new QLineEdit(QStringLiteral("0x") + QString::number(jsonUInt(ruleObj.value("canIdMask"), 0x1FFFFFFF), 16).toUpper(), canBox);
    canMaskEdit->setObjectName("can_maskEdit");
    canMaskEdit->setPlaceholderText("0x7FF");
    styleLine(canMaskEdit);
    QComboBox *canTypeCombo = new QComboBox(canBox);
    canTypeCombo->setObjectName("can_typeCombo");
    canTypeCombo->addItem(tr("Any frame type"), 0);
    canTypeCombo->addItem(tr("Standard frame (11-bit)"), 1);
    canTypeCombo->addItem(tr("Extended frame (29-bit)"), 2);
    const bool matchType = ruleObj.value("matchCanType").toBool(false);
    const bool extFrame = ruleObj.value("extended").toBool(false);
    canTypeCombo->setCurrentIndex(matchType ? (extFrame ? 2 : 1) : 0);
    styleCombo(canTypeCombo);
    canLay->addWidget(new QLabel(tr("CAN ID (HEX):"), canBox), 0, 0);
    canLay->addWidget(canIdEdit, 0, 1);
    canLay->addWidget(new QLabel(tr("Mask (HEX):"), canBox), 0, 2);
    canLay->addWidget(canMaskEdit, 0, 3);
    canLay->addWidget(new QLabel(tr("Frame type:"), canBox), 0, 4);
    canLay->addWidget(canTypeCombo, 0, 5);
    canLay->setColumnStretch(1, 1);
    canLay->setColumnStretch(3, 1);
    QLabel *canTip = new QLabel(tr("Match condition: (Frame ID & Mask) == (CAN ID & Mask). Mask 0x7FF matches an exact 11-bit ID; 0x1FFFFFFF matches any ID."), canBox);
    canTip->setWordWrap(true);
    canLay->addWidget(canTip, 1, 0, 1, 6);
    canBox->setVisible(isCan);
    lay->addWidget(canBox);

    auto updateSummary = [&]()
    {
        bool ok = false;
        const QByteArray hdr = parseHex(headerEdit->text(), &ok);
        QStringList parts;
        parts << tr("Header: %1").arg(ok && !hdr.isEmpty() ? hexLabel(hdr) : tr("none"));
        if(lenOffsetSpin->value() >= 0)
            parts << tr("Length: %1 at byte %2").arg(lenSizeCombo->currentText(), QString::number(lenOffsetSpin->value()));
        else
            parts << tr("Length: none");
        const ChecksumType cs = static_cast<ChecksumType>(chkCombo->currentData().toInt());
        if(cs != ChecksumType::None)
        {
            const QString range = (csEndSpin->value() >= 0)
                ? tr("bytes %1..%2").arg(csStartSpin->value()).arg(csEndSpin->value())
                : tr("from byte %1 to the byte before the checksum").arg(csStartSpin->value());
            parts << tr("Checksum: %1, %2").arg(ProtocolEngine::checksumDisplayName(cs), range);
        }
        else
            parts << tr("Checksum: none");
        const QByteArray tail = parseHex(tailEdit->text(), &ok);
        if(ok && !tail.isEmpty())
            parts << tr("Tail: %1").arg(hexLabel(tail));
        parts << tr("Field offsets are relative to byte 0 of the whole frame (header included).");
        summaryLabel->setText(parts.join(" · "));
    };
    const QList<QWidget*> segWidgets = {headerEdit, tailEdit, lenOffsetSpin, lenSizeCombo, lenEndianCombo,
                                       incHeaderChk, incChecksumChk, lenExtraSpin, chkCombo, csStartSpin,
                                       csEndSpin, csOffsetSpin, csEndianCombo};
    for(QWidget *w : segWidgets)
    {
        QLineEdit *e = qobject_cast<QLineEdit *>(w);
        QComboBox *c = qobject_cast<QComboBox *>(w);
        QSpinBox *s = qobject_cast<QSpinBox *>(w);
        QCheckBox *b = qobject_cast<QCheckBox *>(w);
        if(e)
            connect(e, &QLineEdit::textChanged, &dlg, [&](const QString &) { updateSummary(); });
        else if(c)
            connect(c, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, [&](int) { updateSummary(); });
        else if(s)
            connect(s, QOverload<int>::of(&QSpinBox::valueChanged), &dlg, [&](int) { updateSummary(); });
        else if(b)
            connect(b, &QCheckBox::stateChanged, &dlg, [&](int) { updateSummary(); });
    }
    updateSummary();

    QTableWidget *table = new QTableWidget(&dlg);
    const QStringList headers = {tr("Name"), tr("Type"), tr("Start Byte"), tr("Bit Offset"), tr("Bits"),
                                 tr("Byte Order"), tr("Scale"), tr("Bias"), tr("Unit"), tr("Key")};
    table->setColumnCount(headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    const int colWidths[] = {126, 116, 92, 92, 84, 130, 118, 118, 84, 106};
    for(int i = 0; i < headers.size(); ++i)
        table->setColumnWidth(i, colWidths[i]);
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setMinimumHeight(34);
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(46);
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    lay->addWidget(table, 1);

    const QStringList typeItems = {"uint8", "int8", "uint16", "int16", "uint32", "int32",
                                   "uint64", "int64", "float", "double", "bool", "bit", "string", "hex"};
    const QJsonArray oldFields = ruleObj.value("fields").toArray();

    auto addRow = [&](const QJsonObject &fo)
    {
        const int row = table->rowCount();
        table->insertRow(row);
        table->setRowHeight(row, 46);

        // Name: plain text input (no drop-down, so nothing can overlap other cells)
        QLineEdit *nameEdit = new QLineEdit(fo.value("name").toString(), table);
        nameEdit->setPlaceholderText(tr("Field name"));
        styleLine(nameEdit);
        table->setCellWidget(row, 0, nameEdit);

        // Type: fixed selection list
        QComboBox *typeBox = new QComboBox(table);
        typeBox->addItems(typeItems);
        typeBox->setCurrentText(fo.value("type").toString("uint16"));
        styleCombo(typeBox);
        table->setCellWidget(row, 1, typeBox);

        // Start byte
        QSpinBox *offsetBox = new QSpinBox(table);
        offsetBox->setRange(0, 65535);
        offsetBox->setValue(fo.value("offset").toInt(0));
        styleSpin(offsetBox);
        table->setCellWidget(row, 2, offsetBox);

        // Bit offset (-1 = automatic / unused)
        QSpinBox *bitOffsetBox = new QSpinBox(table);
        bitOffsetBox->setRange(-1, 65535);
        bitOffsetBox->setSpecialValueText(tr("Auto"));
        bitOffsetBox->setValue(fo.contains("bitOffset") ? fo.value("bitOffset").toInt(-1) : -1);
        styleSpin(bitOffsetBox);
        table->setCellWidget(row, 3, bitOffsetBox);

        // Bit width (-1 = automatic)
        QSpinBox *bitsBox = new QSpinBox(table);
        bitsBox->setRange(-1, 64);
        bitsBox->setSpecialValueText(tr("Auto"));
        bitsBox->setValue(fo.contains("bits") ? fo.value("bits").toInt(-1) : -1);
        styleSpin(bitsBox);
        table->setCellWidget(row, 4, bitsBox);

        // Byte order
        QComboBox *endBox = new QComboBox(table);
        endBox->addItem(tr("Big Endian"), QStringLiteral("big"));
        endBox->addItem(tr("Little Endian"), QStringLiteral("little"));
        int endIdx = endBox->findData(fo.value("endian").toString("big"));
        endBox->setCurrentIndex(endIdx >= 0 ? endIdx : 0);
        styleCombo(endBox);
        table->setCellWidget(row, 5, endBox);

        // Scale
        QDoubleSpinBox *scaleBox = new QDoubleSpinBox(table);
        scaleBox->setDecimals(6);
        scaleBox->setRange(-1e9, 1e9);
        scaleBox->setSingleStep(0.1);
        scaleBox->setValue(fo.value("scale").toDouble(1.0));
        styleSpin(scaleBox);
        table->setCellWidget(row, 6, scaleBox);

        // Bias
        QDoubleSpinBox *biasBox = new QDoubleSpinBox(table);
        biasBox->setDecimals(6);
        biasBox->setRange(-1e9, 1e9);
        biasBox->setSingleStep(1.0);
        biasBox->setValue(fo.value("bias").toDouble(0.0));
        styleSpin(biasBox);
        table->setCellWidget(row, 7, biasBox);

        // Unit and key: plain text input
        QLineEdit *unitEdit = new QLineEdit(fo.value("unit").toString(), table);
        unitEdit->setPlaceholderText(tr("Unit"));
        styleLine(unitEdit);
        table->setCellWidget(row, 8, unitEdit);

        QLineEdit *keyEdit = new QLineEdit(fo.value("key").toString(fo.value("name").toString()), table);
        keyEdit->setPlaceholderText(tr("Key"));
        styleLine(keyEdit);
        table->setCellWidget(row, 9, keyEdit);
    };

    for(const auto &f : oldFields)
        addRow(f.toObject());

    QHBoxLayout *fieldBtns = new QHBoxLayout;
    QPushButton *addBtn = new QPushButton(tr("Add Field"), &dlg);
    QPushButton *delBtn = new QPushButton(tr("Delete Field"), &dlg);
    fieldBtns->addWidget(addBtn);
    fieldBtns->addWidget(delBtn);
    fieldBtns->addStretch();
    lay->addLayout(fieldBtns);

    QLabel *tip = new QLabel(tr("Name, unit and key are typed directly. Type / byte order are drop-down lists; bit offset and bit width use \"Auto\" (-1) when unused. For binary frames, field offsets start at byte 0 of the frame (header included)."), &dlg);
    tip->setWordWrap(true);
    lay->addWidget(tip);

    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    lay->addWidget(bb);

    const bool lineLike = (ruleType == "line" || ruleType == "justfloat");
    connect(addBtn, &QPushButton::clicked, [&]()
    {
        const int row = table->rowCount();
        QString name;
        const QString prefix = lineLike ? QStringLiteral("ch") : QStringLiteral("field");
        int idx = row;
        do
        {
            name = prefix + QString::number(idx++);
        } while([&]()
        {
            for(int r = 0; r < table->rowCount(); ++r)
            {
                if(QLineEdit *ne = qobject_cast<QLineEdit *>(table->cellWidget(r, 0)))
                    if(ne->text().trimmed() == name)
                        return true;
            }
            return false;
        }());
        QJsonObject fo;
        fo["name"] = name;
        fo["type"] = lineLike ? QStringLiteral("double") : QStringLiteral("uint16");
        fo["offset"] = 0;
        fo["endian"] = "big";
        fo["scale"] = 1.0;
        fo["bias"] = 0.0;
        addRow(fo);
        table->scrollToBottom();
        table->setCurrentCell(table->rowCount() - 1, 0);
    });
    connect(delBtn, &QPushButton::clicked, [&]()
    {
        const int row = table->currentRow();
        if(row >= 0)
            table->removeRow(row);
    });

    bool saved = false;
    connect(bb, &QDialogButtonBox::accepted, [&]()
    {
        QJsonArray newFields;
        QSet<QString> seenNames;
        for(int row = 0; row < table->rowCount(); ++row)
        {
            QLineEdit *nameEdit = qobject_cast<QLineEdit *>(table->cellWidget(row, 0));
            const QString name = nameEdit ? nameEdit->text().trimmed() : QString();
            if(name.isEmpty())
            {
                QMessageBox::warning(&dlg, tr("Field Settings"), tr("Row %1: field name is empty.").arg(row + 1));
                return;
            }
            if(seenNames.contains(name))
            {
                QMessageBox::warning(&dlg, tr("Field Settings"), tr("Row %1: duplicate field name \"%2\".").arg(row + 1).arg(name));
                return;
            }
            seenNames.insert(name);

            QComboBox *typeBox = qobject_cast<QComboBox *>(table->cellWidget(row, 1));
            QSpinBox *offsetBox = qobject_cast<QSpinBox *>(table->cellWidget(row, 2));
            QSpinBox *bitOffsetBox = qobject_cast<QSpinBox *>(table->cellWidget(row, 3));
            QSpinBox *bitsBox = qobject_cast<QSpinBox *>(table->cellWidget(row, 4));
            QComboBox *endBox = qobject_cast<QComboBox *>(table->cellWidget(row, 5));
            QDoubleSpinBox *scaleBox = qobject_cast<QDoubleSpinBox *>(table->cellWidget(row, 6));
            QDoubleSpinBox *biasBox = qobject_cast<QDoubleSpinBox *>(table->cellWidget(row, 7));
            QLineEdit *unitEdit = qobject_cast<QLineEdit *>(table->cellWidget(row, 8));
            QLineEdit *keyEdit = qobject_cast<QLineEdit *>(table->cellWidget(row, 9));

            QJsonObject fo;
            fo["name"] = name;
            fo["type"] = typeBox ? typeBox->currentText() : QStringLiteral("uint16");
            fo["offset"] = offsetBox ? offsetBox->value() : 0;
            const int bitOffset = bitOffsetBox ? bitOffsetBox->value() : -1;
            if(bitOffset >= 0)
                fo["bitOffset"] = bitOffset;
            const int bits = bitsBox ? bitsBox->value() : -1;
            if(bits > 0)
                fo["bits"] = bits;
            fo["endian"] = endBox ? endBox->currentData().toString() : QStringLiteral("big");
            const double scale = scaleBox ? scaleBox->value() : 1.0;
            if(scale != 1.0)
                fo["scale"] = scale;
            const double bias = biasBox ? biasBox->value() : 0.0;
            if(bias != 0.0)
                fo["bias"] = bias;
            const QString unit = unitEdit ? unitEdit->text().trimmed() : QString();
            if(!unit.isEmpty())
                fo["unit"] = unit;
            const QString key = keyEdit ? keyEdit->text().trimmed() : QString();
            if(!key.isEmpty() && key != name)
                fo["key"] = key;
            newFields.append(fo);
        }

        if(isBinary)
        {
            bool hexOk = false;
            const QByteArray header = parseHex(headerEdit->text(), &hexOk);
            if(!hexOk)
            {
                QMessageBox::warning(&dlg, tr("Field Settings"), tr("Header is not valid HEX data (use pairs such as AA 55)."));
                return;
            }
            const QByteArray tail = parseHex(tailEdit->text(), &hexOk);
            if(!hexOk)
            {
                QMessageBox::warning(&dlg, tr("Field Settings"), tr("Tail is not valid HEX data (use pairs such as 0D 0A)."));
                return;
            }
            const ChecksumType cs = static_cast<ChecksumType>(chkCombo->currentData().toInt());
            if(cs != ChecksumType::None && csEndSpin->value() >= 0 && csEndSpin->value() < csStartSpin->value())
            {
                QMessageBox::warning(&dlg, tr("Field Settings"), tr("The checksum range must run from a lower byte to a higher byte."));
                return;
            }
            if(cs != ChecksumType::None && csOffsetSpin->value() >= 0 && csEndSpin->value() >= csOffsetSpin->value())
            {
                QMessageBox::warning(&dlg, tr("Field Settings"), tr("The checksum range cannot include the checksum byte itself."));
                return;
            }

            QJsonObject newFraming = framing;
            if(header.isEmpty())
                newFraming.remove("header");
            else
                newFraming["header"] = QString::fromLatin1(header.toHex()).toUpper();
            if(tail.isEmpty())
                newFraming.remove("footer");
            else
                newFraming["footer"] = QString::fromLatin1(tail.toHex()).toUpper();
            if(lenOffsetSpin->value() < 0)
            {
                newFraming.remove("length");
            }
            else
            {
                QJsonObject newLen;
                newLen["enabled"] = true;
                newLen["offset"] = lenOffsetSpin->value();
                newLen["size"] = lenSizeCombo->currentData().toInt();
                newLen["endian"] = lenEndianCombo->currentData().toString();
                newLen["includesHeader"] = incHeaderChk->isChecked();
                newLen["includesChecksum"] = incChecksumChk->isChecked();
                newLen["extra"] = lenExtraSpin->value();
                newFraming["length"] = newLen;
            }
            if(newFraming.isEmpty())
                ruleObj.remove("framing");
            else
                ruleObj["framing"] = newFraming;

            if(cs == ChecksumType::None)
            {
                ruleObj.remove("checksum");
            }
            else
            {
                QJsonObject newChk;
                newChk["type"] = ProtocolEngine::checksumToString(cs);
                newChk["endian"] = csEndianCombo->currentData().toString();
                if(csStartSpin->value() != 0)
                    newChk["start"] = csStartSpin->value();
                if(csEndSpin->value() >= 0)
                    newChk["end"] = csEndSpin->value();
                if(csOffsetSpin->value() >= 0)
                    newChk["offset"] = csOffsetSpin->value();
                ruleObj["checksum"] = newChk;
            }
        }

        if(isCan)
        {
            auto parseCanUInt = [](const QString &text, bool *ok) -> quint32
            {
                QString t = text.trimmed();
                if(t.endsWith('h', Qt::CaseInsensitive))
                    t.chop(1);
                if(t.startsWith("0x", Qt::CaseInsensitive))
                    t = t.mid(2);
                return t.toUInt(ok, 16);
            };
            bool okId = false, okMask = false;
            const quint32 canIdVal = parseCanUInt(canIdEdit->text(), &okId);
            const quint32 canMaskVal = parseCanUInt(canMaskEdit->text(), &okMask);
            if(!okId || canIdVal > 0x1FFFFFFF)
            {
                QMessageBox::warning(&dlg, tr("Field Settings"), tr("Invalid CAN ID. Enter a hexadecimal value such as 0x123."));
                return;
            }
            if(!okMask || canMaskVal > 0x1FFFFFFF)
            {
                QMessageBox::warning(&dlg, tr("Field Settings"), tr("Invalid CAN mask. Enter a hexadecimal value such as 0x7FF."));
                return;
            }
            ruleObj["canId"] = QStringLiteral("0x") + QString::number(canIdVal, 16).toUpper();
            ruleObj["canIdMask"] = QStringLiteral("0x") + QString::number(canMaskVal, 16).toUpper();
            ruleObj["matchCanType"] = (canTypeCombo->currentIndex() != 0);
            ruleObj["extended"] = (canTypeCombo->currentIndex() == 2);
        }

        ruleObj["fields"] = newFields;
        rules[ruleIdx] = ruleObj;
        cfg["rules"] = rules;
        QString err;
        if(!m_engine->loadConfig(cfg, &err))
        {
            QMessageBox::warning(&dlg, tr("Error"), tr("Invalid protocol config: %1").arg(err));
            return;
        }
        saved = true;
        dlg.accept();
    });
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    dlg.exec();
    Q_UNUSED(saved)
}

void ProtocolTab::on_proto_testButton_clicked()
{
    if(!m_engine)
        return;
    const QVector<ProtocolRule> allRules = m_engine->rules();
    if(allRules.isEmpty())
    {
        QMessageBox::information(this, tr("Test Parse"), tr("No rules loaded. Click \"New\" or \"Load Example\"."));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Test Parse"));
    dlg.resize(640, 620);
    QVBoxLayout *lay = new QVBoxLayout(&dlg);

    QFormLayout *form = new QFormLayout;
    QComboBox *ruleBox = new QComboBox(&dlg);
    ruleBox->setObjectName("test_ruleBox");
    ruleBox->addItem(tr("Auto (all rules)"), QString());
    for(const ProtocolRule &r : allRules)
        ruleBox->addItem(r.name, r.name);
    int curRuleIdx = ruleBox->findData(ui->proto_ruleBox->currentText());
    if(curRuleIdx >= 0)
        ruleBox->setCurrentIndex(curRuleIdx);
    form->addRow(tr("Rule:"), ruleBox);

    QComboBox *formatBox = new QComboBox(&dlg);
    formatBox->setObjectName("test_formatBox");
    formatBox->addItem(tr("Auto Detect"), QStringLiteral("auto"));
    formatBox->addItem(tr("Text (CSV / JSON / key=value)"), QStringLiteral("text"));
    formatBox->addItem(tr("HEX Bytes"), QStringLiteral("hex"));
    form->addRow(tr("Input Format:"), formatBox);

    QWidget *canRow = new QWidget(&dlg);
    QHBoxLayout *canLay = new QHBoxLayout(canRow);
    canLay->setContentsMargins(0, 0, 0, 0);
    canLay->setSpacing(8);
    QLineEdit *canIdEdit = new QLineEdit(canRow);
    canIdEdit->setObjectName("test_canIdEdit");
    canIdEdit->setPlaceholderText("0x100");
    QCheckBox *extBox = new QCheckBox(tr("Extended Frame"), canRow);
    extBox->setObjectName("test_extBox");
    canLay->addWidget(canIdEdit);
    canLay->addWidget(extBox);
    const QString canLabel = tr("CAN ID (hex, for CAN rules):");
    QLabel *canLabelWidget = new QLabel(canLabel, &dlg);
    form->addRow(canLabelWidget, canRow);
    lay->addLayout(form);

    auto updateCanUi = [&]()
    {
        const QString sel = ruleBox->currentData().toString();
        bool showCan = sel.isEmpty();
        bool prefill = false;
        const ProtocolRule *selRule = nullptr;
        for(const ProtocolRule &r : allRules)
        {
            if(r.name == sel)
            {
                selRule = &r;
                if(r.type == ProtocolRule::Can)
                {
                    showCan = true;
                    prefill = true;
                }
                break;
            }
        }
        canLabelWidget->setVisible(showCan);
        canRow->setVisible(showCan);
        if(prefill && selRule)
        {
            canIdEdit->setText(QStringLiteral("0x%1").arg(selRule->canId, 0, 16).toUpper().replace("0X", "0x"));
            extBox->setChecked(selRule->canExtended);
        }
        else if(sel.isEmpty())
        {
            canIdEdit->clear();
            extBox->setChecked(false);
        }
        if(selRule)
        {
            if(selRule->type == ProtocolRule::Line)
                formatBox->setCurrentIndex(formatBox->findData("text"));
            else if(selRule->type == ProtocolRule::JustFloat || selRule->type == ProtocolRule::Binary
                    || selRule->type == ProtocolRule::Modbus || selRule->type == ProtocolRule::Can)
                formatBox->setCurrentIndex(formatBox->findData("hex"));
        }
        else if(sel.isEmpty())
        {
            formatBox->setCurrentIndex(formatBox->findData("auto"));
        }
    };
    updateCanUi();
    connect(ruleBox, QOverload<int>::of(&QComboBox::currentIndexChanged), [&](int)
    {
        updateCanUi();
    });

    lay->addWidget(new QLabel(tr("Input Data:"), &dlg));
    QPlainTextEdit *inputEdit = new QPlainTextEdit(&dlg);
    inputEdit->setObjectName("test_inputEdit");
    inputEdit->setPlaceholderText(tr("Text: 11.1,12.0,13.0   |   HEX: 00 00 80 3F 00 00 00 40 00 00 40 40 00 00 80 7F"));
    inputEdit->setMinimumHeight(96);
    inputEdit->setTabChangesFocus(true);
    lay->addWidget(inputEdit);

    QHBoxLayout *btnRow = new QHBoxLayout;
    btnRow->addStretch();
    QPushButton *parseBtn = new QPushButton(tr("Parse Now"), &dlg);
    parseBtn->setObjectName("test_parseBtn");
    QPushButton *closeBtn = new QPushButton(tr("Close"), &dlg);
    closeBtn->setObjectName("test_closeBtn");
    btnRow->addWidget(parseBtn);
    btnRow->addWidget(closeBtn);
    lay->addLayout(btnRow);

    lay->addWidget(new QLabel(tr("Parse Result"), &dlg));
    QPlainTextEdit *resultEdit = new QPlainTextEdit(&dlg);
    resultEdit->setObjectName("test_resultEdit");
    resultEdit->setReadOnly(true);
    resultEdit->setPlaceholderText(tr("Enter one frame of data and click \"Parse Now\"."));
    lay->addWidget(resultEdit, 1);

    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::reject);

    auto looksLikeHex = [](const QString &raw) -> bool
    {
        const QString s = raw.trimmed();
        if(s.isEmpty())
            return false;
        if(s.contains('{') || s.contains('}') || s.contains('=') || s.contains('.') || s.contains(':'))
            return false;
        const QRegularExpression invalidHex(QStringLiteral("[^0-9A-Fa-f\\s,;xX]"));
        if(s.contains(invalidHex))
            return false;
        QString stripped = s;
        stripped.remove(QRegularExpression(QStringLiteral("0[xX]")));
        stripped.remove(QRegularExpression(QStringLiteral("[\\s,;]")));
        if(stripped.isEmpty() || (stripped.size() % 2) != 0)
            return false;
        // Comma-separated plain decimal values like "12,34,56" are CSV text, not HEX bytes.
        if(s.contains(',') && !s.contains(QRegularExpression(QStringLiteral("[A-Fa-f]")))
           && !s.contains(QStringLiteral("0x"), Qt::CaseInsensitive))
            return false;
        return true;
    };

    auto formatValue = [](const QVariant &v) -> QString
    {
        if(v.type() == QVariant::Double && qIsFinite(v.toDouble()))
            return QString::number(v.toDouble(), 'g', 7);
        return v.toString();
    };

    auto doParse = [&]()
    {
        const QString selectedRule = ruleBox->currentData().toString();
        const QString fmt = formatBox->currentData().toString();

        QJsonObject cfg = m_engine->config();
        const QJsonArray allJsonRules = cfg.value("rules").toArray();
        QJsonArray testArr;
        QVector<ProtocolRule> testRules;
        bool hasCanRule = false;
        for(const QJsonValue &v : allJsonRules)
        {
            const QJsonObject ro = v.toObject();
            const QString rn = ro.value("name").toString();
            if(!selectedRule.isEmpty() && rn != selectedRule)
                continue;
            testArr.append(ro);
        }
        for(const ProtocolRule &r : allRules)
        {
            if(!selectedRule.isEmpty() && r.name != selectedRule)
                continue;
            testRules.append(r);
            if(r.type == ProtocolRule::Can)
                hasCanRule = true;
        }
        cfg["rules"] = testArr;
        cfg["enabled"] = true;

        ProtocolEngine tmp;
        QString err;
        if(!tmp.loadConfig(cfg, &err))
        {
            resultEdit->setPlainText(tr("Invalid protocol config: %1").arg(err));
            return;
        }
        QVector<DecodedFrame> frames;
        QObject::connect(&tmp, &ProtocolEngine::frameDecoded, [&frames](const DecodedFrame &f)
        {
            frames.append(f);
        });

        const QString canText = canIdEdit->text().trimmed();
        const bool canPath = hasCanRule && (!canText.isEmpty() || (selectedRule.isEmpty() == false));
        QByteArray payload;
        bool payloadIsCan = false;

        if(canPath)
        {
            QString idText = canText;
            if(idText.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
                idText = idText.mid(2);
            bool idOk = false;
            const uint canId = idText.toUInt(&idOk, 16);
            QString hex = inputEdit->toPlainText().trimmed();
            hex.remove(QRegularExpression(QStringLiteral("0[xX]")));
            hex.remove(QRegularExpression(QStringLiteral("[\\s,;]")));
            const QRegularExpression hexRe(QStringLiteral("^[0-9A-Fa-f]*$"));
            if(canText.isEmpty() || !idOk || canId > 0x1FFFFFFF)
            {
                resultEdit->setPlainText(tr("Invalid CAN-ID. Enter a hexadecimal ID such as 0x100."));
                return;
            }
            if(hex.isEmpty() || (hex.size() % 2) != 0 || !hexRe.match(hex).hasMatch())
            {
                resultEdit->setPlainText(tr("Invalid HEX input. Use pairs like \"AA 55 01 02\" or \"AA550102\"."));
                return;
            }
            payload = QByteArray::fromHex(hex.toLatin1());
            CanFrame frame;
            frame.id = canId;
            frame.extended = extBox->isChecked();
            frame.fd = payload.size() > 8;
            frame.data = payload;
            frame.timestamp = QDateTime::currentMSecsSinceEpoch();
            tmp.feedCanFrame(frame);
            payloadIsCan = true;
        }
        else
        {
            const QString rawText = inputEdit->toPlainText();
            if(rawText.trimmed().isEmpty())
            {
                resultEdit->setPlainText(tr("Input data cannot be empty."));
                return;
            }
            bool hexMode = (fmt == QStringLiteral("hex"));
            if(fmt == QStringLiteral("auto"))
                hexMode = looksLikeHex(rawText);
            if(hexMode)
            {
                QString hex = rawText.trimmed();
                hex.remove(QRegularExpression(QStringLiteral("0[xX]")));
                hex.remove(QRegularExpression(QStringLiteral("[\\s,;]")));
                if(hex.isEmpty() || (hex.size() % 2) != 0
                   || !QRegularExpression(QStringLiteral("^[0-9A-Fa-f]+$")).match(hex).hasMatch())
                {
                    resultEdit->setPlainText(tr("Invalid HEX input. Use pairs like \"AA 55 01 02\" or \"AA550102\"."));
                    return;
                }
                payload = QByteArray::fromHex(hex.toLatin1());
            }
            else
            {
                QString text = rawText;
                if(!text.endsWith(QLatin1Char('\n')))
                    text += QLatin1Char('\n');
                payload = text.toUtf8();
            }
            tmp.feedBytes(payload);
        }

        QStringList out;
        if(frames.isEmpty())
        {
            out << tr("Parse failed: no complete frame matched.");
            const QString desc = describeRuleList(testRules);
            if(!desc.isEmpty())
            {
                out << QString();
                out << tr("Expected formats:");
                out << desc;
            }
            if(!payloadIsCan)
            {
                for(const ProtocolRule &r : testRules)
                {
                    if(r.type != ProtocolRule::Binary || r.header.isEmpty())
                        continue;
                    if(payload.indexOf(r.header) >= 0)
                    {
                        out << QString();
                        out << tr("Header of rule \"%1\" was found, but the frame length or checksum did not match. Check the fixed segments (header / length / checksum range) in \"Fields...\".").arg(r.name);
                        break;
                    }
                }
            }
            if(!payload.isEmpty())
            {
                out << QString();
                out << tr("Input (HEX): %1")
                           .arg(QString::fromLatin1(payload.left(48).toHex(' ')).toUpper().trimmed());
                if(!payloadIsCan && fmt != QStringLiteral("hex"))
                    out << tr("Input (text): %1")
                               .arg(QString::fromUtf8(payload.left(96)).replace('\n', QStringLiteral("\\n")).replace('\r', QStringLiteral("\\r")));
            }
            resultEdit->setPlainText(out.join(QLatin1Char('\n')));
            return;
        }

        int okCount = 0;
        for(const DecodedFrame &f : frames)
            if(f.ok)
                ++okCount;
        out << tr("Parsed %1 frame(s): %2 succeeded, %3 failed.")
                   .arg(frames.size()).arg(okCount).arg(frames.size() - okCount);
        int frameNo = 1;
        for(const DecodedFrame &f : frames)
        {
            out << QString();
            out << tr("Frame %1: rule %2 (%3)").arg(frameNo++).arg(f.ruleName, f.ruleType);
            if(!f.ok && !f.error.isEmpty())
                out << QStringLiteral("  ") + tr("Decode error: %1").arg(f.error);
            QStringList keys = f.fieldOrder;
            if(keys.isEmpty())
                keys = f.fields.keys();
            for(const QString &k : keys)
            {
                if(k.endsWith(QStringLiteral("_unit")))
                    continue;
                const QVariant v = f.fields.value(k);
                if(!v.isValid())
                    continue;
                QString line = QStringLiteral("  %1 = %2").arg(k, formatValue(v));
                const QString unit = f.fields.value(k + QStringLiteral("_unit")).toString();
                if(!unit.isEmpty())
                    line += QLatin1Char(' ') + unit;
                out << line;
            }
        }
        resultEdit->setPlainText(out.join(QLatin1Char('\n')));
    };
    connect(parseBtn, &QPushButton::clicked, doParse);

    dlg.exec();
}

void ProtocolTab::on_proto_newButton_clicked()
{
    const QStringList templates = {
        tr("Binary Frame"), tr("CAN Frame"), tr("Text Line"), tr("Modbus RTU"), tr("JustFloat")
    };
    bool ok = false;
    QString tmpl = QInputDialog::getItem(this, tr("New Protocol Config"), tr("Template:"), templates, 0, false, &ok);
    if(!ok)
        return;
    QString ruleName = QInputDialog::getText(this, tr("New Protocol Config"), tr("Rule name:"), QLineEdit::Normal, "NewRule", &ok);
    if(!ok)
        return;
    ruleName = ruleName.trimmed();
    if(ruleName.isEmpty())
        ruleName = "NewRule";

    QJsonObject rule;
    rule["name"] = ruleName;
    rule["direction"] = "both";
    QJsonArray fields;

    auto addField = [&](const QString &name, const QString &type, int offset, const QString &endian = "big")
    {
        QJsonObject f;
        f["name"] = name;
        f["type"] = type;
        f["offset"] = offset;
        f["endian"] = endian;
        fields.append(f);
    };

    int idx = templates.indexOf(tmpl);
    if(idx == 0)
    {
        rule["type"] = "binary";
        QJsonObject framing;
        framing["header"] = "AA55";
        QJsonObject len;
        len["enabled"] = true;
        len["offset"] = 2;
        len["size"] = 1;
        len["endian"] = "big";
        len["includesChecksum"] = true;
        framing["length"] = len;
        rule["framing"] = framing;
        // Field offsets are frame-relative: AA 55 + length byte, so data starts at byte 3.
        addField("value", "uint16", 3, "little");
    }
    else if(idx == 1)
    {
        rule["type"] = "can";
        rule["canId"] = "0x100";
        rule["canIdMask"] = "0x7FF";
        rule["extended"] = false;
        rule["matchCanType"] = true;
        addField("signal0", "uint8", 0);
    }
    else if(idx == 2)
    {
        rule["type"] = "line";
        rule["delimiter"] = "\n";
        rule["format"] = "csv";
        rule["separator"] = ",";
        addField("ch0", "double", 0);
        addField("ch1", "double", 0);
        addField("ch2", "double", 0);
    }
    else if(idx == 3)
    {
        rule["type"] = "modbus";
        rule["slave"] = 1;
        rule["function"] = 3;
        addField("address", "uint16", 0);
        addField("count", "uint16", 2);
    }
    else
    {
        rule["type"] = "justfloat";
        rule["tail"] = "0000807F";
        for(int i = 0; i < 4; ++i)
            addField(QString("ch%1").arg(i), "float", 0);
    }
    rule["fields"] = fields;

    QJsonObject cfg;
    cfg["name"] = ruleName;
    cfg["enabled"] = true;
    QJsonArray rules;
    rules.append(rule);
    cfg["rules"] = rules;
    loadConfig(cfg);
    m_logTimer->stop();
    m_pendingLog.clear();
    ui->proto_logTable->setRowCount(0);
}

void ProtocolTab::on_proto_clearLogButton_clicked()
{
    m_pendingLog.clear();
    m_logFrames.clear();
    ui->proto_logTable->setRowCount(0);
    m_bytesSinceReset = 0;
    m_framesSinceReset = 0;
    m_previewBuf.clear();
    m_canRawHistory.clear();
    m_canFramesSinceReset = 0;
    m_hasLastCanFrame = false;
    if(m_statusTimer)
        m_statusTimer->stop();
    updateParseStatus();
}

void ProtocolTab::on_proto_reparseButton_clicked()
{
    reparseReceivedData();
}

void ProtocolTab::on_proto_ruleBox_currentTextChanged(const QString& text)
{
    Q_UNUSED(text)
    refreshFieldTable();
}

void ProtocolTab::on_proto_sendButton_clicked()
{
    if(!m_engine || !m_engine->isEnabled())
    {
        QMessageBox::information(this, tr("Info"), tr("Enable protocol parsing first."));
        return;
    }
    QString rule = ui->proto_ruleBox->currentText();
    if(rule.isEmpty())
        return;
    QVariantMap values;
    for(int row = 0; row < ui->proto_fieldTable->rowCount(); ++row)
    {
        QTableWidgetItem *nameItem = ui->proto_fieldTable->item(row, 0);
        QTableWidgetItem *valItem = ui->proto_fieldTable->item(row, 1);
        if(!nameItem || !valItem) continue;
        if(!(valItem->flags() & Qt::ItemIsEditable)) continue; // fixed frame segments
        QString name = nameItem->text();
        int paren = name.indexOf('(');
        if(paren > 0) name = name.left(paren).trimmed();
        QString val = valItem->text().trimmed();
        if(val.isEmpty()) continue;
        if(name == "canId")
        {
            bool ok = false;
            values[name] = val.toUInt(&ok, 0);
        }
        else
        {
            bool ok = false;
            double d = val.toDouble(&ok);
            values[name] = (ok ? QVariant(d) : QVariant(val));
        }
    }
    emit sendFrameRequest(rule, values);
}

void ProtocolTab::appendLog(const DecodedFrame& frame)
{
    m_logFrames.append(frame);
    if(m_logFrames.size() > 500)
        m_logFrames.remove(0, m_logFrames.size() - 500);
    if(!logRuleMatches(frame))
        return;
    appendLogRow(frame);
}

void ProtocolTab::appendLogRow(const DecodedFrame& frame)
{
    if(ui->proto_logTable->rowCount() >= 500)
        ui->proto_logTable->removeRow(0);
    int row = ui->proto_logTable->rowCount();
    ui->proto_logTable->insertRow(row);
    QString time = QDateTime::fromMSecsSinceEpoch(frame.timestamp).toString("HH:mm:ss.zzz");
    ui->proto_logTable->setItem(row, 0, new QTableWidgetItem(time));
    ui->proto_logTable->setItem(row, 1, new QTableWidgetItem(frame.ruleType + (frame.ok ? "" : "!")));
    ui->proto_logTable->setItem(row, 2, new QTableWidgetItem(frame.ruleName));
    QStringList parts;
    for(auto it = frame.fields.constBegin(); it != frame.fields.constEnd(); ++it)
    {
        if(it.key().endsWith("_unit")) continue;
        const QVariant val = it.value();
        QString text;
        if(val.type() == QVariant::Double && qIsFinite(val.toDouble()))
            text = QString::number(val.toDouble(), 'g', 7);
        else
            text = val.toString();
        parts << (it.key() + "=" + text);
    }
    QString desc = parts.join("  ");
    if(frame.ruleType == "can")
        desc = QString("ID=0x%1 len=%2  ").arg(frame.canFrame.id, 3, 16, QLatin1Char('0')).arg(frame.raw.size()) + desc;
    if(!frame.ok)
        desc += " [" + frame.error + "]";
    ui->proto_logTable->setItem(row, 3, new QTableWidgetItem(desc));
}

void ProtocolTab::onCanFrameReceived(const CanFrame& frame)
{
    m_canRawHistory.append(frame);
    if(m_canRawHistory.size() > 500)
        m_canRawHistory.remove(0, m_canRawHistory.size() - 500);
    ++m_canFramesSinceReset;
    m_lastCanFrame = frame;
    m_hasLastCanFrame = true;
    m_bytesSinceReset += frame.data.size();
    if(m_statusTimer && !m_statusTimer->isActive())
        m_statusTimer->start();
}

void ProtocolTab::onFrameDecoded(const DecodedFrame& frame)
{
    m_pendingLog.append(frame);
    if(m_pendingLog.size() > 500)
        m_pendingLog.remove(0, m_pendingLog.size() - 500);
    ++m_framesSinceReset;
    if(!m_logTimer->isActive())
        m_logTimer->start();
    if(m_statusTimer && !m_statusTimer->isActive())
        m_statusTimer->start();
}

void ProtocolTab::flushLog()
{
    if(m_pendingLog.isEmpty())
        return;
    const int count = qMin(m_pendingLog.size(), 150);
    for(int i = 0; i < count; ++i)
        appendLog(m_pendingLog.at(i));
    if(count < m_pendingLog.size())
    {
        m_pendingLog.remove(0, count);
        m_logTimer->start();
    }
    else
        m_pendingLog.clear();
    ui->proto_logTable->scrollToBottom();
}
