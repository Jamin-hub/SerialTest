#ifndef PCANBACKEND_H
#define PCANBACKEND_H

#include <QLibrary>
#include <QString>
#include <QStringList>
#include <QByteArray>
#include <QVector>
#include "protocol.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// Bit timing description for classic CAN (SJA1000 style BTR0/BTR1 registers).
struct ClassicCanTiming
{
    quint8 btr0 = 0;
    quint8 btr1 = 0;
    double samplePoint = 0.0; // percent
    double tqNs = 0.0;
    int nq = 0;
    int sjw = 0;
    int brp = 0;
    int tseg1 = 0;
    int tseg2 = 0;

    quint16 btr0btr1() const { return static_cast<quint16>((static_cast<quint16>(btr0) << 8) | btr1); }
};

// Bit timing description for CAN FD (nominal or data phase).
struct FdCanTiming
{
    int brp = 0;
    int tseg1 = 0;
    int tseg2 = 0;
    int sjw = 0;
    int bitrate = 0;
    double samplePoint = 0.0; // percent
};

struct PcanChannel
{
    quint16 handle = 0;
    QString name;
    quint32 condition = 0;

    bool isOccupied() const;
};

// Windows-only wrapper around PEAK PCAN-Basic (PCANBasic.dll), loaded dynamically
// so the application still runs when the PEAK driver is not installed.
class PcanBackend
{
public:
    // Standard BTR0BTR1 bitrates (8 MHz clock)
    enum BaudRate
    {
        Baud1M   = 0x0014,
        Baud500K = 0x001C,
        Baud250K = 0x011C,
        Baud125K = 0x031C,
        Baud100K = 0x432F,
        Baud50K  = 0x472F,
        Baud20K  = 0x532F,
        Baud10K  = 0x672F
    };

    static bool isAvailable();
    static QString libraryPath();
    static QString errorText(quint32 status);
    static bool isChannelPresent(quint16 handle);
    // Only channels whose hardware is actually present are returned.
    static QVector<PcanChannel> presentChannels();
    static QStringList channelList(); // "<handle>:<name>" for present channels only
    static QString defaultFdBitrate();
    static QString channelName(quint16 handle);
    static bool deviceSupportsFd(quint16 handle);
    static int classicBitrate(quint16 btr, double *samplePoint = nullptr);
    // FD bit-timing string that emulates classic CAN timing on FD-capable hardware.
    static QString buildClassicOnFdBitrate(quint16 btr);

    // Bit timing helpers (PCAN-View style configuration)
    static QVector<ClassicCanTiming> classicTimings(int clockHz, int bitrate);
    static ClassicCanTiming bestClassicTiming(int clockHz, int bitrate, double preferredSamplePoint);
    static bool parseClassicBtr(quint16 btr, int clockHz, ClassicCanTiming *out);
    static QVector<FdCanTiming> fdTimings(int clockHz, int bitrate);
    static FdCanTiming bestFdTiming(int clockHz, int bitrate, double preferredSamplePoint);
    static QString buildFdBitrate(int clockMHz, const FdCanTiming &nominal, const FdCanTiming &data);

    PcanBackend();
    ~PcanBackend();

    bool available() const { return m_loaded; }
    bool isInitialized() const { return m_initialized; }
    quint16 handle() const { return m_handle; }
    bool isFd() const { return m_fd; }
    bool usesFdApi() const { return m_useFdApi; }

    bool initialize(quint16 handle, quint32 baud, bool fd, const QString &fdBitrate, QString *error = nullptr);
    void uninitialize();
    bool readFrame(CanFrame *frame, quint32 *statusOut = nullptr);
    bool writeFrame(const CanFrame &frame, QString *error = nullptr);
    QString lastError() const { return m_lastError; }

private:
    bool load();
    template<typename T> T resolve(const char *name)
    {
        return reinterpret_cast<T>(m_lib.resolve(name));
    }

    QLibrary m_lib;
    bool m_loaded = false;
    bool m_initialized = false;
    bool m_fd = false;       // channel configured for CAN FD frames
    bool m_useFdApi = false; // initialized with CAN_InitializeFD (read/write via FD API)
    quint16 m_handle = 0;
    QString m_lastError;

    typedef quint32 (WINAPI *FnInitialize)(quint16, quint16, quint8, quint32, quint16);
    typedef quint32 (WINAPI *FnInitializeFD)(quint16, const char *);
    typedef quint32 (WINAPI *FnUninitialize)(quint16);
    typedef quint32 (WINAPI *FnRead)(quint16, void *, void *);
    typedef quint32 (WINAPI *FnReadFD)(quint16, void *, void *);
    typedef quint32 (WINAPI *FnWrite)(quint16, void *);
    typedef quint32 (WINAPI *FnWriteFD)(quint16, void *);
    typedef quint32 (WINAPI *FnGetValue)(quint16, quint16, void *, quint32);
    typedef quint32 (WINAPI *FnGetErrorText)(quint32, quint16, char *, quint16);

    FnInitialize m_fnInitialize = nullptr;
    FnInitializeFD m_fnInitializeFD = nullptr;
    FnUninitialize m_fnUninitialize = nullptr;
    FnRead m_fnRead = nullptr;
    FnReadFD m_fnReadFD = nullptr;
    FnWrite m_fnWrite = nullptr;
    FnWriteFD m_fnWriteFD = nullptr;
    FnGetValue m_fnGetValue = nullptr;
    FnGetErrorText m_fnGetErrorText = nullptr;
};

#endif // PCANBACKEND_H
