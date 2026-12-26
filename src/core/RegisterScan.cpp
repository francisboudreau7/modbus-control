#include "RegisterScan.h"

#include <QCoreApplication>

#include <algorithm>
#include <deque>
#include <limits>
#include <vector>

namespace mb {

namespace {

constexpr int kRegisterChunk = 125; // protocol maximum of one read
constexpr int kBitChunk = 2000;
constexpr int kIllegalFunction = 1;
constexpr int kIllegalDataValue = 3;

/// Exceptions of a gateway: no path to the device, or the device behind it does not answer.
bool isGatewayException(int code)
{
    return code == 10 || code == 11;
}

/// A run of addresses still to read, as offsets from the start of the range.
struct Segment {
    int first = 0;
    int count = 0;
};

} // namespace

// Order of the requests: first the chunks of the range in address order (`chunks`), then the
// refused ones in halves (`halves`, first in first out). A register refused alone waits in
// `pairs` until it is known whether its neighbour is readable alone, and is then tried with it
// before the next half.
struct RegisterScan::Private {
    enum class Source : quint8 { Chunks, Halves, Pair };
    struct Outstanding {
        Source source = Source::Chunks;
        Segment segment;
    };

    ScanResult result;
    ScanBudget budget;
    std::deque<Segment> chunks;
    std::deque<Segment> halves;
    std::vector<int> pairs;
    std::vector<bool> pairTried; ///< by the offset of the first register of the pair
    std::optional<Outstanding> outstanding;
    int chunkSize = kRegisterChunk;
    int decided = 0;
    int largestAccepted = 0;
    int smallestTooLong = std::numeric_limits<int>::max(); ///< count refused with exception 3
    bool accepted = false;         ///< at least one request was accepted
    bool lengthIsAddress = false;  ///< exception 3 is this device's answer to a missing address
    bool valid = true;
    bool ended = false;

    void set(int offset, ScanCell::State state, quint16 value = 0, int exceptionCode = 0)
    {
        ScanCell &cell = result.cells[offset];
        if (cell.state == ScanCell::State::NotTried)
            ++decided;
        cell = {state, value, exceptionCode};
    }

    std::optional<Segment> nextPair()
    {
        using State = ScanCell::State;
        const int size = int(result.cells.size());
        for (auto it = pairs.begin(); it != pairs.end();) {
            const int offset = *it;
            bool waiting = false;
            // A device that refused two registers as too long cannot serve any pair.
            if (result.cells.at(offset).state == State::Refused && smallestTooLong > 2) {
                for (const int other : {offset + 1, offset - 1}) {
                    const int first = std::min(offset, other);
                    if (other < 0 || other >= size || pairTried[size_t(first)])
                        continue;
                    const State state = result.cells.at(other).state;
                    if (state == State::Value)
                        continue;
                    if (state == State::NotTried) {
                        waiting = true;
                        break;
                    }
                    return Segment{first, 2};
                }
            }
            if (waiting)
                ++it;
            else
                it = pairs.erase(it);
        }
        return std::nullopt;
    }

    std::optional<Outstanding> pick()
    {
        const auto front = [this](const std::deque<Segment> &queue) {
            return Segment{queue.front().first, std::min(queue.front().count, chunkSize)};
        };
        if (!chunks.empty())
            return Outstanding{Source::Chunks, front(chunks)};
        if (const auto pair = nextPair())
            return Outstanding{Source::Pair, *pair};
        if (!halves.empty())
            return Outstanding{Source::Halves, front(halves)};
        return std::nullopt;
    }

    static void consume(std::deque<Segment> &queue, int count)
    {
        queue.front().first += count;
        queue.front().count -= count;
        if (queue.front().count <= 0)
            queue.pop_front();
    }

