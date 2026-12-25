#include "MetaTypes.h"

#include "Frame.h"
#include "ModbusConnection.h"
#include "PollWorker.h"
#include "RegisterScan.h"
#include "SampleBatch.h"

#include <QMetaType>

namespace mb {

void registerMetaTypes()
{
    qRegisterMetaType<mb::TagSample>();
    qRegisterMetaType<mb::SampleBatch>();
    qRegisterMetaType<mb::ConnectionSettings>();
    qRegisterMetaType<mb::ModbusResult>();
    qRegisterMetaType<mb::ConnectionState>();
    qRegisterMetaType<mb::Tag>();
    qRegisterMetaType<mb::Area>();
    qRegisterMetaType<QList<mb::Tag>>();
    qRegisterMetaType<QList<quint16>>();
    qRegisterMetaType<mb::FrameRecord>();
    qRegisterMetaType<QList<mb::FrameRecord>>();
    qRegisterMetaType<mb::ScanBudget>();
    qRegisterMetaType<mb::ScanResult>();
}

} // namespace mb
