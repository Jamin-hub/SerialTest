#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <QObject>
#include <QByteArray>
#include <QJsonObject>
#include <QVariantMap>
#include <QVector>
#include <QStringList>

// A CAN frame received from or to be sent to a CAN adapter (PCAN, etc.)
struct CanFrame
{
    quint32 id = 0;
    bool extended = false;
    bool fd = false;
    bool rtr = false;
    QByteArray data;
    qint64 timestamp = 0; // milliseconds since epoch
};

enum class ChecksumType
{
    None = 0,
    Xor,
    Sum8,
    Sum16BE,
    Sum16LE,
    Lrc,
    Crc8,
    Crc8Maxim,
    Crc16Modbus,
    Crc16Ccitt,
    Crc16Xmodem,
    Crc16Arc,
    Crc32
};

struct ProtocolField
{
    QString name;
    QString type = "uint16";   // uint8/int8/uint16/int16/uint32/int32/uint64/int64/float/double/bool/bit/string/hex
    int offset = 0;            // byte offset in payload (used when bitOffset < 0)
    int bitOffset = -1;        // DBC-style bit offset; overrides offset (>= 0)
    int bits = -1;             // bit length, derived from type if < 0
    QString endian = "big";    // "big"/"little"
    double scale = 1.0;
    double bias = 0.0;         // physical = raw * scale + bias
    QString unit;
    QString key;               // key name for line/json/kv protocol, defaults to name
};

struct ProtocolRule
{
    enum Type
    {
        Binary = 0,
        Can,
        Line,
        Modbus,
        JustFloat
    };

    QString name;
    Type type = Binary;
    QString direction = "both";   // "rx", "tx", "both"

    // Binary framing
    QByteArray header;
    QByteArray footer;
    bool hasLength = false;
    int lengthOffset = 0;         // byte offset of length field, relative to frame start
    int lengthSize = 1;           // 1 or 2
    QString lengthEndian = "big";
    bool lengthIncludesHeader = false;
    bool lengthIncludesChecksum = true;
    int lengthExtra = 0;
    int fixedFrameLength = 0;     // total frame length when no length/footer is given
    int payloadLength = 0;        // payload size for encoding (0 = auto from fields)
    ChecksumType checksum = ChecksumType::None;
    // Fields of Binary rules use offsets relative to the whole frame (byte 0 = first header byte).
    int checksumOffset = -1;      // -1 = at frame end (before footer)
    QString checksumEndian = "little";
    int checksumStart = 0;        // checksum coverage starts at this byte of the frame (inclusive)
    int checksumEnd = -1;         // coverage ends at this byte (inclusive); -1 = up to the byte before the checksum

    // Field layout (shared by Binary, Can, Modbus, Line)
    QVector<ProtocolField> fields;

    // CAN matching
    quint32 canId = 0;
    quint32 canIdMask = 0x1FFFFFFF;
    bool canExtended = false;
    bool matchCanType = false;

    // Line framing
    QByteArray delimiter = "\n";
    QString lineFormat = "json";  // "json", "kv", "csv"
    QString separator = ",";

    // JustFloat (VOFA+ style): raw little-endian float32 values followed by tail bytes
    QByteArray justFloatTail = QByteArray::fromHex("0000807F");

    // Modbus RTU
    int slave = 0;                // 0 = any
    int function = 0;             // 0 = any
    int registerBase = 0;         // 0 = 0-based, 1 = 1-based display offset
};

struct DecodedFrame
{
    QString ruleName;
    QString ruleType;
    QVariantMap fields;
    QStringList fieldOrder;       // field names in protocol definition order (for plotting)
    QByteArray raw;               // full serial frame or CAN data bytes
    CanFrame canFrame;
    qint64 timestamp = 0;
    QString error;
    bool ok = true;
};

class ProtocolEngine : public QObject
{
    Q_OBJECT
public:
    explicit ProtocolEngine(QObject *parent = nullptr);

    static ChecksumType checksumFromString(const QString &s);
    static QString checksumToString(ChecksumType t);
    static QString checksumDisplayName(ChecksumType t);
    static int checksumSize(ChecksumType t);
    static QByteArray computeChecksum(ChecksumType t, const QByteArray &data, const QString &endian = "little");
    static int fieldBitSize(const QString &type);
    static QVariant decodeField(const ProtocolField &f, const QByteArray &payload, bool *ok = nullptr);
    static bool encodeField(const ProtocolField &f, const QVariant &value, QByteArray *payload, QString *error = nullptr);
    static bool extractBits(const QByteArray &data, int bitStart, int bitLen, bool bigEndian, quint64 *out);
    static void insertBits(QByteArray *data, int bitStart, int bitLen, bool bigEndian, quint64 value);

    bool loadConfig(const QJsonObject &obj, QString *error = nullptr);
    QJsonObject config() const { return m_config; }
    bool isEnabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    void clearConfig();
    QVector<ProtocolRule> rules() const { return m_rules; }
    QStringList ruleNames() const;
    QStringList fieldNames(const QString &ruleName) const;
    bool findRule(const QString &name, ProtocolRule *out = nullptr) const;

    // Build a frame from field values. For CAN rules outCan is filled; otherwise outBytes is filled.
    bool encode(const QString &ruleName, const QVariantMap &values,
                QByteArray *outBytes, CanFrame *outCan, QString *error = nullptr) const;

    void resetBuffers();
public slots:
    void feedBytes(const QByteArray &data);
    void feedCanFrame(const CanFrame &frame);
signals:
    void frameDecoded(const DecodedFrame &frame);
    void configChanged();

private:
    bool parseRule(const QJsonObject &obj, ProtocolRule *rule, QString *error) const;
    QJsonObject saveRule(const ProtocolRule &rule) const;
    int expectedBinaryLength(const ProtocolRule &rule, const QByteArray &buf, int *frameStart = nullptr) const;
    bool checkFrameChecksum(const ProtocolRule &rule, const QByteArray &frame) const;
    bool decodeBinaryRule(const ProtocolRule &rule, const QByteArray &frame, DecodedFrame *out) const;
    bool decodeCanRule(const ProtocolRule &rule, const CanFrame &frame, DecodedFrame *out) const;
    bool decodeLineRule(const ProtocolRule &rule, const QByteArray &line, DecodedFrame *out) const;
    bool decodeModbusRule(const ProtocolRule &rule, const QByteArray &frame, DecodedFrame *out) const;
    bool decodeJustFloatRule(const ProtocolRule &rule, const QByteArray &payload, DecodedFrame *out) const;
    bool encodeBinaryRule(const ProtocolRule &rule, const QVariantMap &values, QByteArray *out, QString *error) const;
    bool encodeCanRule(const ProtocolRule &rule, const QVariantMap &values, CanFrame *out, QString *error) const;
    bool encodeLineRule(const ProtocolRule &rule, const QVariantMap &values, QByteArray *out, QString *error) const;
    bool encodeModbusRule(const ProtocolRule &rule, const QVariantMap &values, QByteArray *out, QString *error) const;
    bool encodeJustFloatRule(const ProtocolRule &rule, const QVariantMap &values, QByteArray *out, QString *error) const;
    void emitFrame(DecodedFrame frame);

    QJsonObject m_config;
    QVector<ProtocolRule> m_rules;
    bool m_enabled = false;
    QByteArray m_binaryBuf;
    QByteArray m_lineBuf;
    QByteArray m_justFloatBuf;
};

QDebug operator<<(QDebug dbg, const CanFrame &frame);

#endif // PROTOCOL_H
