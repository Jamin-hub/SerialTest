#include "pcanbackend.h"

#include <QDateTime>
#include <QDebug>
#include <cmath>
#include <cstring>
#include <algorithm>

namespace
{
const quint32 PCAN_ERROR_OK = 0x00000;
const quint32 PCAN_ERROR_QRCVEMPTY = 0x00020;
const quint8 PCAN_MESSAGE_RTR = 0x01;
const quint8 PCAN_MESSAGE_EXTENDED = 0x02;
const quint8 PCAN_MESSAGE_FD = 0x04;
const quint8 PCAN_MESSAGE_BRS = 0x08;
const quint16 PCAN_CHANNEL_CONDITION = 0x0D;
const quint16 PCAN_CHANNEL_FEATURES = 0x16;
const quint32 PCAN_CHANNEL_AVAILABLE = 0x01;
const quint32 PCAN_CHANNEL_OCCUPIED = 0x02;
const quint32 FEATURE_FD_CAPABLE = 0x01;

// Struct layouts must match PCANBasic.h natural alignment.
struct TPCANMsg
{
    quint32 ID;
    quint8 MSGTYPE;
    quint8 LEN;
    quint8 DATA[8];
};
static_assert(sizeof(TPCANMsg) == 16, "TPCANMsg size mismatch");
struct TPCANMsgFD
{
    quint32 ID;
    quint8 MSGTYPE;
    quint8 DLC;
    quint8 DATA[64];
};
static_assert(sizeof(TPCANMsgFD) == 72, "TPCANMsgFD size mismatch");
struct TPCANTimestamp
{
    quint32 millis;
    quint16 millis_overflow;
    quint16 micros;
};
static_assert(sizeof(TPCANTimestamp) == 8, "TPCANTimestamp size mismatch");

int fdDlcToLength(quint8 dlc)
{
    static const int map[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64};
    return (dlc < 16) ? map[dlc] : 0;
}

quint8 lengthToFdDlc(int len)
{
    if(len <= 8) return static_cast<quint8>(qMax(0, len));
    if(len <= 12) return 9;
    if(len <= 16) return 10;
    if(len <= 20) return 11;
    if(len <= 24) return 12;
    if(len <= 32) return 13;
    if(len <= 48) return 14;
    return 15;
}

struct ChannelInfo
{
    quint16 handle;
    const char *name;
};

const ChannelInfo kChannels[] =
{
    {0x51, "PCAN-USB 1"},
    {0x52, "PCAN-USB 2"},
    {0x53, "PCAN-USB 3"},
    {0x54, "PCAN-USB 4"},
    {0x55, "PCAN-USB 5"},
    {0x56, "PCAN-USB 6"},
    {0x57, "PCAN-USB 7"},
    {0x58, "PCAN-USB 8"},
    {0x41, "PCAN-PCI 1"},
    {0x42, "PCAN-PCI 2"},
    {0x61, "PCAN-PC Card 1"},
    {0x62, "PCAN-PC Card 2"},
    {0x81, "PCAN-LAN 1"},
    {0x82, "PCAN-LAN 2"},
};

bool buildFdTimingForTotalNq(int brp, int totalNq, int bitrate, double preferredSamplePoint, FdCanTiming *out)
{
    if(brp < 1 || totalNq < 4 || totalNq > 385)
        return false;
    int tseg1 = qRound(preferredSamplePoint / 100.0 * totalNq) - 1;
    int maxTseg1 = qMin(256, totalNq - 2);
    tseg1 = qBound(1, tseg1, maxTseg1);
    int tseg2 = totalNq - 1 - tseg1;
    if(tseg2 < 1 || tseg2 > 128)
        return false;
    double sp = 100.0 * (1 + tseg1) / totalNq;
    if(sp < 40.0 || sp > 95.0)
        return false;
    int sjw = qBound(1, qMin(4, tseg2), 16);
    out->brp = brp;
    out->tseg1 = tseg1;
    out->tseg2 = tseg2;
    out->sjw = sjw;
    out->bitrate = bitrate;
    out->samplePoint = sp;
    return true;
}
} // namespace

bool PcanChannel::isOccupied() const
{
    return (condition & PCAN_CHANNEL_OCCUPIED) != 0;
}

