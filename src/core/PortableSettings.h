#pragma once

#include <QString>

namespace mb {

/// Marker file name. When a file with this name exists in the executable's folder, Modbus
/// Control and the Loop Simulator keep their settings in INI files in that folder instead of
/// the Windows registry (portable copy from the zip).
inline constexpr char kPortableMarker[] = "portable.txt";

/// Name of the settings sub-folder created next to the executable in portable mode.
inline constexpr char kPortableSettingsFolder[] = "settings";

/// Turns on portable settings when `exeDir` contains kPortableMarker and the folder
/// `exeDir/settings` exists or can be created and a probe file can be written in it (the probe
/// is removed again). Then calls QSettings::setDefaultFormat(QSettings::IniFormat) and
/// QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, <that folder>) and returns
/// true; portableSettingsDir() returns the absolute folder from then on.
/// Otherwise (no marker, read-only folder, empty `exeDir`) it changes nothing and returns false:
/// settings stay in the registry, as for an installed copy.
///
/// Call it once, after the Q(Core)Application exists and before any QSettings is built.
/// Settings must then be opened with the default constructor or with
/// QSettings(QSettings::defaultFormat(), QSettings::UserScope, org, app):
/// QSettings(org, app) always uses the registry and ignores the default format.
bool enablePortableSettings(const QString &exeDir);

/// Absolute settings folder while portable settings are on; empty otherwise.
QString portableSettingsDir();

} // namespace mb
