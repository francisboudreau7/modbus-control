#include "Frame.h"

#include <QCoreApplication>

namespace mb {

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

QList<FrameField> decodeFrame(const QByteArray &, bool, const QByteArray &, int)
{
    return {};
}

QString frameSummary(const FrameRecord &, int)
{
    return {};
}

QString hexText(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toHex(' ').toUpper());
}

bool isWriteRequest(const FrameRecord &)
{
    return false;
}

bool touches(const FrameRecord &, Area, int, int)
{
    return false;
}

} // namespace mb
