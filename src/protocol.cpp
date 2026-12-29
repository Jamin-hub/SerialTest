#include "protocol.h"

#include <algorithm>
#include <cstring>
#include <QtEndian>

#include <QJsonArray>
#include <QJsonDocument>
#include <QDateTime>
#include <QDebug>
#include <QtEndian>
#include <QtMath>
#include <QRegularExpression>

#include <cstring>
#include <cmath>

namespace
{
quint16 crc16Modbus(const QByteArray &data)
{
    quint16 crc = 0xFFFF;
    for(int i = 0; i < data.size(); ++i)
    {
        crc ^= static_cast<quint8>(data.at(i));
        for(int b = 0; b < 8; ++b)
            crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : (crc >> 1);
    }
    return crc;
}

quint16 crc16Ccitt(const QByteArray &data)
{
    quint16 crc = 0xFFFF;
    for(int i = 0; i < data.size(); ++i)
    {
        crc ^= (static_cast<quint16>(static_cast<quint8>(data.at(i))) << 8);
        for(int b = 0; b < 8; ++b)
            crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : (crc << 1);
    }
    return crc;
}

quint8 crc8Smbus(const QByteArray &data)
{
    quint8 crc = 0;
    for(int i = 0; i < data.size(); ++i)
    {
        crc ^= static_cast<quint8>(data.at(i));
        for(int b = 0; b < 8; ++b)
            crc = (crc & 0x80) ? (crc << 1) ^ 0x07 : (crc << 1);
    }
    return crc;
}

quint8 crc8Maxim(const QByteArray &data)
{
    // CRC-8/MAXIM (Dallas/1-Wire): poly 0x31 reflected (0x8C), init 0x00
    quint8 crc = 0;
    for(int i = 0; i < data.size(); ++i)
    {
        crc ^= static_cast<quint8>(data.at(i));
        for(int b = 0; b < 8; ++b)
            crc = (crc & 0x01) ? static_cast<quint8>((crc >> 1) ^ 0x8C) : static_cast<quint8>(crc >> 1);
    }
    return crc;
}

quint16 crc16Xmodem(const QByteArray &data)
{
    // CRC-16/XMODEM: poly 0x1021, init 0x0000
    quint16 crc = 0;
    for(int i = 0; i < data.size(); ++i)
    {
        crc ^= (static_cast<quint16>(static_cast<quint8>(data.at(i))) << 8);
        for(int b = 0; b < 8; ++b)
            crc = (crc & 0x8000) ? static_cast<quint16>((crc << 1) ^ 0x1021) : static_cast<quint16>(crc << 1);
    }
    return crc;
}

quint16 crc16Arc(const QByteArray &data)
{
    // CRC-16/ARC (IBM): poly 0xA001 reflected, init 0x0000
    quint16 crc = 0;
    for(int i = 0; i < data.size(); ++i)
    {
        crc ^= static_cast<quint8>(data.at(i));
        for(int b = 0; b < 8; ++b)
            crc = (crc & 1) ? static_cast<quint16>((crc >> 1) ^ 0xA001) : static_cast<quint16>(crc >> 1);
    }
    return crc;
}

quint8 lrc8(const QByteArray &data)
{
    // LRC: two's complement of the 8-bit sum of all bytes
    quint8 sum = 0;
    for(int i = 0; i < data.size(); ++i)
        sum = static_cast<quint8>(sum + static_cast<quint8>(data.at(i)));
    return static_cast<quint8>(0u - sum);
}

quint32 crc32Standard(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFFu;
    for(int i = 0; i < data.size(); ++i)
    {
        crc ^= static_cast<quint8>(data.at(i));
        for(int b = 0; b < 8; ++b)
            crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320u : (crc >> 1);
    }
    return crc ^ 0xFFFFFFFFu;
}

quint64 doubleToRaw(double v)
{
    quint64 raw = 0;
    std::memcpy(&raw, &v, sizeof(raw));
    return raw;
}

double rawToDouble(quint64 raw)
{
    double v = 0;
    std::memcpy(&v, &raw, sizeof(v));
    return v;
}

void resizeZero(QByteArray *ba, int size)
{
    if(!ba || size <= ba->size())
        return;
    int old = ba->size();
    ba->resize(size);
    for(int i = old; i < size; ++i)
        (*ba)[i] = '\0';
}

bool parseInt64(const QVariant &v, quint64 *out)
{
    bool ok = false;
    if(v.type() == QVariant::Bool)
    {
        *out = v.toBool() ? 1 : 0;
        return true;
    }
    if(v.type() == QVariant::Double || v.type() == QVariant::String)
    {
        double d = v.toDouble(&ok);
        if(!ok)
            return false;
        *out = static_cast<quint64>(qRound64(d));
        return true;
    }
    qlonglong ll = v.toLongLong(&ok);
    if(ok)
    {
        *out = static_cast<quint64>(ll);
        return true;
    }
    qulonglong ul = v.toULongLong(&ok);
    if(ok)
        *out = ul;
    return ok;
}

QString typeToString(ProtocolRule::Type t)
{
    switch(t)
    {
    case ProtocolRule::Binary: return QStringLiteral("binary");
    case ProtocolRule::Can: return QStringLiteral("can");
    case ProtocolRule::Line: return QStringLiteral("line");
    case ProtocolRule::Modbus: return QStringLiteral("modbus");
    case ProtocolRule::JustFloat: return QStringLiteral("justfloat");
    }
    return QStringLiteral("binary");
}

ProtocolRule::Type typeFromString(const QString &s)
{
    QString t = s.trimmed().toLower();
    if(t == "can") return ProtocolRule::Can;
    if(t == "line" || t == "text" || t == "json") return ProtocolRule::Line;
    if(t == "modbus" || t == "modbus-rtu" || t == "modbusrtu") return ProtocolRule::Modbus;
    if(t == "justfloat" || t == "just_float" || t == "vofa-justfloat") return ProtocolRule::JustFloat;
    return ProtocolRule::Binary;
}

quint32 parseHexOrDec(const QJsonValue &v, quint32 def = 0)
{
    if(v.isString())
    {
        QString s = v.toString().trimmed();
        bool ok = false;
        quint32 val = s.toUInt(&ok, 0);
        return ok ? val : def;
    }
    if(v.isDouble())
        return static_cast<quint32>(v.toInt(def));
    return def;
}

} // namespace

QDebug operator<<(QDebug dbg, const CanFrame &frame)
{
    QDebugStateSaver saver(dbg);
    dbg.nospace() << "CanFrame(id=0x" << QString::number(frame.id, 16)
                  << (frame.extended ? ",ext" : ",std")
                  << (frame.fd ? ",FD" : "")
                  << ",data=" << frame.data.toHex().toUpper() << ")";
    return dbg;
}

ChecksumType ProtocolEngine::checksumFromString(const QString &s)
{
    QString t = s.trimmed().toLower();
    t.remove('-');
    t.remove('_');
    t.remove(' ');
    t.remove('/');
    if(t.isEmpty() || t == "none") return ChecksumType::None;
    if(t == "xor" || t == "bcc") return ChecksumType::Xor;
    if(t == "sum8" || t == "sum") return ChecksumType::Sum8;
    if(t == "sum16be") return ChecksumType::Sum16BE;
    if(t == "sum16le" || t == "sum16") return ChecksumType::Sum16LE;
    if(t == "lrc") return ChecksumType::Lrc;
    if(t == "crc8" || t == "crc8smbus") return ChecksumType::Crc8;
    if(t == "crc8maxim" || t == "maxim" || t == "crc8dallas" || t == "dallas") return ChecksumType::Crc8Maxim;
    if(t == "crc16modbus" || t == "modbus") return ChecksumType::Crc16Modbus;
    if(t == "crc16ccitt" || t == "crc16" || t == "ccitt" || t == "crc16ccittfalse") return ChecksumType::Crc16Ccitt;
    if(t == "crc16xmodem" || t == "xmodem") return ChecksumType::Crc16Xmodem;
    if(t == "crc16arc" || t == "arc" || t == "crc16ibm" || t == "ibm") return ChecksumType::Crc16Arc;
    if(t == "crc32") return ChecksumType::Crc32;
    return ChecksumType::None;
}

