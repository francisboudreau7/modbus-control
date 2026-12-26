#pragma once

#include "BlockPlanner.h"
#include "Frame.h"
#include "ModbusConnection.h"
#include "RegisterScan.h"
#include "SampleBatch.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>

#include <array>
#include <memory>

class QTimer;

namespace mb {

enum class ConnectionState : quint8 {
    Disconnected,
    Connecting,
    Connected,
    Reconnecting, ///< connection lost; retrying with backoff (0.5 s doubling, max 10 s)
};

QString toString(ConnectionState state);

/// Owns the ModbusConnection and polls it. Lives on its own QThread: create it, call
/// moveToThread(), and talk to it only through queued signals/slots. All slots are
/// safe to invoke in any state.
///
/// Each poll cycle (every pollPeriodMs, measured start-to-start; a cycle that overruns
/// starts the next one immediately) first serves queued writes, then reads every
/// planned block and emits exactly one samplesReady() with one TagSample per tag.
/// A failed block marks its tags with the matching Quality; a ConnectionLost error
/// ends the cycle, marks remaining tags Disconnected and enters Reconnecting.
/// v1.3.4: coil and discrete-input tags are polled like registers (FC01/FC02 blocks, each value
/// 0/1; TagSample::raw 0/1), and messages name them "CO n" / "DI n".
/// When a block of more than one tag fails with a Modbus exception (a device may refuse some
/// registers, e.g. one half of a 32-bit value, but serve the others), each of its tags is read
/// on its own in the same cycle so every tag gets its own quality, and the block keeps being
/// read per tag until the next setTags() or (re)connect. Timeouts and lost connections do not
/// trigger this fallback.
class PollWorker : public QObject
{
    Q_OBJECT
public:
    explicit PollWorker(QObject *parent = nullptr);
    ~PollWorker() override;

    /// Result of a multi-register (FC16) write as reported to the client: a Modbus exception 1
    /// (illegal function) gets the hint " The device does not accept FC16 (write multiple
    /// registers), which 32-bit values and multi-register writes need." appended to its message.
    /// Anything else is returned unchanged.
    static ModbusResult withFc16Hint(ModbusResult result);

public slots:
    /// Connects (or reconnects with new settings) and starts polling. Starts a new time
    /// base (emits timeBaseReset) if none exists yet.
    void connectTo(const mb::ConnectionSettings &settings);
    /// Stops polling and closes the connection. Pending writes fail with NotConnected.
    void disconnectFrom();
    /// Replaces the tag list and re-plans the read blocks.
    void setTags(const QList<mb::Tag> &tags);
    /// Starts a new time base: t restarts at 0 and timeBaseReset() is emitted.
    void resetTimeBase();
    /// 0 or 1: register numbers in messages are shown as protocol address + base, matching
    /// the UI's register numbering. Does not affect what is read or written.
    void setAddressBase(int base);
    /// Queues a write of consecutive holding registers starting at `address`;
    /// 1 value -> FC06, more -> ONE FC16 request covering all registers (atomic: the
    /// device never holds half old, half new).
    /// Answered by exactly one writeFinished(requestId, ...).
    void writeRegisters(quint64 requestId, quint16 address, const QList<quint16> &values);
    /// v1.3.4: queues a write of consecutive coils starting at `address` (value != 0 = ON);
    /// 1 value -> FC05, more -> ONE FC15 request. Served in the same queue and order as
    /// writeRegisters, answered by exactly one writeFinished(requestId, ...). An FC15 refused with
    /// exception 1 gets the hint " The device does not accept FC15 (write multiple coils)."
    void writeCoils(quint64 requestId, quint16 address, const QList<quint16> &values);
    /// Queues a one-off read of `count` (1..125; v1.3.4: 1..2000 for bit areas, values 0/1)
    /// consecutive registers (or bits) of `area` starting at
    /// `address` (address + count <= 65536), served between poll cycles like writes (before the
    /// next cycle's reads). Not part of polling and never shown in samples. Answered by exactly
    /// one readFinished(requestId, ...): on success result.ok() and `values` has `count` registers;
    /// otherwise the error (NotConnected when not Connected, or on disconnect while queued;
    /// InvalidArgument for a bad count/range) and empty `values`. A failed one-off read never
    /// changes the connection state, except ConnectionLost, which is handled like a failed poll.
    void readRegisters(quint64 requestId, mb::Area area, quint16 address, int count);
    /// Explores a range (see RegisterScan) while polling goes on. Each step is one request, sent
    /// after the queued writes and one-off reads, in the free time between poll cycles: a cycle
    /// that is due always goes first, and when the cycles leave no free time one request is sent
    /// after each. Answered by exactly one scanFinished(requestId, ...). One scan at a time: another
    /// one asked for meanwhile finishes at once with InvalidArgument; when not Connected, with
    /// NotConnected. A disconnect ends the scan with NotConnected, a lost connection with
    /// ConnectionLost (then handled like a failed poll); cells read before that are kept.
    void scanRegisters(quint64 requestId, mb::Area area, quint16 start, int count,
                       const mb::ScanBudget &budget);
    /// Ends the scan with this id after the request in progress (result cancelled); ignored for
    /// any other id.
    void cancelScan(quint64 requestId);

signals:
    void stateChanged(mb::ConnectionState state, const QString &detail);
    void timeBaseReset(const QDateTime &wallClockAtZero);
    void samplesReady(const mb::SampleBatch &batch);
    void writeFinished(quint64 requestId, const mb::ModbusResult &result);
    void readFinished(quint64 requestId, const mb::ModbusResult &result, const QList<quint16> &values);
    /// At most every 100 ms while a scan runs; decided addresses of the total.
    void scanProgress(quint64 requestId, int decided, int total);
    void scanFinished(quint64 requestId, const mb::ScanResult &result);
    /// Every exchange with the device, in order, in groups: at most one signal per 100 ms, the last
    /// ones before a disconnect included. Origins: Poll, Write, Read, Explore.
    void framesReady(const QList<mb::FrameRecord> &frames);
    /// Human-readable message for the status bar (block errors, reconnect attempts).
    void message(const QString &text);

private:
    struct PendingWrite {
        quint64 id = 0;
        quint16 address = 0;
        QList<quint16> values;
        bool coils = false; ///< coil write (FC05/FC15) instead of holding registers
    };

