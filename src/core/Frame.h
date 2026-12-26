#pragma once

#include "ModbusConnection.h"

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QMetaType>
#include <QString>

namespace mb {

/// Why a request was sent.
enum class FrameOrigin : quint8 {
    Poll,    ///< the poll cycle (block reads and their per-tag fallback)
    Write,   ///< a write of the user
    Read,    ///< a one-off read (encoding detection, Add tag)
    Explore, ///< the register explorer
};

/// "Poll" / "Write" / "Read" / "Explore" (translated).
QString toString(FrameOrigin origin);

/// One exchange with the device: the bytes really sent and received (Modbus TCP: the 7-byte MBAP
/// header, then the PDU).
struct FrameRecord {
    quint64 seq = 0; ///< 1, 2, 3... for the life of the ModbusConnection
    QDateTime sentAt; ///< local time of the request
    FrameOrigin origin = FrameOrigin::Poll;
    QByteArray request; ///< never empty
    QByteArray reply;   ///< everything received for this request; empty = no reply
    double replyMs = -1.0; ///< time from the request to the complete reply; -1 without a reply
    ModbusResult result;   ///< what the caller was told
    int skippedReplies = 0; ///< replies with another transaction id that came meanwhile, not kept
};

/// A labelled run of bytes of a frame.
struct FrameField {
    int offset = 0;
    int length = 0;
    QString name;  ///< translated, e.g. "Function"
    QString value; ///< e.g. "03 (read holding registers)"

    friend bool operator==(const FrameField &, const FrameField &) = default;
};

/// Splits a frame into its fields, in byte order, covering every byte exactly once: Transaction,
/// Protocol, Length, Unit, Function, then per function code Address, Count, Byte count, Value(s)
/// or Exception. Works on any bytes: what is missing gives no field, and what is not understood (or
/// comes after the end the frame announces) is one last field "Unexpected bytes".
/// - Addresses are shown with the numbering base: "99 (HR 100)" for protocol address 99, base 1.
/// - Register data: one field per register, name "HR 100" (known from `request`), value
///   "0x4251 = 16977"; coil data: one field per byte, name "CO 1-8", value "1 0 0 1 0 0 0 0"
///   (lowest address first; only the bits asked for).
/// - Exception codes with their meaning: "02 (illegal data address)".
/// request: the request a reply belongs to; empty (or itself malformed) = data fields are named
/// "Register 1", "Register 2"... Ignored when !isReply.
QList<FrameField> decodeFrame(const QByteArray &bytes, bool isReply, const QByteArray &request,
                              int addressBase);

/// One line for the list: "FC03 read HR 100-109", "FC05 write CO 12 = ON", "FC06 write HR 100 =
/// 125", "FC16 write HR 100-101", followed for a failed exchange by " · " and the reason:
/// "exception 02: illegal data address", "no reply", or the message of the result.
QString frameSummary(const FrameRecord &record, int addressBase);

/// "00 01 00 00 00 06 01 03 00 63 00 0A" (upper case, space separated).
QString hexText(const QByteArray &bytes);

/// True for the function codes 05, 06, 15 and 16.
bool isWriteRequest(const FrameRecord &record);

/// True when the request touches a register or bit of [first, first + count) in `area` (reads and
/// writes; false for a request that is not understood).
bool touches(const FrameRecord &record, Area area, int first, int count);

} // namespace mb

Q_DECLARE_METATYPE(mb::FrameRecord)