QString ProtocolEngine::checksumToString(ChecksumType t)
{
    switch(t)
    {
    case ChecksumType::Xor: return QStringLiteral("xor");
    case ChecksumType::Sum8: return QStringLiteral("sum8");
    case ChecksumType::Sum16BE: return QStringLiteral("sum16be");
    case ChecksumType::Sum16LE: return QStringLiteral("sum16le");
    case ChecksumType::Lrc: return QStringLiteral("lrc");
    case ChecksumType::Crc8: return QStringLiteral("crc8");
    case ChecksumType::Crc8Maxim: return QStringLiteral("crc8-maxim");
    case ChecksumType::Crc16Modbus: return QStringLiteral("crc16-modbus");
    case ChecksumType::Crc16Ccitt: return QStringLiteral("crc16-ccitt");
    case ChecksumType::Crc16Xmodem: return QStringLiteral("crc16-xmodem");
    case ChecksumType::Crc16Arc: return QStringLiteral("crc16-arc");
    case ChecksumType::Crc32: return QStringLiteral("crc32");
    default: return QStringLiteral("none");
    }
}

QString ProtocolEngine::checksumDisplayName(ChecksumType t)
{
    switch(t)
    {
    case ChecksumType::Xor: return QStringLiteral("XOR");
    case ChecksumType::Sum8: return QStringLiteral("SUM8");
    case ChecksumType::Sum16BE: return QStringLiteral("SUM16 (BE)");
    case ChecksumType::Sum16LE: return QStringLiteral("SUM16 (LE)");
    case ChecksumType::Lrc: return QStringLiteral("LRC");
    case ChecksumType::Crc8: return QStringLiteral("CRC8 (0x07)");
    case ChecksumType::Crc8Maxim: return QStringLiteral("CRC8/MAXIM (0x31)");
    case ChecksumType::Crc16Modbus: return QStringLiteral("CRC16/MODBUS");
    case ChecksumType::Crc16Ccitt: return QStringLiteral("CRC16/CCITT-FALSE");
    case ChecksumType::Crc16Xmodem: return QStringLiteral("CRC16/XMODEM");
    case ChecksumType::Crc16Arc: return QStringLiteral("CRC16/ARC");
    case ChecksumType::Crc32: return QStringLiteral("CRC32");
    default: return QStringLiteral("None");
    }
}

int ProtocolEngine::checksumSize(ChecksumType t)
{
    switch(t)
    {
    case ChecksumType::None: return 0;
    case ChecksumType::Xor:
    case ChecksumType::Sum8:
    case ChecksumType::Lrc:
    case ChecksumType::Crc8:
    case ChecksumType::Crc8Maxim: return 1;
    case ChecksumType::Sum16BE:
    case ChecksumType::Sum16LE:
    case ChecksumType::Crc16Modbus:
    case ChecksumType::Crc16Ccitt:
    case ChecksumType::Crc16Xmodem:
    case ChecksumType::Crc16Arc: return 2;
    case ChecksumType::Crc32: return 4;
    }
    return 0;
}

QByteArray ProtocolEngine::computeChecksum(ChecksumType t, const QByteArray &data, const QString &endian)
{
    bool little = endian.compare("little", Qt::CaseInsensitive) == 0;
    QByteArray res;
    switch(t)
    {
    case ChecksumType::Xor:
    {
        quint8 v = 0;
        for(int i = 0; i < data.size(); ++i)
            v ^= static_cast<quint8>(data.at(i));
        res.append(static_cast<char>(v));
        break;
    }
    case ChecksumType::Sum8:
    {
        quint8 v = 0;
        for(int i = 0; i < data.size(); ++i)
            v = static_cast<quint8>(v + static_cast<quint8>(data.at(i)));
        res.append(static_cast<char>(v));
        break;
    }
    case ChecksumType::Sum16BE:
    case ChecksumType::Sum16LE:
    {
        quint16 v = 0;
        for(int i = 0; i < data.size(); ++i)
            v = static_cast<quint16>(v + static_cast<quint8>(data.at(i)));
        if(little || t == ChecksumType::Sum16LE)
            res.append(static_cast<char>(v & 0xFF)).append(static_cast<char>((v >> 8) & 0xFF));
        else
            res.append(static_cast<char>((v >> 8) & 0xFF)).append(static_cast<char>(v & 0xFF));
        break;
    }
    case ChecksumType::Lrc:
        res.append(static_cast<char>(lrc8(data)));
        break;
    case ChecksumType::Crc8:
        res.append(static_cast<char>(crc8Smbus(data)));
        break;
    case ChecksumType::Crc8Maxim:
        res.append(static_cast<char>(crc8Maxim(data)));
        break;
    case ChecksumType::Crc16Modbus:
    {
        quint16 v = crc16Modbus(data);
        if(little)
            res.append(static_cast<char>(v & 0xFF)).append(static_cast<char>((v >> 8) & 0xFF));
        else
            res.append(static_cast<char>((v >> 8) & 0xFF)).append(static_cast<char>(v & 0xFF));
        break;
    }
    case ChecksumType::Crc16Ccitt:
    {
        quint16 v = crc16Ccitt(data);
        if(little)
            res.append(static_cast<char>(v & 0xFF)).append(static_cast<char>((v >> 8) & 0xFF));
        else
            res.append(static_cast<char>((v >> 8) & 0xFF)).append(static_cast<char>(v & 0xFF));
        break;
    }
    case ChecksumType::Crc16Xmodem:
    {
        quint16 v = crc16Xmodem(data);
        if(little)
            res.append(static_cast<char>(v & 0xFF)).append(static_cast<char>((v >> 8) & 0xFF));
        else
            res.append(static_cast<char>((v >> 8) & 0xFF)).append(static_cast<char>(v & 0xFF));
        break;
    }
    case ChecksumType::Crc16Arc:
    {
        quint16 v = crc16Arc(data);
        if(little)
            res.append(static_cast<char>(v & 0xFF)).append(static_cast<char>((v >> 8) & 0xFF));
        else
            res.append(static_cast<char>((v >> 8) & 0xFF)).append(static_cast<char>(v & 0xFF));
        break;
    }
    case ChecksumType::Crc32:
    {
        quint32 v = crc32Standard(data);
        if(little)
        {
            for(int i = 0; i < 4; ++i)
                res.append(static_cast<char>((v >> (8 * i)) & 0xFF));
        }
        else
        {
            for(int i = 3; i >= 0; --i)
                res.append(static_cast<char>((v >> (8 * i)) & 0xFF));
        }
        break;
    }
    default: break;
    }
    return res;
}

int ProtocolEngine::fieldBitSize(const QString &type)
{
    QString t = type.trimmed().toLower();
    if(t == "bool" || t == "bit") return 1;
    if(t == "uint8" || t == "int8" || t == "u8" || t == "i8") return 8;
    if(t == "uint16" || t == "int16" || t == "u16" || t == "i16") return 16;
    if(t == "uint32" || t == "int32" || t == "float" || t == "u32" || t == "i32") return 32;
    if(t == "uint64" || t == "int64" || t == "double" || t == "u64" || t == "i64") return 64;
    return -1;
}