    struct PendingRead {
        quint64 id = 0;
        Area area = Area::HoldingRegister;
        quint16 address = 0;
        int count = 0;
    };

    /// The scan in progress.
    struct ActiveScan {
        quint64 id = 0;
        RegisterScan scan;
        QElapsedTimer progressShown; ///< since the last scanProgress; invalid before the first
    };

    void setState(ConnectionState state, const QString &detail);
    int nextBackoffMs();
    void attemptConnect(bool firstAttempt);
    void enterReconnecting(const QString &reason);
    void closeConnection();
    void stopTimers();
    void onPollTimer();
    void onReconnectTimer();
    void scheduleNextPoll(double cycleStartMs);
    void serveWrites();
    static ModbusResult withFc15Hint(ModbusResult result);
    ModbusResult readArea(FrameOrigin origin, Area area, quint16 address, quint16 count,
                          QList<quint16> &out);
    void scanStep();
    /// Sends the scan's next request and hands the answer to it.
    void sendScanRequest();
    /// True when a request that takes as long as the slowest recent reply would be done before
    /// the next poll cycle.
    bool fitsBeforeNextCycle() const;
    /// Ends the scan, if any, with scanFinished; `error` is reported unless the scan has its own.
    void finishScan(const ModbusResult &error = {});
    void collectFrame(const FrameRecord &record);
    void flushFrames();
    void drainWrites();
    void serveReads();
    void servePending(); ///< queued writes, then queued reads
    void failAllReads(const ModbusResult &result);
    void failAllWrites(const ModbusResult &result);
    void emitDisconnectedBatch(double t);
    void pollCycle(double t);
    void emitBlockMessage(const QString &text);
    double nowMs() const { return m_clock.isValid() ? m_clock.nsecsElapsed() / 1.0e6 : 0.0; }
    int periodMs() const;
    QString endpoint() const;

    std::unique_ptr<ModbusConnection> m_conn;
    ConnectionSettings m_settings;
    QList<Tag> m_tags;
    QHash<TagId, int> m_tagIndex;
    QList<ReadBlock> m_blocks;
    QSet<int> m_perTagBlocks; ///< indices into m_blocks that are read tag by tag
    QTimer *m_timer = nullptr;          ///< poll (or disconnected-gap) cycle, single shot
    QTimer *m_reconnectTimer = nullptr; ///< backoff retry, single shot
    QElapsedTimer m_clock;
    ConnectionState m_state = ConnectionState::Disconnected;
    QList<PendingWrite> m_writes;
    QList<PendingRead> m_reads;
    bool m_writePassQueued = false;
    int m_backoffStep = 0;
    int m_addressBase = 0;
    /// When each block/tag error text was last shown (several failing tags each repeat at most
    /// every kMessageRepeatMs).
    QHash<QString, QElapsedTimer> m_blockMessageTimes;

    std::unique_ptr<ActiveScan> m_scan;
    QTimer *m_scanTimer = nullptr; ///< next scan step, single shot
    /// A poll cycle has run and no scan request has followed it yet: the next one is sent even
    /// if there is no free time for it.
    bool m_scanOwed = false;
    std::array<double, 8> m_replyTimes{}; ///< ms, the last replies; 0 = none yet
    size_t m_replyTimeIndex = 0;
    QList<FrameRecord> m_frames;    ///< not yet given to framesReady
    QTimer *m_frameTimer = nullptr; ///< sends m_frames, single shot
};
} // namespace mb

Q_DECLARE_METATYPE(mb::ConnectionState)
