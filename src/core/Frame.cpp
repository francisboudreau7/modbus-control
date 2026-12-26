#include "Frame.h"

#include <QCoreApplication>
#include <QStringList>

#include <algorithm>
#include <optional>

namespace mb {

namespace {

constexpr int kHeaderSize = 7; // MBAP: transaction, protocol, length, unit

int byteAt(const QByteArray &bytes, int offset)
{
    return static_cast<quint8>(bytes.at(offset));
}

int wordAt(const QByteArray &bytes, int offset)
{
    return (byteAt(bytes, offset) << 8) | byteAt(bytes, offset + 1);
}

QString twoDigits(int code)
{
    return QStringLiteral("%1").arg(code, 2, 10, QLatin1Char('0'));
}

QString hexWord(int word)
{
    return QStringLiteral("0x") + QStringLiteral("%1").arg(word, 4, 16, QLatin1Char('0')).toUpper();
}

bool isKnownFunction(int function)
{
    return (function >= 1 && function <= 6) || function == 15 || function == 16;
}

/// The area a known function code works on.
Area functionArea(int function)
{
    switch (function) {
    case 2: return Area::DiscreteInput;
    case 3:
    case 6:
    case 16: return Area::HoldingRegister;
    case 4: return Area::InputRegister;
    default: return Area::Coil; // 1, 5, 15
    }
}

QString functionText(int function)
{
    switch (function) {
    case 1: return QCoreApplication::translate("mb::Frame", "read coils");
    case 2: return QCoreApplication::translate("mb::Frame", "read discrete inputs");
    case 3: return QCoreApplication::translate("mb::Frame", "read holding registers");
    case 4: return QCoreApplication::translate("mb::Frame", "read input registers");
    case 5: return QCoreApplication::translate("mb::Frame", "write single coil");
    case 6: return QCoreApplication::translate("mb::Frame", "write single register");
    case 15: return QCoreApplication::translate("mb::Frame", "write multiple coils");
    case 16: return QCoreApplication::translate("mb::Frame", "write multiple registers");
    default: return QCoreApplication::translate("mb::Frame", "unknown function");
    }
}

/// The meaning of an exception code, the same texts as in the error messages of the connection
/// (same translation context), starting with a lower case letter.
QString exceptionText(int code)
{
    QString text;
    switch (code) {
    case 1: text = QCoreApplication::translate("mb::ModbusConnection", "Illegal function"); break;
    case 2: text = QCoreApplication::translate("mb::ModbusConnection", "Illegal data address"); break;
    case 3: text = QCoreApplication::translate("mb::ModbusConnection", "Illegal data value"); break;
    case 4: text = QCoreApplication::translate("mb::ModbusConnection", "Slave device or server failure"); break;
    case 5: text = QCoreApplication::translate("mb::ModbusConnection", "Acknowledge"); break;
    case 6: text = QCoreApplication::translate("mb::ModbusConnection", "Slave device or server is busy"); break;
    case 7: text = QCoreApplication::translate("mb::ModbusConnection", "Negative acknowledge"); break;
    case 8: text = QCoreApplication::translate("mb::ModbusConnection", "Memory parity error"); break;
    case 10: text = QCoreApplication::translate("mb::ModbusConnection", "Gateway path unavailable"); break;
    case 11: text = QCoreApplication::translate("mb::ModbusConnection", "Target device failed to respond"); break;
    default: return QCoreApplication::translate("mb::Frame", "unknown exception code");
    }
    if (!text.isEmpty())
        text[0] = text.at(0).toLower();
    return text;
}

/// What a well-formed request asks for.
struct RequestInfo {
    int function = 0;
    int address = 0;
    int count = 0;
    int value = 0; ///< FC05 and FC06
};

/// Empty when the request is not a complete, consistent request of a known function.
std::optional<RequestInfo> parseRequest(const QByteArray &bytes)
{
    const int size = int(bytes.size());
    if (size < 12 || wordAt(bytes, 2) != 0 || wordAt(bytes, 4) != size - 6)
        return std::nullopt;
    RequestInfo info;
    info.function = byteAt(bytes, 7);
    if (!isKnownFunction(info.function))
        return std::nullopt;
    info.address = wordAt(bytes, 8);
    const int word = wordAt(bytes, 10);
    if (info.function == 5 || info.function == 6) {
        if (size != 12)
            return std::nullopt;
        info.count = 1;
        info.value = word;
        return info;
    }
    info.count = word;
    if (info.count < 1)
        return std::nullopt;
    if (info.function <= 4)
        return size == 12 ? std::optional(info) : std::nullopt;
    const int needed = info.function == 15 ? (info.count + 7) / 8 : 2 * info.count;
    if (size != 13 + needed || byteAt(bytes, 12) != needed)
        return std::nullopt;
    return info;
}

QString addressText(Area area, int address, int addressBase)
{
    return QStringLiteral("%1 (%2 %3)").arg(address).arg(areaPrefix(area)).arg(address + addressBase);
}

QString rangeText(Area area, int address, int count, int addressBase)
{
    QString text = areaPrefix(area) + QLatin1Char(' ') + QString::number(address + addressBase);
    if (count > 1)
        text += QLatin1Char('-') + QString::number(address + addressBase + count - 1);
    return text;
}

/// Takes fields from the front of a frame, never past the end the frame announces.
class Decoder
{
public:
    Decoder(const QByteArray &bytes, int addressBase)
        : m_bytes(bytes), m_base(addressBase), m_end(int(bytes.size()))
    {
    }

