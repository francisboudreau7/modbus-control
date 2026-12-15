#pragma once

#include "ModbusConnection.h"
#include "StepAnalysis.h"
#include "Tag.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <utility>

namespace mb {

inline constexpr int kProjectFormatVersion = 1;

/// Contents of a .mbproj file (JSON, UTF-8).
///
/// {
///   "format": "modbus-control-project", "version": 1,
///   "connection": { "host": "...", "port": 502, "unitId": 1, "timeoutMs": 1000, "pollPeriodMs": 500 },
///   "nextTagId": 4,
///   "tags": [ { "id": 1, "name": "...", "area": "holding"|"input", "address": 0,
///               "type": "int16"|"uint16"|"int32"|"uint32"|"float32",
///               "byteOrder": "ABCD"|"CDAB"|"BADC"|"DCBA", "gain": 1.0, "offset": 0.0,
///               "unit": "", "color": "#RRGGBB", "plotted": true, "writable": false,
///               "axis": "left"|"right", "quickA": 0, "quickB": 1000 }, ... ],
///   "analysis": { "percents": [0, 28.3, 63.2], "reference": "cursor"|"mean", "referenceWindowS": 1,
///                 "smoothingS": 0, "modelPercents": [0, 63.2], "method": "smith",
///                 "pvTag": 1, "setpointTags": [1], "deltaCoTag": 0, "deltaCo": 0,
///                 "detailedLabels": false, "showModel": false, "guideLines": true,
///                 "pvRange": null, "coRange": [0, 100], "tuningRule": "zn", "lambdaS": 0,
///                 "timeUnit": "s" },
///   "yAxes": { "left": "auto", "right": [0, 100] }
/// }
///
/// Older files may contain "connection.singleRegisterWrites" (the removed FC06-only option): it
/// must still be a boolean when present, is otherwise ignored, and is never written.
/// "byteOrder" only matters for the 32-bit types (2 registers); it is written for every tag.
/// Missing fields take the defaults of ConnectionSettings / Tag (byteOrder defaults to
/// "ABCD"). The change from format version 1 that added the 32-bit types and "byteOrder"
/// is additive, so the version stays 1. nextTagId is always at least max(tag id) + 1.
///
/// Added in v1.3.4 (additive, the version stays 1): "area" "coil" and "discrete" (discrete input),
/// "type" "bool". typeFitsArea() must hold: "bool" with a bit area and only there; anything else
/// is rejected ("Tag <id>: type bool needs area coil or discrete" / "Tag <id>: area coil needs type
/// bool"). A tag without "type" in a bit area reads as bool. For bit tags gain, offset and
/// byteOrder are not written and are ignored (reset to the defaults) when read; "writable" is
/// kept only for coils (a discrete input reads as writable false). Older versions reject such
/// files with their unknown-area error.
///
/// Ranges (values outside them are rejected when loading): port 1..65535, unitId 0..247,
/// timeoutMs 100..60000, pollPeriodMs 100..60000, tag id >= 1, address 0..65535. A 32-bit
/// tag must also fit: address + 2 <= 65536, so address 65535 is only valid for 16-bit types.
///
/// "analyzed" (default false) and "analysis" (default AnalysisSettings{}: since v1.3.5 method
/// Smith and percents [0, 28.3, 63.2]; before, 0 / 63.2 %) were added in v1.1;
/// both are optional and additive, so the version stays 1. Every "analysis" key is
/// optional. Ranges: percents = array of 0..20 numbers each in [0, 100]; reference "cursor"
/// (CursorValue) or "mean" (WindowMean); referenceWindowS in (0, 3600]; smoothingS in
/// [0, 3600]; modelPercents = array of exactly 2 numbers a < b, both in [0, 100);
/// deltaCoTag integer >= 0 (may name a tag that no longer exists); deltaCo any finite
/// number; detailedLabels, showModel, guideLines booleans. Anything else is rejected.
///
/// Added in v1.2 (optional, additive): per tag "axis" ("left" default, "right") and
/// "quickA"/"quickB" (finite numbers; a missing key or null = no value; written only when
/// set).
///
/// Added in v1.2.1 (optional, additive): per tag "writeMin"/"writeMax" (finite numbers; missing
/// or null = no limit; written only when set; writeMin > writeMax is rejected).
///
/// Added in v1.2.2 (optional, additive): top-level "hiddenColumns", an array of tag-table column
/// keys (see TagTableModel::columnKey) hidden in the tag table. Missing -> compactHiddenColumns().
/// Always written. Entries must be strings (anything else is rejected); unknown keys are kept as
/// they are (the table ignores them), duplicates are dropped.
///
/// Added in v1.2.6 (optional, additive): "analysis" keys "pvTag" (integer >= 0), "setpointTags"
/// (array of integers >= 1), "method" ("0-63.2"|"smith"|"sundaresan"|"custom"), "pvRange" (null or
/// an array of 2 finite numbers [min, max]), "coRange" (array of 2 finite numbers; default
/// [0, 100]). min == max is accepted in both (the UI can produce a zero-width range): "pvRange"
/// then reads as not set (and is written as null for unset or equal ends); "coRange" keeps the
/// values and the UI treats a zero span as not set. "tuningRule" ("zn"|"cohen-coon"|"imc"|"simc"),
/// "lambdaS" (finite, >= 0), "timeUnit" ("s"|"min"); all written. Older files: without "method"
/// -> ZeroTo632 when modelPercents is [0, 63.2] (or missing), else Custom (this holds only when the
/// file has an "analysis" object; without one the AnalysisSettings{} defaults apply, Smith); without "pvTag" -> the
/// id of the first tag with "analyzed": true whose id is not "deltaCoTag" (the first analysed
/// tag if all are the CO; 0 if none); without "setpointTags" -> the ids of
/// every tag with "analyzed": true. "showModel" missing -> false (v1.3.3; it was true). The per-tag
/// "analyzed" is still read (it must be a boolean) but no longer written.
///
/// Added in v1.3.1 (optional, additive): top-level "yAxes": {"left": "auto" | [min, max],
/// "right": "auto" | [min, max]}; each key optional (missing = "auto"); [min, max] two finite
/// numbers with min < max, anything else rejected ("yAxes.left: must be \"auto\" or [min, max] with
/// min < max"). Always written.
///
/// Added in v1.3.3 (optional, additive): "analysis.modelColor" ("#RRGGBB" string, case-insensitive
/// on input, written as given by the UI; default "#202020"; anything else is rejected with
/// "analysis.modelColor: must be a colour \"#RRGGBB\"").
///
/// Added in v1.3.3 (optional, additive): top-level "locked" (boolean, default false; written only
/// when true; any other JSON type is rejected with "\"locked\" must be a boolean"): the teacher lock
/// of the tag configuration (Options > Lock tag configuration).
///
/// Added in v1.4.0 (optional, additive; all written, a missing key = the default): inside
/// "analysis": "mode" ("open"|"closed"), "spTag" (integer >= 0, 0 = typed setpoint; an id that
/// does not exist is kept, like "deltaCoTag"), "method" also accepts "tangent",
/// "compareMethods" (array of "0-63.2"|"smith"|"sundaresan"|"tangent"; "custom", unknown names and
/// duplicates are rejected), "tangentT632" (boolean),
/// "closedLoop": { "test": "setpoint"|"disturbance", "spBefore": number, "spAfter": number,
///   "band": number in (0, 50], "prediction": { "show": bool, "kp": number, "ti": number >= 0,
///   "td": number >= 0 }, "model": { "set": bool, "k": finite number (0 is accepted: the UI treats it as no model), "l": number >= 0,
///   "t": number > 0, "source": string }, "loadStep": finite number },
/// "controller": { "form": "ideal"|"series"|"parallel", "gain": "kp"|"pb",
///   "integral": "time"|"repeats" }. Errors name the key, e.g. "\"analysis.closedLoop.band\" must
/// be a number between 0 and 50".
///
/// Added in v1.4.1 (optional, additive; all written, a missing key = the default): inside
/// "analysis": "mode" also accepts "ultimate"; "processType" ("self-regulating"|"integrating");
/// "closedLoop.model.integrating" (boolean); "ultimate": { "test": "sustained"|"relay",
///   "ku": number > 0, "relayD": number >= 0, "relayH": number >= 0,
///   "rule": "zn"|"tyreus-luyben"|"some-overshoot"|"no-overshoot" };
/// "kept": array of at most kMaxKeptResults objects { "label": string, "processType":
///   "self-regulating"|"integrating", "method": method name as "method" (written for both types),
///   "c1": number, "c2": number, "pvAtStart": number, "deltaCo": nonzero number, "deltaPv": number,
///   "gain": nonzero number, "l": number, "t": number >= 0, "fit": number >= 0 or null }, all
///   finite. Errors name the key with its index, e.g. "\"analysis.kept[2].gain\" must be a nonzero
///   number".
///
/// Added in v1.2.3 (optional, additive): per tag "encodingVerified" (boolean, default true; written
/// only when false) and "confirmed16Bit" (boolean, default false; written only when true). Any
/// other JSON type is rejected.
/// Column keys hidden by the tag table's compact view: "raw", "gain", "offset", "byteOrder",
/// "axis", "color", "writeMin", "writeMax", "quickA", "quickB" (in this order).
QStringList compactHiddenColumns();

/// A fixed Y-axis range of the Trend (min < max, finite); nullopt = Auto (auto-scale).
using YRange = std::optional<std::pair<double, double>>;

struct Project {
    ConnectionSettings connection;
    QList<Tag> tags;
    TagId nextTagId = 1;
    /// 0 or 1: how register numbers are shown and entered in the UI (1 = numbers as printed
    /// in device manuals such as the ABB CM50's). Tag addresses are always stored zero-based.
    /// JSON top-level key "addressBase" (optional, default 0; other values are rejected).
    int addressBase = 0;
    /// Analysis tab settings (JSON top-level key "analysis").
    AnalysisSettings analysis;
    /// Tag-table columns hidden in this project (column keys; JSON "hiddenColumns").
    QStringList hiddenColumns = compactHiddenColumns();
    /// Trend Y-axis ranges (JSON top-level "yAxes", see the v1.3.1 paragraph above).
    YRange yLeft;
    YRange yRight;
    /// v1.3.3: the tag configuration is locked (JSON top-level "locked", see above).
    bool locked = false;

    friend bool operator==(const Project &, const Project &) = default;
};

QByteArray projectToJson(const Project &project);
/// Fails (nullopt + error) on invalid JSON, wrong "format", version > kProjectFormatVersion,
/// unknown enum strings, or duplicate tag ids.
std::optional<Project> projectFromJson(const QByteArray &json, QString *error = nullptr);

bool saveProject(const QString &path, const Project &project, QString *error = nullptr);
std::optional<Project> loadProject(const QString &path, QString *error = nullptr);

} // namespace mb
