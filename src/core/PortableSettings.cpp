#include "PortableSettings.h"

namespace mb {

bool enablePortableSettings(const QString &exeDir)
{
    Q_UNUSED(exeDir);
    return false; // stub
}

QString portableSettingsDir()
{
    return {};
}

} // namespace mb