    bool has(int length) const { return m_pos + length <= m_end; }
    int byte() const { return byteAt(m_bytes, m_pos); }
    int word() const { return wordAt(m_bytes, m_pos); }

    void add(int length, const QString &name, const QString &value)
    {
        m_fields.append({m_pos, length, name, value});
        m_pos += length;
    }

    /// MBAP header; false when the frame ends inside it or before the function code.
    bool header()
    {
        if (!has(2))
            return false;
        add(2, QCoreApplication::translate("mb::Frame", "Transaction"), QString::number(word()));
        if (!has(2))
            return false;
        add(2, QCoreApplication::translate("mb::Frame", "Protocol"), QString::number(word()));
        if (!has(2))
            return false;
        const int announced = 6 + word();
        add(2, QCoreApplication::translate("mb::Frame", "Length"), QString::number(word()));
        m_end = std::max(m_pos, std::min(m_end, announced));
        if (!has(1))
            return false;
        add(1, QCoreApplication::translate("mb::Frame", "Unit"), QString::number(byte()));
        return has(1);
    }

    bool address(Area area, int &address)
    {
        if (!has(2))
            return false;
        address = word();
        add(2, QCoreApplication::translate("mb::Frame", "Address"), addressText(area, address, m_base));
        return true;
    }

    bool count(int &count)
    {
        if (!has(2))
            return false;
        count = word();
        add(2, QCoreApplication::translate("mb::Frame", "Count"), QString::number(count));
        return true;
    }

    void singleValue(Area area)
    {
        if (!has(2))
            return;
        const int value = word();
        QString meaning = QString::number(value);
        if (isBitArea(area))
            meaning = value == 0xFF00 ? bitText(1) : value == 0 ? bitText(0) : QString();
        const QString text = meaning.isEmpty() ? hexWord(value) : hexWord(value) + QStringLiteral(" = ") + meaning;
        add(2, QCoreApplication::translate("mb::Frame", "Value"), text);
    }

    /// Byte count and the data it announces. address and count are -1 when not known.
    void data(Area area, int address, int count)
    {
        if (!has(1))
            return;
        const int byteCount = byte();
        add(1, QCoreApplication::translate("mb::Frame", "Byte count"), QString::number(byteCount));
        const int dataEnd = std::min(m_end, m_pos + byteCount);
        const bool known = address >= 0 && count >= 0;
        if (!isBitArea(area)) {
            for (int i = 0; m_pos + 2 <= dataEnd && (!known || i < count); ++i) {
                const QString name = known
                    ? rangeText(area, address + i, 1, m_base)
                    : QCoreApplication::translate("mb::Frame", "Register %1").arg(i + 1);
                add(2, name, hexWord(word()) + QStringLiteral(" = ") + QString::number(word()));
            }
            return;
        }
        for (int first = 0; m_pos + 1 <= dataEnd && (!known || first < count); first += 8) {
            const int bits = known ? std::min(8, count - first) : 8;
            QStringList values;
            for (int bit = 0; bit < bits; ++bit)
                values.append(QString::number((byte() >> bit) & 1));
            const QString name = known
                ? rangeText(area, address + first, bits, m_base)
                : QCoreApplication::translate("mb::Frame", "Bits %1-%2").arg(first + 1).arg(first + 8);
            add(1, name, values.join(QLatin1Char(' ')));
        }
    }

