#pragma once

#include "ModbusConnection.h"

#include <QList>
#include <QMetaType>

#include <functional>
#include <memory>
#include <optional>

namespace mb {

/// Limits of a scan, so that exploring never floods a slow device.
struct ScanBudget {
    int maxRequests = 500;
    int maxTimeouts = 2; ///< after this many timeouts nothing more is read

    friend bool operator==(const ScanBudget &, const ScanBudget &) = default;
};

/// What is known about one address.
struct ScanCell {
    enum class State : quint8 {
        NotTried, ///< the budget ended, the scan was stopped or the connection was lost first
        Value,    ///< read; see value
        PairOnly, ///< refused alone but read together with a neighbour; see value
        Refused,  ///< the device answers with an exception; see exceptionCode
        NoReply,  ///< the request for this address (or for its group) got no reply
    };
    State state = State::NotTried;
    quint16 value = 0;     ///< Value and PairOnly; 0/1 in bit areas
    /// Refused; also NotTried when a longer request that included this address was refused.
    int exceptionCode = 0;

    friend bool operator==(const ScanCell &, const ScanCell &) = default;
};

struct ScanResult {
    Area area = Area::HoldingRegister;
    quint16 start = 0;
    QList<ScanCell> cells; ///< cells[i] = address start + i
    int requests = 0;
    int timeouts = 0; ///< requests without a reply from the device (gateway exceptions included)
    /// Largest count of one request the device accepted, when it refused a longer one with
    /// exception 3 (illegal data value); 0 = no such limit was met.
    int learnedMaxCount = 0;
    /// Nothing was left to try: no NotTried cell, and every refused register was also tried as
    /// part of a pair.
    bool complete = false;
    bool cancelled = false;
    /// Why the scan ended early, when an error ended it (ConnectionLost, NotConnected,
    /// InvalidArgument for a bad range or a scan already running); ok() otherwise.
    ModbusResult error;
};

/// Finds which addresses of a range a device serves, with few requests. Pure logic: the caller
/// sends the requests, one at a time.
///
///     RegisterScan scan(area, start, count, budget);
///     while (auto request = scan.next())
///         scan.answer(<result of reading request>, values);
///     use(scan.result());
///
/// - The range is read in chunks of the protocol maximum (125 registers, 2000 bits). A chunk
///   refused with exception 3 halves the chunk size for the rest of the scan (not below 1). When a
///   single address is refused with 3 too, 3 is taken as "missing address" from then on.
/// - Exception 1 (illegal function) before anything was read, and the gateway exceptions 10 and 11,
///   refuse the whole request without splitting it; 10 and 11 count as timeouts.
/// - A chunk refused with another exception is split in halves, down to single addresses. A
///   register refused alone is tried again as a pair with the next one, then with the previous
///   one (inside the range, unless that neighbour is known to be readable alone or that very pair was
///   refused before); when a pair is read, both its registers that were refused alone are PairOnly.
///   No pairs in bit areas.
/// - A timeout marks the whole request NoReply without splitting it, and the scan goes on behind it;
///   at budget.maxTimeouts it ends.
/// - Chunks are read in address order before any refused one is split, so a small budget still gives
///   an overview of the whole range.
/// - ConnectionLost and NotConnected end the scan (error). Other errors count as Refused with
///   exception code 0.
/// Range: count 1..2000 registers or 1..8000 bits, inside 0..65535; otherwise next() is empty from
/// the start and error is InvalidArgument.
class RegisterScan
{
public:
    struct Request {
        quint16 address = 0;
        int count = 0;
    };
    static constexpr int kMaxRegisters = 2000;
    static constexpr int kMaxBits = 8000;

    RegisterScan(Area area, quint16 start, int count, const ScanBudget &budget);
    ~RegisterScan();
    RegisterScan(RegisterScan &&) noexcept;
    RegisterScan &operator=(RegisterScan &&) noexcept;

    /// The next read to send; empty when the scan has ended. Calling it again without answer()
    /// gives the same request.
    std::optional<Request> next();
    /// The outcome of the request given by next(). `values` holds its count values when ok.
    void answer(const ModbusResult &result, const QList<quint16> &values);
    /// Ends the scan: next() is empty from now on and the result is marked cancelled.
    void cancel();
    /// Addresses decided so far (not NotTried), for a progress bar.
    int decided() const;
    /// The present result; final once next() is empty.
    ScanResult result() const;

private:
    struct Private;
    std::unique_ptr<Private> d;
};

/// Runs a whole scan with a blocking read function (tests, simple callers).
using ScanReadFn = std::function<ModbusResult(Area area, quint16 address, int count, QList<quint16> &out)>;
ScanResult scanRange(Area area, quint16 start, int count, const ScanReadFn &read, const ScanBudget &budget);

} // namespace mb

Q_DECLARE_METATYPE(mb::ScanBudget)
Q_DECLARE_METATYPE(mb::ScanResult)
