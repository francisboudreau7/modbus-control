#include "ProcessModel.h"

#include "FlowProcess.h"
#include "LevelProcess.h"
#include "TemperatureProcess.h"

namespace mbloop {

QString processId(ProcessKind kind)
{
    switch (kind) {
    case ProcessKind::Level: return QStringLiteral("level");
    case ProcessKind::Flow: return QStringLiteral("flow");
    case ProcessKind::Temperature: return QStringLiteral("temperature");
    }
    return QStringLiteral("level");
}

bool processKindFromId(const QString &id, ProcessKind *kind)
{
    for (ProcessKind k : {ProcessKind::Level, ProcessKind::Flow, ProcessKind::Temperature}) {
        if (id == processId(k)) {
            if (kind)
                *kind = k;
            return true;
        }
    }
    return false;
}

std::unique_ptr<ProcessModel> createProcess(ProcessKind kind, quint32 seed)
{
    std::unique_ptr<ProcessModel> p;
    switch (kind) {
    case ProcessKind::Level: p = std::make_unique<LevelProcess>(seed); break;
    case ProcessKind::Flow: p = std::make_unique<FlowProcess>(seed); break;
    case ProcessKind::Temperature: p = std::make_unique<TemperatureProcess>(seed); break;
    }
    p->reset(50.0);
    return p;
}

} // namespace mbloop