    /// The fields, with whatever was not taken as one last field.
    QList<FrameField> finish()
    {
        const int size = int(m_bytes.size());
        if (m_pos < size) {
            m_fields.append({m_pos, size - m_pos,
                             QCoreApplication::translate("mb::Frame", "Unexpected bytes"),
                             hexText(m_bytes.mid(m_pos))});
        }
        return m_fields;
    }

private:
    const QByteArray &m_bytes;
    int m_base;
    int m_pos = 0;
    int m_end;
    QList<FrameField> m_fields;
};

void decodePdu(Decoder &decoder, bool isReply, const QByteArray &request)
{
    const int code = decoder.byte();
    const QString functionName = QCoreApplication::translate("mb::Frame", "Function");

    if (isReply && (code & 0x80)) {
        decoder.add(1, functionName,
                    //: %1 = the function byte in hexadecimal, %2 = what the refused request asked for
                    QCoreApplication::translate("mb::Frame", "0x%1 (exception, %2)")
                        .arg(QString::number(code, 16).toUpper(), functionText(code & 0x7F)));
        if (decoder.has(1)) {
            const int exception = decoder.byte();
            decoder.add(1, QCoreApplication::translate("mb::Frame", "Exception"),
                        QStringLiteral("%1 (%2)").arg(twoDigits(exception), exceptionText(exception)));
        }
        return;
    }

    decoder.add(1, functionName, QStringLiteral("%1 (%2)").arg(twoDigits(code), functionText(code)));
    if (!isKnownFunction(code))
        return;
    const Area area = functionArea(code);
    int address = -1;
    int count = -1;

    if (code == 5 || code == 6) {
        if (decoder.address(area, address))
            decoder.singleValue(area);
    } else if (!isReply) {
        if (decoder.address(area, address) && decoder.count(count) && (code == 15 || code == 16))
            decoder.data(area, address, count);
    } else if (code <= 4) {
        const auto asked = parseRequest(request);
        if (asked && asked->function == code) {
            address = asked->address;
            count = asked->count;
        }
        decoder.data(area, address, count);
    } else if (decoder.address(area, address)) {
        decoder.count(count);
    }
}

} // namespace

QString toString(FrameOrigin origin)
{
    switch (origin) {
    case FrameOrigin::Poll:
        return QCoreApplication::translate("mb::Frame", "Poll");
    case FrameOrigin::Write:
        return QCoreApplication::translate("mb::Frame", "Write");
    case FrameOrigin::Read:
        return QCoreApplication::translate("mb::Frame", "Read");
    case FrameOrigin::Explore:
        return QCoreApplication::translate("mb::Frame", "Explore");
    }
    return {};
}

QList<FrameField> decodeFrame(const QByteArray &bytes, bool isReply, const QByteArray &request,
                              int addressBase)
{
    Decoder decoder(bytes, addressBase);
    if (decoder.header())
        decodePdu(decoder, isReply, request);
    return decoder.finish();
}

QString frameSummary(const FrameRecord &record, int addressBase)
{
    QString summary;
    if (const auto asked = parseRequest(record.request)) {
        const QString code = twoDigits(asked->function);
        const Area area = functionArea(asked->function);
        const QString where = rangeText(area, asked->address, asked->count, addressBase);
        if (asked->function <= 4) {
            summary = QCoreApplication::translate("mb::Frame", "FC%1 read %2").arg(code, where);
        } else if (asked->function == 5 || asked->function == 6) {
            QString value = QString::number(asked->value);
            if (asked->function == 5) {
                value = asked->value == 0xFF00 ? bitText(1)
                        : asked->value == 0    ? bitText(0)
                                               : hexWord(asked->value);
            }
            summary = QCoreApplication::translate("mb::Frame", "FC%1 write %2 = %3").arg(code, where, value);
        } else {
            summary = QCoreApplication::translate("mb::Frame", "FC%1 write %2").arg(code, where);
        }
    } else if (record.request.size() > kHeaderSize) {
        summary = QCoreApplication::translate("mb::Frame", "FC%1 request")
                      .arg(twoDigits(byteAt(record.request, kHeaderSize)));
    } else {
        summary = QCoreApplication::translate("mb::Frame", "Incomplete request");
    }

    const ModbusResult &result = record.result;
    if (result.ok())
        return summary;
    QString reason;
    if (result.error == ModbusError::Exception) {
        reason = QCoreApplication::translate("mb::Frame", "exception %1: %2")
                     .arg(twoDigits(result.exceptionCode), exceptionText(result.exceptionCode));
    } else if (record.reply.isEmpty()
               && (result.error == ModbusError::Timeout || result.message.isEmpty())) {
        reason = record.skippedReplies > 0
            ? QCoreApplication::translate("mb::Frame", "only replies with another transaction id")
            : QCoreApplication::translate("mb::Frame", "no reply");
    } else if (!result.message.isEmpty()) {
        reason = result.message;
    } else {
        reason = QCoreApplication::translate("mb::Frame", "failed");
    }
    return summary + QStringLiteral(" \u00B7 ") + reason;
}

QString hexText(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toHex(' ').toUpper());
}

bool isWriteRequest(const FrameRecord &record)
{
    if (record.request.size() <= kHeaderSize)
        return false;
    const int function = byteAt(record.request, kHeaderSize);
    return function == 5 || function == 6 || function == 15 || function == 16;
}

bool touches(const FrameRecord &record, Area area, int first, int count)
{
    const auto asked = parseRequest(record.request);
    if (!asked || count <= 0 || functionArea(asked->function) != area)
        return false;
    return asked->address < qint64(first) + count && first < asked->address + asked->count;
}

} // namespace mb