bool ProtocolEngine::extractBits(const QByteArray &data, int bitStart, int bitLen, bool bigEndian, quint64 *out)
{
    if(!out || bitStart < 0 || bitLen <= 0 || bitLen > 64)
        return false;
    quint64 value = 0;
    for(int i = 0; i < bitLen; ++i)
    {
        int bitPos = bitStart + i;
        int byteIdx = bitPos / 8;
        if(byteIdx >= data.size())
            return false;
        int bitInByte = bigEndian ? (7 - (bitPos % 8)) : (bitPos % 8);
        quint64 bit = (static_cast<quint8>(data.at(byteIdx)) >> bitInByte) & 1ULL;
        if(bigEndian)
            value = (value << 1) | bit;
        else
            value |= (bit << i);
    }
    *out = value;
    return true;
}

void ProtocolEngine::insertBits(QByteArray *data, int bitStart, int bitLen, bool bigEndian, quint64 value)
{
    if(!data || bitStart < 0 || bitLen <= 0 || bitLen > 64)
        return;
    for(int i = 0; i < bitLen; ++i)
    {
        int bitPos = bitStart + i;
        int byteIdx = bitPos / 8;
        if(byteIdx >= data->size())
            resizeZero(data, byteIdx + 1);
        int bitInByte = bigEndian ? (7 - (bitPos % 8)) : (bitPos % 8);
        quint64 shift = bigEndian ? static_cast<quint64>(bitLen - 1 - i) : static_cast<quint64>(i);
        quint64 bit = (value >> shift) & 1ULL;
        quint8 byte = static_cast<quint8>(data->at(byteIdx));
        if(bit)
            byte |= static_cast<quint8>(1U << bitInByte);
        else
            byte &= static_cast<quint8>(~(1U << bitInByte));
        (*data)[byteIdx] = static_cast<char>(byte);
    }
}

QVariant ProtocolEngine::decodeField(const ProtocolField &f, const QByteArray &payload, bool *ok)
{
    if(ok) *ok = false;
    QString t = f.type.trimmed().toLower();
    bool big = f.endian.compare("little", Qt::CaseInsensitive) != 0;
    int bitStart = (f.bitOffset >= 0) ? f.bitOffset : f.offset * 8;
    int bits = f.bits > 0 ? f.bits : fieldBitSize(t);
    if(bits <= 0)
    {
        // string / hex: read bytes at offset
        int byteLen = f.bits > 0 ? f.bits : (payload.size() - f.offset);
        if(f.offset < 0 || f.offset + byteLen > payload.size())
            return QVariant();
        QByteArray chunk = payload.mid(f.offset, byteLen);
        if(ok) *ok = true;
        if(t == "hex")
            return QString::fromLatin1(chunk.toHex().toUpper());
        return QString::fromUtf8(chunk);
    }
    if(bits > 64)
        return QVariant();

    quint64 raw = 0;
    if(!extractBits(payload, bitStart, bits, big, &raw))
        return QVariant();

    // sign extension for signed integer types
    bool isSigned = (t == "int8" || t == "int16" || t == "int32" || t == "int64" || t == "i8" || t == "i16" || t == "i32" || t == "i64");
    bool isFloat = (t == "float" || t == "double");
    if(isSigned && bits < 64 && (raw & (1ULL << (bits - 1))))
        raw |= (~0ULL << bits);

    double physical = 0;
    if(t == "float" && bits == 32)
        physical = static_cast<double>(rawToDouble((raw & 0xFFFFFFFFULL) << 32));
    else if(t == "double" && bits == 64)
        physical = rawToDouble(raw);
    else if(isSigned)
        physical = static_cast<double>(static_cast<qint64>(raw));
    else
        physical = static_cast<double>(raw);

    // Float/double raw bits are not affected by scale/bias
    if(!isFloat)
        physical = physical * f.scale + f.bias;

    if(ok) *ok = true;
    if(t == "bool" || t == "bit")
        return QVariant(physical != 0);
    if(isFloat)
        return QVariant(physical);
    if(isSigned)
        return QVariant(static_cast<qlonglong>(qRound64(physical)));
    return QVariant(physical);
}

bool ProtocolEngine::encodeField(const ProtocolField &f, const QVariant &value, QByteArray *payload, QString *error)
{
    if(!payload)
        return false;
    QString t = f.type.trimmed().toLower();
    bool big = f.endian.compare("little", Qt::CaseInsensitive) != 0;
    int bitStart = (f.bitOffset >= 0) ? f.bitOffset : f.offset * 8;
    int bits = f.bits > 0 ? f.bits : fieldBitSize(t);

    if(bits <= 0)
    {
        QByteArray bytes;
        if(t == "hex")
            bytes = QByteArray::fromHex(value.toString().toLatin1());
        else
            bytes = value.toByteArray();
        int pos = f.offset;
        if(pos < 0)
        {
            if(error) *error = QObject::tr("Invalid string field offset: %1").arg(f.name);
            return false;
        }
        if(pos + bytes.size() > payload->size())
            resizeZero(payload, pos + bytes.size());
        std::memcpy(payload->data() + pos, bytes.constData(), bytes.size());
        return true;
    }
    if(bits > 64)
    {
        if(error) *error = QObject::tr("Field %1 is too wide (%2 bits)").arg(f.name).arg(bits);
        return false;
    }

    quint64 raw = 0;
    if(t == "float" || t == "double")
    {
        double d = value.toDouble();
        quint64 bitsRaw = (t == "float") ? (static_cast<quint64>(static_cast<quint32>(doubleToRaw(static_cast<double>(value.toFloat()))))) : doubleToRaw(d);
        raw = bitsRaw;
    }
    else
    {
        double physical = value.toDouble();
        double unscaled = (f.scale != 0) ? ((physical - f.bias) / f.scale) : physical;
        if(f.scale != 0 && std::fabs(unscaled - std::round(unscaled)) > 1e-6)
            qDebug() << "Protocol encode: field" << f.name << "lost precision:" << unscaled;
        raw = static_cast<quint64>(qRound64(unscaled));
    }
    if(t == "bool" || t == "bit")
        raw = raw ? 1 : 0;
    insertBits(payload, bitStart, bits, big, raw);
    return true;
}

ProtocolEngine::ProtocolEngine(QObject *parent)
    : QObject(parent)
{
}

void ProtocolEngine::setEnabled(bool enabled)
{
    if(m_enabled == enabled)
        return;
    m_enabled = enabled;
    resetBuffers();
    emit configChanged();
}

void ProtocolEngine::clearConfig()
{
    m_config = QJsonObject();
    m_rules.clear();
    resetBuffers();
    m_enabled = false;
    emit configChanged();
}

void ProtocolEngine::resetBuffers()
{
    m_binaryBuf.clear();
    m_lineBuf.clear();
    m_justFloatBuf.clear();
}

QStringList ProtocolEngine::ruleNames() const
{
    QStringList names;
    for(const auto &r : m_rules)
        names << r.name;
    return names;
}

QStringList ProtocolEngine::fieldNames(const QString &ruleName) const
{
    ProtocolRule rule;
    if(!findRule(ruleName, &rule))
        return QStringList();
    QStringList names;
    for(const auto &f : rule.fields)
        names << f.name;
    return names;
}

bool ProtocolEngine::findRule(const QString &name, ProtocolRule *out) const
{
    for(const auto &r : m_rules)
    {
        if(r.name == name)
        {
            if(out) *out = r;
            return true;
        }
    }
    return false;
}

