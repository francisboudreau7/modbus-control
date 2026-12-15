#include "UltimateAnalysis.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

// The Ultimate test analysis (PV peaks, Pu, amplitude, Ku) and the closed-loop tuning rules.
// tuneUltimate() and toString(UltimateRule) are declared in Tuning.h and defined here.

namespace mb {

namespace {

constexpr double kPi = 3.14159265358979323846;

TuningRow row(ControllerKind kind, std::optional<double> kp = std::nullopt,
              std::optional<double> ti = std::nullopt, std::optional<double> td = std::nullopt)
{
    TuningRow r;
    r.kind = kind;
    r.available = kp.has_value();
    r.kp = kp;
    r.ti = ti;
    r.td = td;
    return r;
}

struct Extremum {
    double t;
    double v;
    bool isMax;
};

/// Zigzag with hysteresis h: a maximum is confirmed once the signal has fallen h below it, a
/// minimum once it has risen h above it. The extremum at the very edge of the window (the first
/// sample, when the signal has not moved away from it) and the unconfirmed last one are dropped.
/// A plateau is one peak, located at its first sample.
QList<Extremum> findExtrema(const QList<double> &t, const QList<double> &f, double h)
{
    QList<Extremum> out;
    if (f.size() < 2 || !(h > 0.0)) {
        return out;
    }
    enum class State { Unknown, SeekMax, SeekMin };
    State state = State::Unknown;
    double hi = f[0];
    double lo = f[0];
    qsizetype hiIdx = 0;
    qsizetype loIdx = 0;
    double ext = f[0];
    qsizetype extIdx = 0;
    for (qsizetype i = 1; i < f.size(); ++i) {
        switch (state) {
        case State::Unknown:
            if (f[i] > hi) {
                hi = f[i];
                hiIdx = i;
            }
            if (f[i] < lo) {
                lo = f[i];
                loIdx = i;
            }
            // The extremum that starts the zigzag is kept only when the signal moved away from
            // the first sample before it (otherwise it is just where the window begins).
            if (f[i] - lo >= h) {
                if (loIdx > 0) {
                    out.append({t[loIdx], lo, false});
                }
                state = State::SeekMax;
                ext = f[i];
                extIdx = i;
            } else if (hi - f[i] >= h) {
                if (hiIdx > 0) {
                    out.append({t[hiIdx], hi, true});
                }
                state = State::SeekMin;
                ext = f[i];
                extIdx = i;
            }
            break;
        case State::SeekMax:
            if (f[i] > ext) {
                ext = f[i];
                extIdx = i;
            } else if (ext - f[i] >= h) {
                out.append({t[extIdx], ext, true});
                state = State::SeekMin;
                ext = f[i];
                extIdx = i;
            }
            break;
        case State::SeekMin:
            if (f[i] < ext) {
                ext = f[i];
                extIdx = i;
            } else if (f[i] - ext >= h) {
                out.append({t[extIdx], ext, false});
                state = State::SeekMax;
                ext = f[i];
                extIdx = i;
            }
            break;
        }
    }
    return out;
}

/// Standard deviation of the residual of a least-squares line over the first 10 % of the window
/// (at least 5 samples), as analyzeClosedLoopSeries() does over its tail.
double noiseSigma(const QList<double> &t, const QList<double> &f)
{
    const double to = t.first() + 0.1 * (t.last() - t.first());
    qsizetype n = 0;
    while (n < t.size() && t[n] <= to) {
        ++n;
    }
    if (n < 5) {
        return 0.0;
    }
    double st = 0.0;
    double sv = 0.0;
    for (qsizetype i = 0; i < n; ++i) {
        st += t[i];
        sv += f[i];
    }
    const double mt = st / double(n);
    const double mv = sv / double(n);
    double stt = 0.0;
    double stv = 0.0;
    for (qsizetype i = 0; i < n; ++i) {
        stt += (t[i] - mt) * (t[i] - mt);
        stv += (t[i] - mt) * (f[i] - mv);
    }
    const double slope = stt > 0.0 ? stv / stt : 0.0;
    double ss = 0.0;
    for (qsizetype i = 0; i < n; ++i) {
        const double res = (f[i] - mv) - slope * (t[i] - mt);
        ss += res * res;
    }
    return std::sqrt(ss / double(n - 2));
}

} // namespace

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
    if (!std::isfinite(Ku) || !std::isfinite(Pu) || !(Ku > 0.0) || !(Pu > 0.0)) {
        return {};
    }
    const auto P = ControllerKind::P;
    const auto PI = ControllerKind::PI;
    const auto PID = ControllerKind::PID;
    switch (rule) {
    case UltimateRule::ZieglerNichols:
        return {row(P, 0.5 * Ku), row(PI, 0.45 * Ku, Pu / 1.2),
                row(PID, 0.6 * Ku, Pu / 2.0, Pu / 8.0)};
    case UltimateRule::TyreusLuyben:
        return {row(P), row(PI, Ku / 3.2, 2.2 * Pu), row(PID, Ku / 2.2, 2.2 * Pu, Pu / 6.3)};
    case UltimateRule::SomeOvershoot:
        return {row(P), row(PI), row(PID, 0.33 * Ku, Pu / 2.0, Pu / 3.0)};
    case UltimateRule::NoOvershoot:
        return {row(P), row(PI), row(PID, 0.2 * Ku, Pu / 2.0, Pu / 3.0)};
    }
    return {};
}

