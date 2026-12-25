#include "TracePanel.h"

namespace mb {

struct TracePanel::Private {
    QList<FrameRecord> records;
};

TracePanel::TracePanel(QWidget *parent) : QWidget(parent), d(std::make_unique<Private>()) {}
TracePanel::~TracePanel() = default;

void TracePanel::addFrames(const QList<FrameRecord> &frames)
{
    d->records += frames;
    if (d->records.size() > kMaxRecords)
        d->records.remove(0, d->records.size() - kMaxRecords);
}

void TracePanel::clear()
{
    d->records.clear();
}

void TracePanel::setAddressBase(int) {}
void TracePanel::setSelectedTag(const std::optional<Tag> &) {}

QList<FrameRecord> TracePanel::records() const
{
    return d->records;
}

QString TracePanel::text() const
{
    return {};
}

} // namespace mb