bool ProtocolEngine::parseRule(const QJsonObject &obj, ProtocolRule *rule, QString *error) const
{
    if(!rule)
        return false;
    rule->name = obj.value("name").toString();
    if(rule->name.isEmpty())
    {
        if(error) *error = tr("Rule has no name");
        return false;
    }
    rule->type = typeFromString(obj.value("type").toString("binary"));
    rule->direction = obj.value("direction").toString("both").toLower();

    QJsonObject framing = obj.value("framing").toObject();
    QJsonObject chk = obj.value("checksum").toObject();
    if(chk.isEmpty() && obj.contains("checksum") && obj.value("checksum").isString())
        chk["type"] = obj.value("checksum");

    rule->header = QByteArray::fromHex(framing.value("header").toString().toLatin1());
    rule->footer = QByteArray::fromHex(framing.value("footer").toString().toLatin1());
    QJsonObject lenObj = framing.value("length").toObject();
    rule->hasLength = !lenObj.isEmpty() && lenObj.value("enabled").toBool(true);
    rule->lengthOffset = lenObj.value("offset").toInt(2);
    rule->lengthSize = lenObj.value("size").toInt(1);
    rule->lengthEndian = lenObj.value("endian").toString("big");
    rule->lengthIncludesHeader = lenObj.value("includesHeader").toBool(false);
    rule->lengthIncludesChecksum = lenObj.value("includesChecksum").toBool(true);
    rule->lengthExtra = lenObj.value("extra").toInt(0);
    rule->fixedFrameLength = framing.value("fixedLength").toInt(0);
    rule->payloadLength = framing.value("payloadLength").toInt(0);
    rule->checksum = checksumFromString(chk.value("type").toString("none"));
    rule->checksumOffset = chk.value("offset").toInt(-1);
    rule->checksumEndian = chk.value("endian").toString("little");
    rule->checksumStart = chk.value("start").toInt(0);
    rule->checksumEnd = chk.value("end").toInt(-1);

    // CAN specific
    rule->canId = parseHexOrDec(obj.value("canId"), 0);
    rule->canIdMask = parseHexOrDec(obj.value("canIdMask"), 0x1FFFFFFF);
    rule->canExtended = obj.value("extended").toBool(false);
    rule->matchCanType = obj.value("matchCanType").toBool(false);

    // Line specific
    QString delim = obj.value("delimiter").toString("\\n");
    if(delim == "\\r\\n")
        rule->delimiter = "\r\n";
    else if(delim == "\\n")
        rule->delimiter = "\n";
    else if(delim == "\\r")
        rule->delimiter = "\r";
    else
        rule->delimiter = delim.toUtf8();
    rule->lineFormat = obj.value("format").toString("json").toLower();
    rule->separator = obj.value("separator").toString(",");

    // JustFloat specific
    if(obj.contains("tail"))
        rule->justFloatTail = QByteArray::fromHex(obj.value("tail").toString("0000807F").toLatin1());
    else
        rule->justFloatTail = QByteArray::fromHex("0000807F");

    // Modbus specific
    rule->slave = parseHexOrDec(obj.value("slave"), 0);
    rule->function = parseHexOrDec(obj.value("function"), 0);
    rule->registerBase = obj.value("registerBase").toInt(0);

    QJsonArray fields = obj.value("fields").toArray();
    for(const auto &fv : fields)
    {
        QJsonObject fo = fv.toObject();
        ProtocolField f;
        f.name = fo.value("name").toString();
        if(f.name.isEmpty())
            continue;
        f.type = fo.value("type").toString("uint16");
        f.offset = fo.value("offset").toInt(0);
        f.bitOffset = fo.value("bitOffset").toInt(-1);
        f.bits = fo.value("bits").toInt(-1);
        f.endian = fo.value("endian").toString("big");
        f.scale = fo.value("scale").toDouble(1.0);
        f.bias = fo.value("bias").toDouble(0.0);
        f.unit = fo.value("unit").toString();
        f.key = fo.value("key").toString(f.name);
        rule->fields.append(f);
    }
    return true;
}

QJsonObject ProtocolEngine::saveRule(const ProtocolRule &rule) const
{
    QJsonObject obj;
    obj["name"] = rule.name;
    obj["type"] = typeToString(rule.type);
    obj["direction"] = rule.direction;
    QJsonObject framing;
    if(!rule.header.isEmpty()) framing["header"] = QString::fromLatin1(rule.header.toHex().toUpper());
    if(!rule.footer.isEmpty()) framing["footer"] = QString::fromLatin1(rule.footer.toHex().toUpper());
    if(rule.hasLength)
    {
        QJsonObject lenObj;
        lenObj["enabled"] = true;
        lenObj["offset"] = rule.lengthOffset;
        lenObj["size"] = rule.lengthSize;
        lenObj["endian"] = rule.lengthEndian;
        lenObj["includesHeader"] = rule.lengthIncludesHeader;
        lenObj["includesChecksum"] = rule.lengthIncludesChecksum;
        lenObj["extra"] = rule.lengthExtra;
        framing["length"] = lenObj;
    }
    if(rule.fixedFrameLength > 0) framing["fixedLength"] = rule.fixedFrameLength;
    if(rule.payloadLength > 0) framing["payloadLength"] = rule.payloadLength;
    if(!framing.isEmpty()) obj["framing"] = framing;
    if(rule.checksum != ChecksumType::None)
    {
        QJsonObject chk;
        chk["type"] = checksumToString(rule.checksum);
        chk["endian"] = rule.checksumEndian;
        if(rule.checksumOffset >= 0) chk["offset"] = rule.checksumOffset;
        if(rule.checksumStart != 0) chk["start"] = rule.checksumStart;
        if(rule.checksumEnd >= 0) chk["end"] = rule.checksumEnd;
        obj["checksum"] = chk;
    }
    if(rule.type == ProtocolRule::Can)
    {
        obj["canId"] = QString("0x") + QString::number(rule.canId, 16);
        obj["canIdMask"] = QString("0x") + QString::number(rule.canIdMask, 16);
        obj["extended"] = rule.canExtended;
        obj["matchCanType"] = rule.matchCanType;
    }
    if(rule.type == ProtocolRule::Line)
    {
        obj["delimiter"] = QString::fromLatin1(rule.delimiter).replace("\r", "\\r").replace("\n", "\\n");
        obj["format"] = rule.lineFormat;
        obj["separator"] = rule.separator;
    }
    if(rule.type == ProtocolRule::JustFloat)
    {
        obj["tail"] = QString::fromLatin1(rule.justFloatTail.toHex().toUpper());
    }
    if(rule.type == ProtocolRule::Modbus)
    {
        obj["slave"] = rule.slave;
        obj["function"] = rule.function;
        obj["registerBase"] = rule.registerBase;
    }
    QJsonArray fields;
    for(const auto &f : rule.fields)
    {
        QJsonObject fo;
        fo["name"] = f.name;
        fo["type"] = f.type;
        fo["offset"] = f.offset;
        if(f.bitOffset >= 0) fo["bitOffset"] = f.bitOffset;
        if(f.bits > 0) fo["bits"] = f.bits;
        fo["endian"] = f.endian;
        if(f.scale != 1.0) fo["scale"] = f.scale;
        if(f.bias != 0.0) fo["bias"] = f.bias;
        if(!f.unit.isEmpty()) fo["unit"] = f.unit;
        if(f.key != f.name) fo["key"] = f.key;
        fields.append(fo);
    }
    obj["fields"] = fields;
    return obj;
}

bool ProtocolEngine::loadConfig(const QJsonObject &obj, QString *error)
{
    QJsonArray arr = obj.value("rules").toArray();
    QVector<ProtocolRule> parsed;
    for(const auto &v : arr)
    {
        ProtocolRule rule;
        QString err;
        if(!parseRule(v.toObject(), &rule, &err))
        {
            if(error) *error = err;
            return false;
        }
        parsed.append(rule);
    }
    m_rules = parsed;
    m_config = obj;
    resetBuffers();
    m_enabled = obj.value("enabled").toBool(true);
    emit configChanged();
    return true;
}