QString PcanBackend::defaultFdBitrate()
{
    FdCanTiming nom = bestFdTiming(80000000, 1000000, 80.0);
    FdCanTiming data = bestFdTiming(80000000, 2000000, 75.0);
    return buildFdBitrate(80, nom, data);
}

QString PcanBackend::libraryPath()
{
    return QStringLiteral("PCANBasic.dll");
}

bool PcanBackend::isAvailable()
{
    static QLibrary lib(libraryPath());
    return lib.load();
}

QString PcanBackend::errorText(quint32 status)
{
    if(status == PCAN_ERROR_OK)
        return QString();
    static QLibrary lib(libraryPath());
    if(!lib.load())
        return QString::number(status, 16);
    typedef quint32 (WINAPI *FnGetErrorText)(quint32, quint16, char *, quint16);
    FnGetErrorText fn = reinterpret_cast<FnGetErrorText>(lib.resolve("CAN_GetErrorText"));
    if(!fn)
        return QString("0x%1").arg(status, 8, 16, QLatin1Char('0'));
    char buf[256] = {0};
    // 0x09 = PCAN_ERROR_TEXT_ENGLISH_CODE (language neutral/English)
    fn(status, 0x09, buf, sizeof(buf));
    QString text = QString::fromLatin1(buf).trimmed();
    return text.isEmpty() ? QString("0x%1").arg(status, 8, 16, QLatin1Char('0')) : text;
}

bool PcanBackend::isChannelPresent(quint16 handle)
{
    static QLibrary lib(libraryPath());
    if(!lib.load())
        return false;
    typedef quint32 (WINAPI *FnGetValue)(quint16, quint16, void *, quint32);
    FnGetValue fn = reinterpret_cast<FnGetValue>(lib.resolve("CAN_GetValue"));
    if(!fn)
        return false;
    quint32 condition = 0;
    quint32 res = fn(handle, PCAN_CHANNEL_CONDITION, &condition, sizeof(condition));
    return res == PCAN_ERROR_OK && condition != 0;
}

QVector<PcanChannel> PcanBackend::presentChannels()
{
    QVector<PcanChannel> result;
    static QLibrary lib(libraryPath());
    if(!lib.load())
        return result;
    typedef quint32 (WINAPI *FnGetValue)(quint16, quint16, void *, quint32);
    FnGetValue fn = reinterpret_cast<FnGetValue>(lib.resolve("CAN_GetValue"));
    if(!fn)
        return result;
    for(const auto &ch : kChannels)
    {
        quint32 condition = 0;
        quint32 res = fn(ch.handle, PCAN_CHANNEL_CONDITION, &condition, sizeof(condition));
        if(res != PCAN_ERROR_OK || condition == 0)
            continue; // skip channels whose hardware is not present
        PcanChannel channel;
        channel.handle = ch.handle;
        channel.name = QString::fromLatin1(ch.name);
        channel.condition = condition;
        result.append(channel);
    }
    return result;
}

QString PcanBackend::channelName(quint16 handle)
{
    for(const auto &ch : kChannels)
    {
        if(ch.handle == handle)
            return QString::fromLatin1(ch.name);
    }
    return QString("0x%1").arg(handle, 2, 16, QLatin1Char('0')).toUpper();
}

QStringList PcanBackend::channelList()
{
    QStringList list;
    const QVector<PcanChannel> channels = presentChannels();
    for(const PcanChannel &ch : channels)
        list.append(QString("0x%1:%2").arg(ch.handle, 2, 16, QLatin1Char('0')).arg(ch.name));
    return list;
}

bool PcanBackend::deviceSupportsFd(quint16 handle)
{
    static QLibrary lib(libraryPath());
    if(!lib.load())
        return false;
    typedef quint32 (WINAPI *FnGetValue)(quint16, quint16, void *, quint32);
    FnGetValue fn = reinterpret_cast<FnGetValue>(lib.resolve("CAN_GetValue"));
    if(!fn)
        return false;
    quint32 features = 0;
    const quint32 res = fn(handle, PCAN_CHANNEL_FEATURES, &features, sizeof(features));
    return res == PCAN_ERROR_OK && (features & FEATURE_FD_CAPABLE) != 0;
}