UltimateResult analyzeUltimate(const Recorder &recorder, TagId pvTag, TagId coTag, double t1,
                               double t2, const UltimateSettings &settings, double coRangeMin,
                               double coRangeMax)
{
    UltimateResult r;
    r.test = settings.test;
    if (!std::isfinite(t1) || !std::isfinite(t2)) {
        r.error = QCoreApplication::translate("mb::UltimateAnalysis", "Place both cursors");
        return r;
    }
    if (t1 > t2) {
        std::swap(t1, t2);
    }
    r.t1 = t1;
    r.t2 = t2;

    // PV samples with a value, and the CO range, between the cursors.
    const auto [first, last] = recorder.rowRange(t1, t2);
    QList<double> ts;
    QList<double> pv;
    bool haveCo = false;
    double coLo = 0.0;
    double coHi = 0.0;
    bool saturated = false;
    const double coSpan = std::abs(coRangeMax - coRangeMin);
    const double coTol = 0.001 * coSpan;
    for (qsizetype i = first; i < last; ++i) {
        const double t = recorder.timeAt(i);
        const double v = recorder.valueAt(i, pvTag);
        if (!std::isnan(t) && !std::isnan(v)) {
            ts.append(t);
            pv.append(v);
        }
        if (coTag != 0) {
            const double c = recorder.valueAt(i, coTag);
            if (!std::isnan(c)) {
                coLo = haveCo ? std::min(coLo, c) : c;
                coHi = haveCo ? std::max(coHi, c) : c;
                haveCo = true;
                if (coSpan > 0.0
                    && (c <= std::min(coRangeMin, coRangeMax) + coTol
                        || c >= std::max(coRangeMin, coRangeMax) - coTol)) {
                    saturated = true;
                }
            }
        }
    }
    if (ts.size() < 2) {
        r.error = QCoreApplication::translate("mb::UltimateAnalysis", "No data between the cursors");
        return r;
    }
    if (haveCo) {
        r.outMin = coLo;
        r.outMax = coHi;
    }

    // Peaks with hysteresis h = max(5 % of the PV range, 3 sigma of the noise). The noise is
    // estimated on the first 10 % of the window, which over many cycles also contains the
    // oscillation itself, so h is capped at 30 % of the range to keep real swings detectable.
    const auto [mnIt, mxIt] = std::minmax_element(pv.begin(), pv.end());
    const double range = *mxIt - *mnIt;
    const double h = std::min(std::max(0.05 * range, 3.0 * noiseSigma(ts, pv)), 0.3 * range);
    const QList<Extremum> ext = findExtrema(ts, pv, h);
    for (const Extremum &e : ext) {
        if (e.isMax) {
            r.maxTimes.append(e.t);
            r.maxValues.append(e.v);
        } else {
            r.minTimes.append(e.t);
            r.minValues.append(e.v);
        }
    }
    if (r.maxTimes.size() < 2) {
        r.error = QCoreApplication::translate("mb::UltimateAnalysis",
                                              "No oscillation found between the cursors");
        return r;
    }
    r.cycles = int(r.maxTimes.size()) - 1;

    // Pu: mean of the intervals between consecutive maxima and between consecutive minima.
    double intervalSum = 0.0;
    int intervals = 0;
    for (qsizetype i = 1; i < r.maxTimes.size(); ++i) {
        intervalSum += r.maxTimes[i] - r.maxTimes[i - 1];
        ++intervals;
    }
    for (qsizetype i = 1; i < r.minTimes.size(); ++i) {
        intervalSum += r.minTimes[i] - r.minTimes[i - 1];
        ++intervals;
    }
    r.pu = intervalSum / intervals;

    // Swings: each maximum with the minimum that follows it (extrema alternate).
    QList<double> swings;
    for (qsizetype i = 0; i + 1 < ext.size(); ++i) {
        if (ext[i].isMax) {
            swings.append(ext[i].v - ext[i + 1].v);
        }
    }
    double a = 0.0;
    if (!swings.isEmpty()) {
        double sum = 0.0;
        for (double s : swings) {
            sum += s;
        }
        a = 0.5 * sum / double(swings.size());
        r.amplitude = a;
        if (swings.first() > 0.0) {
            r.amplitudeRatio = swings.last() / swings.first();
            const double dev = *r.amplitudeRatio - 1.0;
            r.trend = dev > 0.15 ? AmplitudeTrend::Growing
                                 : (dev < -0.15 ? AmplitudeTrend::Decaying : AmplitudeTrend::Sustained);
        }
    }

    // Ku.
    bool noOutput = false;
    if (settings.test == UltimateTest::SustainedOscillation) {
        if (std::isfinite(settings.kuTyped) && settings.kuTyped > 0.0) {
            r.ku = settings.kuTyped;
        }
    } else {
        double d = 0.0;
        if (std::isfinite(settings.relayAmplitude) && settings.relayAmplitude > 0.0) {
            d = settings.relayAmplitude;
        } else if (haveCo) {
            d = 0.5 * (coHi - coLo);
        }
        if (d > 0.0) {
            r.relayAmplitude = d;
            if (a > 0.0) {
                const double hy = settings.relayHysteresis;
                const double eff = (hy > 0.0 && hy < a) ? std::sqrt(a * a - hy * hy) : a;
                r.ku = 4.0 * d / (kPi * eff);
            }
        } else {
            noOutput = true;
        }
    }

    // Checks, in enum order.
    if (r.cycles < 3) {
        r.checks.append(UltimateCheck::FewCycles);
    }
    if (r.trend != AmplitudeTrend::Sustained) {
        r.checks.append(UltimateCheck::AmplitudeNotConstant);
    }
    if (saturated) {
        r.checks.append(UltimateCheck::OutputSaturated);
    }
    {
        // Share of the time above the mean over the full cycles (first to last maximum).
        const double ta = r.maxTimes.first();
        const double tb = r.maxTimes.last();
        double total = 0.0;
        double weighted = 0.0;
        QList<double> mid;
        QList<double> dt;
        for (qsizetype i = 0; i + 1 < ts.size(); ++i) {
            if (ts[i] >= ta && ts[i + 1] <= tb) {
                mid.append(0.5 * (pv[i] + pv[i + 1]));
                dt.append(ts[i + 1] - ts[i]);
                total += dt.last();
                weighted += mid.last() * dt.last();
            }
        }
        if (total > 0.0) {
            const double mean = weighted / total;
            double above = 0.0;
            for (qsizetype i = 0; i < mid.size(); ++i) {
                if (mid[i] > mean) {
                    above += dt[i];
                }
            }
            const double share = above / total;
            if (share < 0.4 || share > 0.6) {
                r.checks.append(UltimateCheck::Asymmetric);
            }
        }
    }
    if (noOutput) {
        r.checks.append(UltimateCheck::NoOutput);
    }

    r.valid = true;
    return r;
}

} // namespace mb