void ProtocolEngine::emitFrame(DecodedFrame frame)
{
    if(frame.timestamp == 0)
        frame.timestamp = QDateTime::currentMSecsSinceEpoch();
    emit frameDecoded(frame);
}

void ProtocolEngine::feedCanFrame(const CanFrame &frame)
{
    if(!m_enabled)
        return;
    int bestIndex = -1;
    quint32 bestMask = 0xFFFFFFFFu;
    for(int i = 0; i < m_rules.size(); ++i)
    {
        const ProtocolRule &r = m_rules[i];
        if(r.type != ProtocolRule::Can || r.direction == "tx")
            continue;
        if(r.matchCanType && r.canExtended != frame.extended)
            continue;
        if((frame.id & r.canIdMask) != (r.canId & r.canIdMask))
            continue;
        if(r.canIdMask < bestMask)
        {
            bestMask = r.canIdMask;
            bestIndex = i;
        }
    }
    if(bestIndex < 0)
        return;
    DecodedFrame out;
    out.canFrame = frame;
    out.raw = frame.data;
    out.timestamp = frame.timestamp ? frame.timestamp : QDateTime::currentMSecsSinceEpoch();
    if(decodeCanRule(m_rules[bestIndex], frame, &out))
    {
        out.ruleName = m_rules[bestIndex].name;
        out.ruleType = QStringLiteral("can");
        emitFrame(out);
    }
    else
    {
        DecodedFrame errFrame = out;
        errFrame.ruleName = m_rules[bestIndex].name;
        errFrame.ruleType = QStringLiteral("can");
        errFrame.ok = false;
        errFrame.error = tr("CAN signal decode failed");
        emitFrame(errFrame);
    }
}

int ProtocolEngine::expectedBinaryLength(const ProtocolRule &rule, const QByteArray &buf, int *frameStart) const
{
    int start = 0;
    if(!rule.header.isEmpty())
    {
        start = buf.indexOf(rule.header);
        if(start < 0)
            return -1;
    }
    if(frameStart) *frameStart = start;

    int csLen = checksumSize(rule.checksum);
    int total = -1;
    if(rule.hasLength)
    {
        int pos = start + rule.lengthOffset;
        if(pos + rule.lengthSize > buf.size())
            return -1;
        quint32 lenVal = 0;
        if(rule.lengthSize == 1)
            lenVal = static_cast<quint8>(buf.at(pos));
        else if(rule.lengthSize == 2)
            lenVal = (rule.lengthEndian.compare("little", Qt::CaseInsensitive) == 0)
                     ? qFromLittleEndian<quint16>(buf.constData() + pos)
                     : qFromBigEndian<quint16>(buf.constData() + pos);
        else
            return -1;
        total = static_cast<int>(lenVal) + rule.lengthOffset + rule.lengthSize + rule.lengthExtra;
        if(!rule.lengthIncludesChecksum)
            total += csLen;
        if(rule.lengthIncludesHeader)
            total -= rule.header.size();
    }
    else if(rule.fixedFrameLength > 0)
    {
        total = rule.fixedFrameLength;
    }
    else if(!rule.footer.isEmpty())
    {
        int footPos = buf.indexOf(rule.footer, start + rule.header.size());
        if(footPos < 0)
            return -1;
        total = footPos - start + rule.footer.size();
    }
    else
    {
        return -1;
    }
    if(total <= 0 || total > 65536)
        return -1;
    return total;
}

bool ProtocolEngine::checkFrameChecksum(const ProtocolRule &rule, const QByteArray &frame) const
{
    const int csLen = checksumSize(rule.checksum);
    if(csLen == 0)
        return true;
    const int csPos = rule.checksumOffset >= 0 ? rule.checksumOffset : frame.size() - csLen - rule.footer.size();
    if(csPos < 0 || csPos + csLen > frame.size() - rule.footer.size())
        return false;
    const int start = qBound(0, rule.checksumStart, csPos);
    const int end = (rule.checksumEnd >= 0) ? qMin(rule.checksumEnd + 1, csPos) : csPos;
    if(end < start)
        return false;
    const QByteArray covered = frame.mid(start, end - start);
    const QByteArray expected = computeChecksum(rule.checksum, covered, rule.checksumEndian);
    const QByteArray actual = frame.mid(csPos, csLen);
    return expected == actual;
}

