#include "UltimateAnalysis.h"

#include <algorithm>

// v1.4.1 stubs (contracts; implemented by the ultimate-analysis task). tuneUltimate() and
// toString(UltimateRule) are declared in Tuning.h and defined here.

namespace mb {

QString toString(UltimateRule rule)
{
    switch (rule) {
    case UltimateRule::ZieglerNichols: return QStringLiteral("Ziegler-Nichols (closed loop)");
    case UltimateRule::TyreusLuyben: return QStringLiteral("Tyreus-Luyben");
    case UltimateRule::SomeOvershoot: return QStringLiteral("Some overshoot");
    case UltimateRule::NoOvershoot: return QStringLiteral("No overshoot");
    }
    return {};
}

QList<TuningRow> tuneUltimate(double Ku, double Pu, UltimateRule rule)
{
    Q_UNUSED(Ku);
    Q_UNUSED(Pu);
    Q_UNUSED(rule);
    return {};
}

UltimateResult analyzeUltimate(const Recorder &recorder, TagId pvTag, TagId coTag, double t1,
                               double t2, const UltimateSettings &settings, double coRangeMin,
                               double coRangeMax)
{
    Q_UNUSED(recorder);
    Q_UNUSED(pvTag);
    Q_UNUSED(coTag);
    Q_UNUSED(coRangeMin);
    Q_UNUSED(coRangeMax);
    UltimateResult r;
    r.test = settings.test;
    r.t1 = std::min(t1, t2);
    r.t2 = std::max(t1, t2);
    r.error = QStringLiteral("Not implemented");
    return r;
}

} // namespace mb
