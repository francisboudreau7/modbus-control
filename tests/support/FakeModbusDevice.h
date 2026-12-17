#pragma once

// Scripted Modbus TCP "device" for client tests: a TCP server on 127.0.0.1 (port 0 = any free
// port) running in its own thread, so a blocking client in the test thread can talk to it. For
// each request frame it receives, it asks the responder what to send back. Malformed, late,
// split or missing replies and closed connections are all possible.

#include <QByteArray>

#include <functional>
#include <memory>

namespace mbtest {

/// What the device does with one request.
struct FakeReply
{
    QByteArray bytes;       ///< sent as they are (may be empty: no reply)
    int delayMs = 0;        ///< wait before sending
    int splitAt = -1;       ///< >= 0: send bytes[0, splitAt), wait splitDelayMs, then the rest
    int splitDelayMs = 0;
    bool closeAfter = false; ///< close the connection after sending (or instead, with no bytes)
};

class FakeModbusDevice
{
public:
    /// Called in the device thread with one whole request frame (MBAP included: it is cut by
    /// the MBAP length; a request whose length is not plausible is passed as whatever arrived).
    using Responder = std::function<FakeReply(const QByteArray &requestFrame)>;

    FakeModbusDevice();
    ~FakeModbusDevice(); ///< stops the thread, closes every connection
    FakeModbusDevice(const FakeModbusDevice &) = delete;
    FakeModbusDevice &operator=(const FakeModbusDevice &) = delete;

    /// Listens on 127.0.0.1:port and starts the thread. False when listening failed.
    bool start(quint16 port = 0);
    quint16 port() const;
    /// Replaces the responder (thread-safe; applies to the next request).
    void setResponder(Responder responder);
    /// Requests received so far (thread-safe).
    int requestCount() const;
    /// Connections accepted so far (thread-safe).
    int connectionCount() const;

    /// A well-formed reply to `requestFrame` for FC01-06, FC15, FC16: register values from
    /// `registerValue(address)` (bits: value != 0), echo for writes. Useful as the base of a
    /// responder that then breaks one field.
    static QByteArray validReply(const QByteArray &requestFrame,
                                 const std::function<quint16(int address)> &registerValue);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace mbtest