void ProtocolEngine::feedBytes(const QByteArray &data)
{
    if(!m_enabled || data.isEmpty())
        return;
    m_binaryBuf += data;
    m_lineBuf += data;

    // Process JustFloat rules on a dedicated buffer so partial frames are not
    // discarded by the binary framing noise filter.
    bool hasJustFloatRules = false;
    for(const auto &r : m_rules)
        if(r.type == ProtocolRule::JustFloat && r.direction != "tx") hasJustFloatRules = true;
    if(hasJustFloatRules)
    {
        m_justFloatBuf += data;
        QByteArray tail = QByteArray::fromHex("0000807F");
        for(const auto &r : m_rules)
            if(r.type == ProtocolRule::JustFloat && r.direction != "tx" && !r.justFloatTail.isEmpty())
            {
                tail = r.justFloatTail;
                break;
            }
        int idx = m_justFloatBuf.indexOf(tail);
        while(idx >= 0)
        {
            QByteArray payload = m_justFloatBuf.left(idx);
            m_justFloatBuf.remove(0, idx + tail.size());
            int rem = payload.size() % 4;
            if(rem > 0)
                payload.remove(0, rem);
            if(!payload.isEmpty())
            {
                for(const auto &r : m_rules)
                {
                    if(r.type != ProtocolRule::JustFloat || r.direction == "tx")
                        continue;
                    DecodedFrame out;
                    out.raw = payload;
                    out.ruleName = r.name;
                    out.ruleType = QStringLiteral("justfloat");
                    if(decodeJustFloatRule(r, payload, &out))
                        emitFrame(out);
                }
            }
            idx = m_justFloatBuf.indexOf(tail);
        }
        // Keep a bounded amount of partial data (tail length + possible partial float)
        if(m_justFloatBuf.size() > 65536)
            m_justFloatBuf.clear();
    }

    // Process line/json rules
    bool hasLineRules = false;
    for(const auto &r : m_rules)
        if(r.type == ProtocolRule::Line && r.direction != "tx") hasLineRules = true;
    if(hasLineRules)
    {
        QByteArray delim = "\n";
        for(const auto &r : m_rules)
            if(r.type == ProtocolRule::Line && r.direction != "tx") { delim = r.delimiter; break; }
        int idx = m_lineBuf.indexOf(delim);
        while(idx >= 0)
        {
            QByteArray line = m_lineBuf.left(idx);
            m_lineBuf.remove(0, idx + delim.size());
            for(const auto &r : m_rules)
            {
                if(r.type != ProtocolRule::Line || r.direction == "tx" || r.delimiter != delim)
                    continue;
                DecodedFrame out;
                out.raw = line;
                if(decodeLineRule(r, line, &out))
                {
                    out.ruleName = r.name;
                    out.ruleType = QStringLiteral("line");
                    emitFrame(out);
                }
            }
            idx = m_lineBuf.indexOf(delim);
        }
        if(m_lineBuf.size() > 65536)
            m_lineBuf.clear();
    }

    // Process binary / modbus rules
    bool hasBinaryRules = false;
    for(const auto &r : m_rules)
        if((r.type == ProtocolRule::Binary || r.type == ProtocolRule::Modbus) && r.direction != "tx")
            hasBinaryRules = true;
    int guard = 0;
    while(hasBinaryRules && m_binaryBuf.size() > 0 && guard++ < 512)
    {
        bool matched = false;
        int bestStart = -1, bestLen = -1, bestRule = -1;
        for(int i = 0; i < m_rules.size(); ++i)
        {
            const ProtocolRule &r = m_rules[i];
            if(r.type != ProtocolRule::Binary && r.type != ProtocolRule::Modbus)
                continue;
            if(r.direction == "tx")
                continue;
            int start = 0;
            int len = -1;
            if(r.type == ProtocolRule::Modbus)
            {
                // Modbus RTU has no header: search for a valid slave+function+CRC window
                int csLen = checksumSize(ChecksumType::Crc16Modbus);
                for(int s = 0; s + 8 <= m_binaryBuf.size(); ++s)
                {
                    int slave = static_cast<quint8>(m_binaryBuf.at(s));
                    int func = static_cast<quint8>(m_binaryBuf.at(s + 1));
                    if(r.slave && slave != r.slave) continue;
                    if(r.function && (func & 0x7F) != r.function) continue;
                    int expected = -1;
                    bool exception = (func & 0x80) != 0;
                    if(exception) expected = 5;
                    else if(func >= 1 && func <= 4)
                    {
                        // Request (byteCount not present) or response (byteCount at index 2)
                        int bc = static_cast<quint8>(m_binaryBuf.at(s + 2));
                        int byCountLen = 3 + bc + csLen;
                        int requestLen = 8;
                        if(s + byCountLen <= m_binaryBuf.size() &&
                           crc16Modbus(m_binaryBuf.mid(s, byCountLen - csLen)) ==
                           (static_cast<quint8>(m_binaryBuf.at(s + byCountLen - 2)) |
                            (static_cast<quint16>(static_cast<quint8>(m_binaryBuf.at(s + byCountLen - 1))) << 8)))
                            expected = byCountLen;
                        else
                            expected = requestLen;
                    }
                    else if(func == 5 || func == 6)
                        expected = 8;
                    else if(func == 15 || func == 16)
                    {
                        int reqLen = 7 + static_cast<quint8>(m_binaryBuf.at(s + 6)) + csLen;
                        expected = (s + 8 > m_binaryBuf.size()) ? -1 : 8;
                        if(s + reqLen <= m_binaryBuf.size())
                            expected = qMax(8, reqLen);
                    }
                    if(expected > 0 && s + expected <= m_binaryBuf.size())
                    {
                        QByteArray cand = m_binaryBuf.mid(s, expected);
                        int csOff = expected - csLen;
                        quint16 crcCalc = crc16Modbus(cand.left(csOff));
                        quint16 crcRecv = static_cast<quint8>(cand.at(csOff)) |
                                          (static_cast<quint16>(static_cast<quint8>(cand.at(csOff + 1))) << 8);
                        if(crcCalc == crcRecv)
                        {
                            start = s;
                            len = expected;
                            break;
                        }
                    }
                }
                if(len < 0)
                    continue;
            }
            else
            {
                len = expectedBinaryLength(r, m_binaryBuf, &start);
                if(len > 0 && start + len <= m_binaryBuf.size() && checkFrameChecksum(r, m_binaryBuf.mid(start, len)))
                {
                    if(bestRule < 0 || start < bestStart)
                    {
                        bestStart = start;
                        bestLen = len;
                        bestRule = i;
                    }
                }
                continue;
            }
            if(bestRule < 0 || start < bestStart)
            {
                bestStart = start;
                bestLen = len;
                bestRule = i;
            }
        }
        if(bestRule >= 0)
        {
            const ProtocolRule &r = m_rules[bestRule];
            QByteArray frame = m_binaryBuf.mid(bestStart, bestLen);
            m_binaryBuf.remove(0, bestStart + bestLen);
            DecodedFrame out;
            out.raw = frame;
            out.ruleName = r.name;
            out.ruleType = (r.type == ProtocolRule::Modbus) ? QStringLiteral("modbus") : QStringLiteral("binary");
            bool ok = (r.type == ProtocolRule::Modbus) ? decodeModbusRule(r, frame, &out) : decodeBinaryRule(r, frame, &out);
            out.ok = ok;
            if(!ok && out.error.isEmpty())
                out.error = tr("Checksum or payload decode failed");
            emitFrame(out);
            matched = true;
        }
        if(!matched)
        {
            // Drop leading noise bytes, keeping tail that may contain a header start
            int keep = 0;
            for(int i = 1; i < m_binaryBuf.size(); ++i)
            {
                bool possible = false;
                for(const auto &r : m_rules)
                {
                    if(r.type != ProtocolRule::Binary || r.header.isEmpty())
                        continue;
                    if(m_binaryBuf.mid(i).startsWith(r.header.left(qMin(r.header.size(), m_binaryBuf.size() - i))))
                    {
                        possible = true;
                        break;
                    }
                }
                if(possible)
                {
                    keep = i;
                    break;
                }
            }
            if(keep > 0)
                m_binaryBuf.remove(0, keep);
            else
                m_binaryBuf.clear();
            break;
        }
    }
    if(m_binaryBuf.size() > 65536)
        m_binaryBuf.clear();
}

bool ProtocolEngine::decodeBinaryRule(const ProtocolRule &rule, const QByteArray &frame, DecodedFrame *out) const
{
    if(!out) return false;
    // Binary field offsets are relative to the full frame (byte 0 = first header byte).
    // Fixed segments (header, length, checksum, footer) are checked by feedBytes().
    if(rule.fields.isEmpty())
        return true;
    bool allOk = true;
    for(const auto &f : rule.fields)
    {
        bool ok = false;
        QVariant v = decodeField(f, frame, &ok);
        if(ok)
        {
            if(!f.unit.isEmpty())
                out->fields[f.name + "_unit"] = f.unit;
            out->fields[f.name] = v;
            out->fieldOrder.append(f.name);
        }
        else
        {
            allOk = false;
            if(out->error.isEmpty())
                out->error = tr("Field \"%1\" at byte %2 is outside the frame").arg(f.name).arg(f.offset);
        }
    }
    return allOk;
}

bool ProtocolEngine::decodeCanRule(const ProtocolRule &rule, const CanFrame &frame, DecodedFrame *out) const
{
    if(!out) return false;
    bool anyOk = !rule.fields.isEmpty();
    for(const auto &f : rule.fields)
    {
        bool ok = false;
        QVariant v = decodeField(f, frame.data, &ok);
        if(ok)
        {
            if(!f.unit.isEmpty())
                out->fields[f.name + "_unit"] = f.unit;
            out->fields[f.name] = v;
            out->fieldOrder.append(f.name);
        }
        else
            anyOk = false;
    }
    out->fields["canId"] = QString("0x") + QString::number(frame.id, 16);
    return anyOk;
}