int PcanBackend::classicBitrate(quint16 btr, double *samplePoint)
{
    ClassicCanTiming t;
    if(!parseClassicBtr(btr, 8000000, &t) || t.brp <= 0 || t.nq <= 0)
        return 0;
    if(samplePoint)
        *samplePoint = t.samplePoint;
    return qRound(8000000.0 / (t.brp * t.nq));
}

QString PcanBackend::buildClassicOnFdBitrate(quint16 btr)
{
    double samplePoint = 0.0;
    const int bitrate = classicBitrate(btr, &samplePoint);
    // PCAN FD hardware supports 25 kbit/s .. 12 Mbit/s; classic-only rates below
    // that still use the legacy CAN_Initialize path.
    if(bitrate < 25000 || bitrate > 1000000)
        return QString();
    const FdCanTiming nom = bestFdTiming(80000000, bitrate, samplePoint);
    if(nom.brp <= 0)
        return QString();
    const double actual = 80000000.0 / (nom.brp * (1 + nom.tseg1 + nom.tseg2));
    if(std::fabs(actual - bitrate) / bitrate > 0.005)
        return QString();
    // Data phase is unused for classic frames; pick a valid faster data rate.
    const int dataRate = qBound(25000, bitrate * 2, 12000000);
    const FdCanTiming data = bestFdTiming(80000000, dataRate, 75.0);
    if(data.brp <= 0)
        return QString();
    return buildFdBitrate(80, nom, data);
}

QVector<ClassicCanTiming> PcanBackend::classicTimings(int clockHz, int bitrate)
{
    QVector<ClassicCanTiming> result;
    if(clockHz <= 0 || bitrate <= 0)
        return result;
    for(int brp = 1; brp <= 64; ++brp)
    {
        for(int tseg1 = 1; tseg1 <= 16; ++tseg1)
        {
            for(int tseg2 = 1; tseg2 <= 8; ++tseg2)
            {
                int nq = 1 + tseg1 + tseg2;
                if(nq < 4 || nq > 25)
                    continue;
                int denom = brp * nq;
                if(clockHz % denom != 0 || clockHz / denom != bitrate)
                    continue;
                double samplePoint = 100.0 * (1 + tseg1) / nq;
                if(samplePoint < 49.5 || samplePoint > 90.5)
                    continue;
                int maxSjw = qMin(4, tseg2);
                for(int sjw = 1; sjw <= maxSjw; ++sjw)
                {
                    ClassicCanTiming t;
                    t.btr0 = static_cast<quint8>(((sjw - 1) << 6) | (brp - 1));
                    t.btr1 = static_cast<quint8>(((tseg2 - 1) << 4) | (tseg1 - 1));
                    t.samplePoint = samplePoint;
                    t.tqNs = 1e9 * brp / clockHz;
                    t.nq = nq;
                    t.sjw = sjw;
                    t.brp = brp;
                    t.tseg1 = tseg1;
                    t.tseg2 = tseg2;
                    result.append(t);
                }
            }
        }
    }
    std::sort(result.begin(), result.end(), [](const ClassicCanTiming &a, const ClassicCanTiming &b)
    {
        return a.btr0btr1() < b.btr0btr1();
    });
    return result;
}

ClassicCanTiming PcanBackend::bestClassicTiming(int clockHz, int bitrate, double preferredSamplePoint)
{
    const QVector<ClassicCanTiming> timings = classicTimings(clockHz, bitrate);
    ClassicCanTiming best;
    if(timings.isEmpty())
    {
        parseClassicBtr(Baud500K, clockHz, &best);
        return best;
    }
    bool found = false;
    double bestDist = 1e9;
    for(const ClassicCanTiming &t : timings)
    {
        double dist = std::fabs(t.samplePoint - preferredSamplePoint);
        if(dist < bestDist - 1e-9)
        {
            bestDist = dist;
            best = t;
            found = true;
        }
    }
    if(!found)
        best = timings.first();
    return best;
}