    void answer(const Outstanding &request, const ModbusResult &reply, const QList<quint16> &values)
    {
        const Segment segment = request.segment;
        const bool isPair = request.source == Source::Pair;
        std::deque<Segment> &queue = request.source == Source::Chunks ? chunks : halves;
        if (isPair)
            pairTried[size_t(segment.first)] = true;
        ++result.requests;

        if (reply.error == ModbusError::ConnectionLost || reply.error == ModbusError::NotConnected) {
            result.error = reply;
            ended = true;
            return;
        }

        const int code = reply.error == ModbusError::Exception ? reply.exceptionCode : 0;
        if (code == kIllegalDataValue && segment.count == 1 && !lengthIsAddress) {
            // One address is never too long: this device says 3 for a missing address.
            lengthIsAddress = true;
            chunkSize = isBitArea(result.area) ? kBitChunk : kRegisterChunk;
            smallestTooLong = std::numeric_limits<int>::max();
        }
        const bool tooLong = code == kIllegalDataValue && segment.count > 1 && !lengthIsAddress;
        if (tooLong)
            smallestTooLong = std::min(smallestTooLong, segment.count);
        if (tooLong && !isPair) {
            chunkSize = segment.count / 2; // the same addresses are asked again, fewer at a time
            return;
        }
        if (!isPair)
            consume(queue, segment.count);

        if (reply.error == ModbusError::Timeout) {
            ++result.timeouts;
            // The registers of a pair have already answered alone: that answer is kept.
            if (!isPair) {
                for (int i = 0; i < segment.count; ++i)
                    set(segment.first + i, ScanCell::State::NoReply);
            }
            if (result.timeouts >= budget.maxTimeouts)
                ended = true;
            return;
        }

        if (reply.ok() && values.size() >= segment.count) {
            accepted = true;
            largestAccepted = std::max(largestAccepted, segment.count);
            const ScanCell::State state = isPair ? ScanCell::State::PairOnly : ScanCell::State::Value;
            for (int i = 0; i < segment.count; ++i) {
                const quint16 value = isBitArea(result.area) ? quint16(values.at(i) != 0) : values.at(i);
                set(segment.first + i, state, value);
            }
            return;
        }

        if (isPair)
            return;
        // Not about the addresses: asking for fewer of them would not help.
        if ((code == kIllegalFunction && !accepted) || isGatewayException(code)) {
            for (int i = 0; i < segment.count; ++i)
                set(segment.first + i, ScanCell::State::Refused, 0, code);
            if (isGatewayException(code) && ++result.timeouts >= budget.maxTimeouts)
                ended = true;
            return;
        }
        if (segment.count > 1) {
            for (int i = 0; i < segment.count; ++i)
                result.cells[segment.first + i].exceptionCode = code; // still NotTried
            if (segment.count == 2)
                pairTried[size_t(segment.first)] = true; // this pair is refused: no need to ask again
            const int half = (segment.count + 1) / 2;
            halves.push_back({segment.first, half});
            halves.push_back({segment.first + half, segment.count - half});
            return;
        }
        set(segment.first, ScanCell::State::Refused, 0, code);
        if (!isBitArea(result.area))
            pairs.push_back(segment.first);
    }
};

RegisterScan::RegisterScan(Area area, quint16 start, int count, const ScanBudget &budget)
    : d(std::make_unique<Private>())
{
    d->result.area = area;
    d->result.start = start;
    d->budget = budget;
    d->chunkSize = isBitArea(area) ? kBitChunk : kRegisterChunk;
    const int maxCount = isBitArea(area) ? kMaxBits : kMaxRegisters;
    if (count < 1 || count > maxCount || int(start) + count > 65536) {
        d->valid = false;
        d->ended = true;
        d->result.error.error = ModbusError::InvalidArgument;
        d->result.error.message = QCoreApplication::translate("mb::RegisterScan", "Invalid address range");
        return;
    }
    d->result.cells.resize(count);
    d->pairTried.resize(size_t(count), false);
    d->chunks.push_back({0, count});
}

RegisterScan::~RegisterScan() = default;
RegisterScan::RegisterScan(RegisterScan &&) noexcept = default;
RegisterScan &RegisterScan::operator=(RegisterScan &&) noexcept = default;

std::optional<RegisterScan::Request> RegisterScan::next()
{
    if (d->ended)
        return std::nullopt;
    if (!d->outstanding) {
        if (d->result.requests >= d->budget.maxRequests)
            return std::nullopt;
        d->outstanding = d->pick();
        if (!d->outstanding)
            return std::nullopt;
    }
    const Segment &segment = d->outstanding->segment;
    return Request{quint16(d->result.start + segment.first), segment.count};
}

void RegisterScan::answer(const ModbusResult &result, const QList<quint16> &values)
{
    if (d->ended || !d->outstanding)
        return;
    const Private::Outstanding request = *d->outstanding;
    d->outstanding.reset();
    d->answer(request, result, values);
}

void RegisterScan::cancel()
{
    d->result.cancelled = true;
    d->outstanding.reset();
    d->ended = true;
}

int RegisterScan::decided() const
{
    return d->decided;
}

ScanResult RegisterScan::result() const
{
    ScanResult result = d->result;
    // Also with every address decided, pairs may be left to try when the budget ends.
    result.complete = d->valid && d->decided == int(result.cells.size()) && !d->outstanding && !d->pick();
    if (d->smallestTooLong != std::numeric_limits<int>::max() && d->largestAccepted < d->smallestTooLong)
        result.learnedMaxCount = d->largestAccepted;
    return result;
}

ScanResult scanRange(Area area, quint16 start, int count, const ScanReadFn &read, const ScanBudget &budget)
{
    RegisterScan scan(area, start, count, budget);
    while (const auto request = scan.next()) {
        QList<quint16> values;
        const ModbusResult result = read(area, request->address, request->count, values);
        scan.answer(result, values);
    }
    return scan.result();
}

} // namespace mb