bool ProtocolEngine::decodeLineRule(const ProtocolRule &rule, const QByteArray &line, DecodedFrame *out) const
{
    if(!out) return false;
    QByteArray trimmed = line.trimmed();
    if(trimmed.isEmpty()) return false;
    if(rule.lineFormat == "json")
    {
        QJsonParseError err;
        QJsonDocument doc = QJsonDocument::fromJson(trimmed, &err);
        if(err.error != QJsonParseError::NoError || !doc.isObject())
            return false;
        QJsonObject obj = doc.object();
        for(const auto &f : rule.fields)
        {
            QJsonValue jv = obj.value(f.key);
            if(jv.isUndefined()) continue;
            QString t = f.type.toLower();
            if(t == "string" || t == "hex")
                out->fields[f.name] = jv.toVariant().toString();
            else if(t == "bool" || t == "bit")
                out->fields[f.name] = jv.toVariant().toBool();
            else
                out->fields[f.name] = jv.toVariant().toDouble() * f.scale + f.bias;
            out->fieldOrder.append(f.name);
        }
        return true;
    }
    QString text = QString::fromUtf8(trimmed);
    if(rule.lineFormat == "csv")
    {
        // CSV lines such as "11.1,12.0,13.0": declared fields define names and
        // scaling; any extra columns automatically become chN (ch3, ch4, ...).
        const QStringList parts = text.split(rule.separator);
        for(int i = 0; i < parts.size(); ++i)
        {
            const QString token = parts[i].trimmed();
            const ProtocolField *declared = (i < rule.fields.size()) ? &rule.fields[i] : nullptr;
            const QString name = (declared && !declared->name.isEmpty()) ? declared->name
                                                                        : QStringLiteral("ch%1").arg(i);
            const QString t = declared ? declared->type.toLower() : QStringLiteral("double");
            if(token.isEmpty())
            {
                if(declared)
                    continue;
                if(i == parts.size() - 1)
                    break;
                continue;
            }
            if(t == "string" || t == "hex")
            {
                out->fields[name] = token;
            }
            else if(t == "bool" || t == "bit")
            {
                bool ok = false;
                const int iv = token.toInt(&ok);
                if(!ok && token.compare("true", Qt::CaseInsensitive) != 0
                        && token.compare("false", Qt::CaseInsensitive) != 0)
                    return false;
                out->fields[name] = (iv != 0);
            }
            else
            {
                bool ok = false;
                const double v = token.toDouble(&ok);
                if(!ok)
                    return false;
                out->fields[name] = v * (declared ? declared->scale : 1.0) + (declared ? declared->bias : 0.0);
            }
            out->fieldOrder.append(name);
        }
        return !out->fields.isEmpty();
    }
    // kv: key=value pairs separated by rule.separator
    QStringList pairs = text.split(rule.separator);
    for(const QString &pair : pairs)
    {
        int eq = pair.indexOf('=');
        if(eq < 0) continue;
        QString key = pair.left(eq).trimmed();
        QString val = pair.mid(eq + 1).trimmed();
        for(const auto &f : rule.fields)
        {
            if(f.key != key) continue;
            QString t = f.type.toLower();
            if(t == "string" || t == "hex")
                out->fields[f.name] = val;
            else if(t == "bool" || t == "bit")
                out->fields[f.name] = val.toInt() != 0;
            else
                out->fields[f.name] = val.toDouble() * f.scale + f.bias;
            out->fieldOrder.append(f.name);
            break;
        }
    }
    return !out->fields.isEmpty();
}

bool ProtocolEngine::decodeModbusRule(const ProtocolRule &rule, const QByteArray &frame, DecodedFrame *out) const
{
    if(!out || frame.size() < 8)
        return false;
    int slave = static_cast<quint8>(frame.at(0));
    int func = static_cast<quint8>(frame.at(1));
    if(rule.slave && slave != rule.slave) return false;
    if(rule.function && (func & 0x7F) != rule.function) return false;
    out->fields["slave"] = slave;
    out->fields["function"] = func;
    if(func & 0x80)
    {
        out->fields["exception"] = static_cast<quint8>(frame.at(2));
        return true;
    }
    if(func <= 4)
    {
        int addr = qFromBigEndian<quint16>(frame.constData() + 2);
        out->fields["address"] = addr + rule.registerBase;
        if(frame.size() >= 5 && (func == 1 || func == 2 || func == 3 || func == 4) && frame.size() >= 5)
        {
            int byteCount = static_cast<quint8>(frame.at(2));
            if(frame.size() == 3 + byteCount + 2)
            {
                out->fields["byteCount"] = byteCount;
                QByteArray data = frame.mid(3, byteCount);
                QVariantList values;
                if(func == 3 || func == 4)
                {
                    for(int i = 0; i + 1 < data.size(); i += 2)
                        values.append(qFromBigEndian<quint16>(data.constData() + i));
                    out->fields["registers"] = values;
                }
                else
                {
                    for(int i = 0; i < data.size(); ++i)
                        for(int b = 0; b < 8; ++b)
                            values.append((static_cast<quint8>(data.at(i)) >> b) & 1);
                    out->fields["coils"] = values;
                }
                out->fields["dataHex"] = QString::fromLatin1(data.toHex().toUpper());
            }
            else
                out->fields["countOrValue"] = qFromBigEndian<quint16>(frame.constData() + 4);
        }
    }
    else if(func == 5 || func == 6)
    {
        out->fields["address"] = qFromBigEndian<quint16>(frame.constData() + 2) + rule.registerBase;
        out->fields["countOrValue"] = qFromBigEndian<quint16>(frame.constData() + 4);
    }
    else if(func == 15 || func == 16)
    {
        out->fields["address"] = qFromBigEndian<quint16>(frame.constData() + 2) + rule.registerBase;
        out->fields["countOrValue"] = qFromBigEndian<quint16>(frame.constData() + 4);
        if(frame.size() >= 7)
            out->fields["byteCount"] = static_cast<quint8>(frame.at(6));
    }
    return true;
}

bool ProtocolEngine::decodeJustFloatRule(const ProtocolRule &rule, const QByteArray &payload, DecodedFrame *out) const
{
    if(!out || payload.isEmpty() || (payload.size() % 4) != 0)
        return false;
    const int count = payload.size() / 4;
    for(int i = 0; i < count; ++i)
    {
        quint32 bits = qFromLittleEndian<quint32>(payload.constData() + i * 4);
        float f = 0.0f;
        memcpy(&f, &bits, sizeof(float));
        double value = static_cast<double>(f);
        if(qIsNaN(value) || qIsInf(value))
            continue;
        const ProtocolField *field = (i < rule.fields.size()) ? &rule.fields[i] : nullptr;
        QString name = (field && !field->name.isEmpty()) ? field->name : QStringLiteral("ch%1").arg(i);
        if(field)
        {
            value = value * field->scale + field->bias;
            if(!field->unit.isEmpty())
                out->fields[name + "_unit"] = field->unit;
        }
        out->fields[name] = value;
        out->fieldOrder.append(name);
    }
    return !out->fieldOrder.isEmpty();
}