bool PcanBackend::parseClassicBtr(quint16 btr, int clockHz, ClassicCanTiming *out)
{
    if(!out || clockHz <= 0)
        return false;
    ClassicCanTiming t;
    t.btr0 = static_cast<quint8>((btr >> 8) & 0xFF);
    t.btr1 = static_cast<quint8>(btr & 0xFF);
    t.sjw = ((t.btr0 >> 6) & 0x03) + 1;
    t.brp = (t.btr0 & 0x3F) + 1;
    t.tseg1 = (t.btr1 & 0x0F) + 1;
    t.tseg2 = ((t.btr1 >> 4) & 0x07) + 1;
    t.nq = 1 + t.tseg1 + t.tseg2;
    t.samplePoint = 100.0 * (1 + t.tseg1) / t.nq;
    t.tqNs = 1e9 * t.brp / clockHz;
    *out = t;
    return true;
}

FdCanTiming PcanBackend::bestFdTiming(int clockHz, int bitrate, double preferredSamplePoint)
{
    FdCanTiming result;
    if(clockHz <= 0 || bitrate <= 0)
        return result;
    // Exact solutions always win over approximate ones: even a 0.5 % bit-rate
    // error can make a CAN FD node unable to communicate. Among exact/near
    // solutions prefer 8..64 quanta per bit and a sample point close to the
    // requested one.
    auto penalty = [preferredSamplePoint](const FdCanTiming &t) -> double
    {
        const int nq = 1 + t.tseg1 + t.tseg2;
        double p = std::fabs(t.samplePoint - preferredSamplePoint);
        if(nq < 8 || nq > 64)
            p += 1000.0;
        return p;
    };
    bool haveExact = false;
    bool haveApprox = false;
    FdCanTiming approximate;
    for(int brp = 1; brp <= 1024; ++brp)
    {
        const qint64 denom = static_cast<qint64>(brp) * bitrate;
        if(denom <= 0)
            continue;
        if(clockHz % denom == 0)
        {
            const int totalNq = static_cast<int>(clockHz / denom);
            if(totalNq < 4 || totalNq > 385)
                continue;
            FdCanTiming t;
            if(!buildFdTimingForTotalNq(brp, totalNq, bitrate, preferredSamplePoint, &t))
                continue;
            if(!haveExact || penalty(t) < penalty(result) - 1e-9)
            {
                result = t;
                haveExact = true;
            }
        }
        else if(!haveExact)
        {
            const int totalNq = qRound(static_cast<double>(clockHz) / static_cast<double>(denom));
            if(totalNq < 4 || totalNq > 385)
                continue;
            const double actualBitrate = static_cast<double>(clockHz) / (static_cast<double>(brp) * totalNq);
            if(std::fabs(actualBitrate - bitrate) / bitrate > 0.005)
                continue;
            FdCanTiming t;
            if(!buildFdTimingForTotalNq(brp, totalNq, bitrate, preferredSamplePoint, &t))
                continue;
            t.bitrate = qRound(actualBitrate);
            if(!haveApprox || penalty(t) < penalty(approximate) - 1e-9)
            {
                approximate = t;
                haveApprox = true;
            }
        }
    }
    return haveExact ? result : approximate;
}

QVector<FdCanTiming> PcanBackend::fdTimings(int clockHz, int bitrate)
{
    QVector<FdCanTiming> result;
    static const double targets[] = {50.0, 60.0, 65.0, 70.0, 75.0, 80.0, 85.0, 87.5, 90.0};
    for(double target : targets)
    {
        FdCanTiming t = bestFdTiming(clockHz, bitrate, target);
        if(t.brp <= 0)
            continue;
        bool duplicate = false;
        for(const FdCanTiming &existing : result)
        {
            if(existing.brp == t.brp && existing.tseg1 == t.tseg1 && existing.tseg2 == t.tseg2)
            {
                duplicate = true;
                break;
            }
        }
        if(!duplicate)
            result.append(t);
    }
    std::sort(result.begin(), result.end(), [](const FdCanTiming &a, const FdCanTiming &b)
    {
        return a.samplePoint < b.samplePoint;
    });
    return result;
}

