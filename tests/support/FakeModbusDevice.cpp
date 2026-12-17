#include "FakeModbusDevice.h"

#include <QMetaObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <mutex>

namespace mbtest {

namespace {
quint16 get16(const QByteArray &b, int at)
{
    return static_cast<quint16>((static_cast<quint8>(b[at]) << 8) | static_cast<quint8>(b[at + 1]));
}
void put16(QByteArray &out, quint16 v)
{
    out.append(static_cast<char>(v >> 8));
    out.append(static_cast<char>(v & 0xFF));
}
QByteArray withMbap(const QByteArray &request, const QByteArray &pdu)
{
    QByteArray out = request.left(4); // transaction id + protocol id
    put16(out, static_cast<quint16>(pdu.size() + 1));
    out.append(request.at(6)); // unit id
    out.append(pdu);
    return out;
}

void sendReply(const QPointer<QTcpSocket> &socket, const FakeReply &reply)
{
    if (!socket)
        return;
    const auto finish = [socket, reply] {
        if (socket && reply.closeAfter) {
            socket->flush();
            socket->disconnectFromHost();
        }
    };
    if (reply.splitAt >= 0 && reply.splitAt < reply.bytes.size()) {
        socket->write(reply.bytes.left(reply.splitAt));
        socket->flush();
        QTimer::singleShot(reply.splitDelayMs, socket.data(), [socket, reply, finish] {
            if (!socket)
                return;
            socket->write(reply.bytes.mid(reply.splitAt));
            socket->flush();
            finish();
        });
        return;
    }
    if (!reply.bytes.isEmpty()) {
        socket->write(reply.bytes);
        socket->flush();
    }
    finish();
}
} // namespace

struct FakeModbusDevice::Impl
{
    QThread thread;
    QObject *context = nullptr; // lives in `thread`
    QTcpServer *server = nullptr;
    mutable std::mutex mutex;
    Responder responder;
    std::atomic<int> requests{0};
    std::atomic<int> connections{0};
    quint16 port = 0;

    Responder currentResponder() const
    {
        std::lock_guard lock(mutex);
        return responder;
    }

    void onReadyRead(QTcpSocket *socket, QByteArray &buffer)
    {
        buffer.append(socket->readAll());
        while (buffer.size() >= 6) {
            const int length = get16(buffer, 4);
            QByteArray frame;
            if (length < 2 || length > 260) {
                frame = buffer; // not plausible: pass what arrived
                buffer.clear();
            } else if (buffer.size() < 6 + length) {
                return; // wait for the rest
            } else {
                frame = buffer.left(6 + length);
                buffer.remove(0, 6 + length);
            }
            ++requests;
            const Responder r = currentResponder();
            const FakeReply reply = r ? r(frame) : FakeReply{};
            const QPointer<QTcpSocket> ps(socket);
            if (reply.delayMs > 0)
                QTimer::singleShot(reply.delayMs, socket, [ps, reply] { sendReply(ps, reply); });
            else
                sendReply(ps, reply);
        }
    }
};

FakeModbusDevice::FakeModbusDevice() : d(std::make_unique<Impl>())
{
    d->responder = [](const QByteArray &request) {
        return FakeReply{validReply(request, [](int address) { return static_cast<quint16>(address); })};
    };
}

FakeModbusDevice::~FakeModbusDevice()
{
    if (d->context) {
        QObject *context = d->context;
        QMetaObject::invokeMethod(context, [context] { delete context; }, Qt::BlockingQueuedConnection);
        d->context = nullptr;
    }
    d->thread.quit();
    d->thread.wait();
}

bool FakeModbusDevice::start(quint16 port)
{
    if (d->context)
        return false;
    d->thread.start();
    d->context = new QObject;
    d->context->moveToThread(&d->thread);
    bool ok = false;
    Impl *impl = d.get();
    QMetaObject::invokeMethod(
        d->context,
        [impl, port, &ok] {
            impl->server = new QTcpServer(impl->context);
            ok = impl->server->listen(QHostAddress::LocalHost, port);
            impl->port = ok ? impl->server->serverPort() : 0;
            QObject::connect(impl->server, &QTcpServer::newConnection, impl->server, [impl] {
                while (QTcpSocket *socket = impl->server->nextPendingConnection()) {
                    ++impl->connections;
                    auto buffer = std::make_shared<QByteArray>();
                    QObject::connect(socket, &QTcpSocket::readyRead, socket,
                                     [impl, socket, buffer] { impl->onReadyRead(socket, *buffer); });
                    QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                }
            });
        },
        Qt::BlockingQueuedConnection);
    return ok;
}

quint16 FakeModbusDevice::port() const
{
    return d->port;
}

void FakeModbusDevice::setResponder(Responder responder)
{
    std::lock_guard lock(d->mutex);
    d->responder = std::move(responder);
}

int FakeModbusDevice::requestCount() const
{
    return d->requests.load();
}

int FakeModbusDevice::connectionCount() const
{
    return d->connections.load();
}

QByteArray FakeModbusDevice::validReply(const QByteArray &request,
                                        const std::function<quint16(int address)> &registerValue)
{
    if (request.size() < 8)
        return {};
    const quint8 fc = static_cast<quint8>(request[7]);
    const QByteArray data = request.mid(8);
    QByteArray pdu(1, static_cast<char>(fc));
    const auto exception = [&](quint8 code) {
        QByteArray e;
        e.append(static_cast<char>(fc | 0x80));
        e.append(static_cast<char>(code));
        return withMbap(request, e);
    };
    switch (fc) {
    case 0x01:
    case 0x02: {
        if (data.size() < 4)
            return exception(3);
        const int addr = get16(data, 0);
        const int count = get16(data, 2);
        if (count < 1 || count > 2000)
            return exception(3);
        const int nBytes = (count + 7) / 8;
        pdu.append(static_cast<char>(nBytes));
        QByteArray bits(nBytes, '\0');
        for (int i = 0; i < count; ++i) {
            if (registerValue(addr + i) != 0)
                bits[i / 8] = static_cast<char>(static_cast<quint8>(bits[i / 8]) | (1u << (i % 8)));
        }
        pdu.append(bits);
        return withMbap(request, pdu);
    }
    case 0x03:
    case 0x04: {
        if (data.size() < 4)
            return exception(3);
        const int addr = get16(data, 0);
        const int count = get16(data, 2);
        if (count < 1 || count > 125)
            return exception(3);
        pdu.append(static_cast<char>(count * 2));
        for (int i = 0; i < count; ++i)
            put16(pdu, registerValue(addr + i));
        return withMbap(request, pdu);
    }
    case 0x05:
    case 0x06:
        if (data.size() < 4)
            return exception(3);
        return withMbap(request, request.mid(7, 5));
    case 0x0F:
    case 0x10:
        if (data.size() < 4)
            return exception(3);
        return withMbap(request, request.mid(7, 5));
    default:
        return exception(1);
    }
}

} // namespace mbtest