bool ProtocolEngine::encodeBinaryRule(const ProtocolRule &rule, const QVariantMap &values, QByteArray *out, QString *error) const
{
    if(!out) return false;
    const int csLen = checksumSize(rule.checksum);
    QByteArray frame(rule.header);
    if(rule.hasLength)
        resizeZero(&frame, qMax(frame.size(), rule.lengthOffset + rule.lengthSize));

    // Binary fields use frame-relative offsets, so encode directly into the frame.
    for(const auto &f : rule.fields)
    {
        if(!values.contains(f.name))
            continue;
        QString err;
        if(!encodeField(f, values.value(f.name), &frame, &err))
        {
            if(error) *error = err;
            return false;
        }
    }
    if(rule.payloadLength > 0)
        resizeZero(&frame, qMax(frame.size(), rule.payloadLength));

    const bool checksumInsideFrame = (csLen > 0 && rule.checksumOffset >= 0);
    int csPos = checksumInsideFrame ? rule.checksumOffset : frame.size();
    if(checksumInsideFrame)
        resizeZero(&frame, qMax(frame.size(), csPos + csLen));

    // expectedBinaryLength(): total = lenVal + lengthOffset + lengthSize + extra
    //                                + (includesChecksum ? 0 : csLen)
    //                                - (includesHeader ? header.size() : 0)
    const int total = frame.size() + (csLen > 0 && !checksumInsideFrame ? csLen : 0) + rule.footer.size();
    if(rule.hasLength)
    {
        int lenVal = total - rule.lengthOffset - rule.lengthSize - rule.lengthExtra
                     - (rule.lengthIncludesChecksum ? 0 : csLen)
                     + (rule.lengthIncludesHeader ? rule.header.size() : 0);
        lenVal = qMax(0, lenVal);
        if(rule.lengthOffset >= 0 && rule.lengthOffset + rule.lengthSize <= frame.size())
        {
            if(rule.lengthSize == 1)
                frame[rule.lengthOffset] = static_cast<char>(lenVal & 0xFF);
            else if(rule.lengthSize == 2)
            {
                if(rule.lengthEndian.compare("little", Qt::CaseInsensitive) == 0)
                    qToLittleEndian<quint16>(static_cast<quint16>(lenVal), frame.data() + rule.lengthOffset);
                else
                    qToBigEndian<quint16>(static_cast<quint16>(lenVal), frame.data() + rule.lengthOffset);
            }
        }
    }

    if(csLen > 0)
    {
        if(!checksumInsideFrame)
            csPos = frame.size();
        const int start = qBound(0, rule.checksumStart, csPos);
        const int end = (rule.checksumEnd >= 0) ? qMin(rule.checksumEnd + 1, csPos) : csPos;
        const QByteArray covered = (end > start) ? frame.mid(start, end - start) : QByteArray();
        const QByteArray cs = computeChecksum(rule.checksum, covered, rule.checksumEndian);
        if(checksumInsideFrame)
            frame.replace(csPos, csLen, cs);
        else
            frame.append(cs);
    }
    frame += rule.footer;
    *out = frame;
    return true;
}

bool ProtocolEngine::encodeCanRule(const ProtocolRule &rule, const QVariantMap &values, CanFrame *out, QString *error) const
{
    if(!out) return false;
    CanFrame frame;
    frame.id = rule.canId;
    frame.extended = rule.canExtended;
    frame.fd = values.value("fd", false).toBool();
    if(values.contains("canId"))
    {
        bool ok = false;
        frame.id = values.value("canId").toString().toUInt(&ok, 0);
        if(!ok)
            frame.id = values.value("canId").toUInt();
    }
    else if(values.contains("id"))
        frame.id = values.value("id").toUInt();

    int maxEnd = 0;
    for(const auto &f : rule.fields)
    {
        int end = (f.bitOffset >= 0 ? (f.bitOffset + (f.bits > 0 ? f.bits : fieldBitSize(f.type))) / 8 : f.offset) + 1;
        if(end > maxEnd) maxEnd = end;
    }
    frame.data.resize(qMax(rule.payloadLength, maxEnd));
    for(const auto &f : rule.fields)
    {
        if(!values.contains(f.name))
            continue;
        QString err;
        if(!encodeField(f, values.value(f.name), &frame.data, &err))
        {
            if(error) *error = err;
            return false;
        }
    }
    if(frame.data.size() > 64)
    {
        if(error) *error = tr("CAN FD payload cannot exceed 64 bytes");
        return false;
    }
    *out = frame;
    return true;
}

bool ProtocolEngine::encodeLineRule(const ProtocolRule &rule, const QVariantMap &values, QByteArray *out, QString *error) const
{
    Q_UNUSED(error)
    if(!out) return false;
    QByteArray line;
    if(rule.lineFormat == "json")
    {
        QJsonObject obj;
        for(const auto &f : rule.fields)
            if(values.contains(f.name))
                obj[f.key] = QJsonValue::fromVariant(values.value(f.name));
        line = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    }
    else if(rule.lineFormat == "csv")
    {
        QStringList parts;
        for(const auto &f : rule.fields)
            parts << values.value(f.name).toString();
        line = parts.join(rule.separator).toUtf8();
    }
    else
    {
        QStringList parts;
        for(const auto &f : rule.fields)
            if(values.contains(f.name))
                parts << (f.key + "=" + values.value(f.name).toString());
        line = parts.join(rule.separator).toUtf8();
    }
    *out = line + rule.delimiter;
    return true;
}

bool ProtocolEngine::encodeModbusRule(const ProtocolRule &rule, const QVariantMap &values, QByteArray *out, QString *error) const
{
    if(!out) return false;
    int slave = values.value("slave", rule.slave ? rule.slave : 1).toInt();
    int func = values.value("function", rule.function ? rule.function : 3).toInt();
    int addr = values.value("address", values.value("start_addr", 0)).toInt() - rule.registerBase;
    int countOrVal = values.value("countOrValue", values.value("count", values.value("value", 1))).toInt();
    QByteArray frame;
    frame.append(static_cast<char>(slave & 0xFF));
    frame.append(static_cast<char>(func & 0xFF));
    if(func >= 1 && func <= 6)
    {
        frame.append(static_cast<char>((addr >> 8) & 0xFF)).append(static_cast<char>(addr & 0xFF));
        frame.append(static_cast<char>((countOrVal >> 8) & 0xFF)).append(static_cast<char>(countOrVal & 0xFF));
    }
    else if(func == 15 || func == 16)
    {
        frame.append(static_cast<char>((addr >> 8) & 0xFF)).append(static_cast<char>(addr & 0xFF));
        frame.append(static_cast<char>((countOrVal >> 8) & 0xFF)).append(static_cast<char>(countOrVal & 0xFF));
        QByteArray data = QByteArray::fromHex(values.value("dataHex").toString().toLatin1());
        frame.append(static_cast<char>(data.size() & 0xFF));
        frame.append(data);
    }
    else
    {
        if(error) *error = tr("Unsupported Modbus function code: %1").arg(func);
        return false;
    }
    quint16 crc = crc16Modbus(frame);
    frame.append(static_cast<char>(crc & 0xFF)).append(static_cast<char>((crc >> 8) & 0xFF));
    *out = frame;
    return true;
}

bool ProtocolEngine::encodeJustFloatRule(const ProtocolRule &rule, const QVariantMap &values, QByteArray *out, QString *error) const
{
    Q_UNUSED(error)
    if(!out)
        return false;
    QStringList names;
    if(!rule.fields.isEmpty())
    {
        for(const auto &f : rule.fields)
            names.append(f.name);
    }
    else
    {
        names = values.keys();
        std::sort(names.begin(), names.end());
    }
    QByteArray payload;
    for(const QString &name : names)
    {
        if(!values.contains(name))
            continue;
        float f = static_cast<float>(values.value(name).toDouble());
        quint32 bits = 0;
        memcpy(&bits, &f, sizeof(float));
        char buf[4];
        qToLittleEndian<quint32>(bits, buf);
        payload.append(buf, 4);
    }
    payload.append(rule.justFloatTail.isEmpty() ? QByteArray::fromHex("0000807F") : rule.justFloatTail);
    *out = payload;
    return true;
}

bool ProtocolEngine::encode(const QString &ruleName, const QVariantMap &values,
                            QByteArray *outBytes, CanFrame *outCan, QString *error) const
{
    ProtocolRule rule;
    if(!findRule(ruleName, &rule))
    {
        if(error) *error = tr("Protocol rule not found: %1").arg(ruleName);
        return false;
    }
    switch(rule.type)
    {
    case ProtocolRule::Binary: return encodeBinaryRule(rule, values, outBytes, error);
    case ProtocolRule::Can: return encodeCanRule(rule, values, outCan, error);
    case ProtocolRule::Line: return encodeLineRule(rule, values, outBytes, error);
    case ProtocolRule::Modbus: return encodeModbusRule(rule, values, outBytes, error);
    case ProtocolRule::JustFloat: return encodeJustFloatRule(rule, values, outBytes, error);
    }
    return false;
}