QString PcanBackend::buildFdBitrate(int clockMHz, const FdCanTiming &nominal, const FdCanTiming &data)
{
    if(clockMHz <= 0 || nominal.brp <= 0 || data.brp <= 0)
        return QString();
    return QStringLiteral("f_clock_mhz=%1,nom_brp=%2,nom_tseg1=%3,nom_tseg2=%4,nom_sjw=%5,"
                          "data_brp=%6,data_tseg1=%7,data_tseg2=%8,data_sjw=%9")
        .arg(clockMHz)
        .arg(nominal.brp).arg(nominal.tseg1).arg(nominal.tseg2).arg(nominal.sjw)
        .arg(data.brp).arg(data.tseg1).arg(data.tseg2).arg(data.sjw);
}

PcanBackend::PcanBackend()
    : m_lib(libraryPath())
{
    load();
}

PcanBackend::~PcanBackend()
{
    uninitialize();
}

bool PcanBackend::load()
{
    if(m_loaded)
        return true;
    if(!m_lib.load())
        return false;
    m_fnInitialize = resolve<FnInitialize>("CAN_Initialize");
    m_fnInitializeFD = resolve<FnInitializeFD>("CAN_InitializeFD");
    m_fnUninitialize = resolve<FnUninitialize>("CAN_Uninitialize");
    m_fnRead = resolve<FnRead>("CAN_Read");
    m_fnReadFD = resolve<FnReadFD>("CAN_ReadFD");
    m_fnWrite = resolve<FnWrite>("CAN_Write");
    m_fnWriteFD = resolve<FnWriteFD>("CAN_WriteFD");
    m_fnGetValue = resolve<FnGetValue>("CAN_GetValue");
    m_fnGetErrorText = resolve<FnGetErrorText>("CAN_GetErrorText");
    m_loaded = m_fnInitialize && m_fnUninitialize && m_fnRead && m_fnWrite;
    if(!m_loaded)
        m_lib.unload();
    return m_loaded;
}

bool PcanBackend::initialize(quint16 handle, quint32 baud, bool fd, const QString &fdBitrate, QString *error)
{
    m_lastError.clear();
    if(!m_loaded && !load())
    {
        m_lastError = QObject::tr("Cannot load PCANBasic.dll. Please install the PEAK PCAN-Basic driver.");
        if(error) *error = m_lastError;
        return false;
    }
    if(m_initialized)
        uninitialize();
    quint32 status = PCAN_ERROR_OK;
    bool useFdApi = false;
    if(fd)
    {
        if(!m_fnInitializeFD)
        {
            m_lastError = QObject::tr("PCANBasic.dll does not support CAN FD (CAN_InitializeFD missing).");
            if(error) *error = m_lastError;
            return false;
        }
        QByteArray bitrate = fdBitrate.trimmed().toLatin1();
        if(bitrate.isEmpty())
            bitrate = defaultFdBitrate().toLatin1();
        status = m_fnInitializeFD(handle, bitrate.constData());
        if(status == PCAN_ERROR_OK)
            useFdApi = true;
        else if(!deviceSupportsFd(handle))
            m_lastError = QObject::tr("This PCAN channel does not support CAN FD. Select CAN (classic) mode instead.");
    }
    else
    {
        status = m_fnInitialize(handle, static_cast<quint16>(baud), 0, 0, 0);
    }
    if(status != PCAN_ERROR_OK)
    {
        if(m_lastError.isEmpty())
            m_lastError = QObject::tr("PCAN initialize failed: %1").arg(errorText(status));
        if(error) *error = m_lastError;
        return false;
    }
    m_handle = handle;
    m_fd = fd;
    m_useFdApi = useFdApi;
    m_initialized = true;
    return true;
}

void PcanBackend::uninitialize()
{
    if(m_initialized && m_fnUninitialize)
        m_fnUninitialize(m_handle);
    m_initialized = false;
    m_useFdApi = false;
    m_fd = false;
}

