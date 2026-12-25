#include "RegisterScan.h"

namespace mb {

struct RegisterScan::Private {
    ScanResult result;
};

RegisterScan::RegisterScan(Area area, quint16 start, int count, const ScanBudget &)
    : d(std::make_unique<Private>())
{
    d->result.area = area;
    d->result.start = start;
    d->result.cells.resize(qMax(0, count));
}

RegisterScan::~RegisterScan() = default;
RegisterScan::RegisterScan(RegisterScan &&) noexcept = default;
RegisterScan &RegisterScan::operator=(RegisterScan &&) noexcept = default;

std::optional<RegisterScan::Request> RegisterScan::next()
{
    return std::nullopt;
}

void RegisterScan::answer(const ModbusResult &, const QList<quint16> &) {}

void RegisterScan::cancel()
{
    d->result.cancelled = true;
}

int RegisterScan::decided() const
{
    return 0;
}

ScanResult RegisterScan::result() const
{
    return d->result;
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