bool PcanBackend::readFrame(CanFrame *frame, quint32 *statusOut)
{
    if(!m_initialized || !frame)
        return false;
    if(m_useFdApi && m_fnReadFD)
    {
        TPCANMsgFD msg;
        std::memset(&msg, 0, sizeof(msg));
        quint64 timestamp = 0;
        quint32 status = m_fnReadFD(m_handle, &msg, &timestamp);
        if(statusOut) *statusOut = status;
        if(status != PCAN_ERROR_OK)
            return false;
        frame->id = msg.ID;
        frame->extended = (msg.MSGTYPE & PCAN_MESSAGE_EXTENDED) != 0;
        frame->fd = (msg.MSGTYPE & PCAN_MESSAGE_FD) != 0;
        frame->rtr = (msg.MSGTYPE & PCAN_MESSAGE_RTR) != 0;
        int len = fdDlcToLength(msg.DLC);
        frame->data = QByteArray(reinterpret_cast<const char *>(msg.DATA), len);
        frame->timestamp = QDateTime::currentMSecsSinceEpoch();
        return true;
    }
    TPCANMsg msg;
    std::memset(&msg, 0, sizeof(msg));
    TPCANTimestamp ts;
    std::memset(&ts, 0, sizeof(ts));
    quint32 status = m_fnRead(m_handle, &msg, &ts);
    if(statusOut) *statusOut = status;
    if(status != PCAN_ERROR_OK)
        return false;
    frame->id = msg.ID;
    frame->extended = (msg.MSGTYPE & PCAN_MESSAGE_EXTENDED) != 0;
    frame->fd = false;
    frame->rtr = (msg.MSGTYPE & PCAN_MESSAGE_RTR) != 0;
    int len = qMin<int>(msg.LEN, 8);
    frame->data = QByteArray(reinterpret_cast<const char *>(msg.DATA), len);
    frame->timestamp = QDateTime::currentMSecsSinceEpoch();
    return true;
}

bool PcanBackend::writeFrame(const CanFrame &frame, QString *error)
{
    m_lastError.clear();
    if(!m_initialized)
    {
        m_lastError = QObject::tr("PCAN channel is not initialized.");
        if(error) *error = m_lastError;
        return false;
    }
    quint32 status = PCAN_ERROR_OK;
    if(m_useFdApi && m_fnWriteFD)
    {
        TPCANMsgFD msg;
        std::memset(&msg, 0, sizeof(msg));
        msg.ID = frame.id;
        msg.MSGTYPE = frame.extended ? PCAN_MESSAGE_EXTENDED : 0;
        if(frame.rtr) msg.MSGTYPE |= PCAN_MESSAGE_RTR;
        if(m_fd)
        {
            // CAN FD channel: mark frames as FD with BRS to use the configured
            // data phase bit timing.
            msg.MSGTYPE |= PCAN_MESSAGE_FD;
            if(!frame.rtr)
                msg.MSGTYPE |= PCAN_MESSAGE_BRS;
            msg.DLC = lengthToFdDlc(frame.data.size());
            std::memcpy(msg.DATA, frame.data.constData(), qBound(0, frame.data.size(), 64));
        }
        else
        {
            // Classic CAN over the FD API: no FD/BRS flags, classic 0..8 bytes.
            if(frame.data.size() > 8)
            {
                m_lastError = QObject::tr("Classic CAN frame cannot exceed 8 bytes; enable CAN FD for longer frames.");
                if(error) *error = m_lastError;
                return false;
            }
            msg.DLC = static_cast<quint8>(qBound(0, frame.data.size(), 8));
            std::memcpy(msg.DATA, frame.data.constData(), qBound(0, frame.data.size(), 8));
        }
        status = m_fnWriteFD(m_handle, &msg);
    }
    else
    {
        if(frame.data.size() > 8)
        {
            m_lastError = QObject::tr("Classic CAN frame cannot exceed 8 bytes; enable CAN FD for longer frames.");
            if(error) *error = m_lastError;
            return false;
        }
        TPCANMsg msg;
        std::memset(&msg, 0, sizeof(msg));
        msg.ID = frame.id;
        msg.MSGTYPE = frame.extended ? PCAN_MESSAGE_EXTENDED : 0;
        if(frame.rtr) msg.MSGTYPE |= PCAN_MESSAGE_RTR;
        msg.LEN = static_cast<quint8>(qMin(frame.data.size(), 8));
        std::memcpy(msg.DATA, frame.data.constData(), qMin(frame.data.size(), 8));
        status = m_fnWrite(m_handle, &msg);
    }
    if(status != PCAN_ERROR_OK)
    {
        m_lastError = QObject::tr("PCAN write failed: %1").arg(errorText(status));
        if(error) *error = m_lastError;
        return false;
    }
    return true;
}
