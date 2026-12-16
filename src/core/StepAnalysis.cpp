#include "StepAnalysis.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace mb {

namespace {

struct Series {
    QList<double> t;
    QList<double> v;
};

/// Rows of [t1, t2] (t1 <= t2) of one tag, including NaN values.
Series extractRows(const Recorder &recorder, TagId tag, double t1, double t2)
{
    Series s;
    const auto [first, last] = recorder.rowRange(t1, t2);
    const qsizetype n = last > first ? last - first : 0;
    s.t.reserve(n);
    s.v.reserve(n);
    for (qsizetype row = first; row < last; ++row) {
        s.t.append(recorder.timeAt(row));
        s.v.append(recorder.valueAt(row, tag));
    }
    return s;
}

/// Start of the rows searched for crossings: the samples that define the 0 % level are
/// included, so the 0 % point always has a sample at or before it (the one at C1 for
/// CursorValue, the mean window [t1 - W, t1] for WindowMean).
/// Recorded value at time t, linearly interpolated between the neighbouring rows (the row at
/// t itself when there is one). Falls back to the row at or before t when the next value is
/// missing; NaN when that one is missing too.
double valueAtTime(const Recorder &recorder, TagId tag, double t)
{
    const qsizetype row = recorder.rowAtOrBefore(t);
    if (row < 0)
        return kNaN;
    const double v0 = recorder.valueAt(row, tag);
    const double t0 = recorder.timeAt(row);
    if (t0 == t || row + 1 >= recorder.size() || std::isnan(v0))
        return v0;
    const double v1 = recorder.valueAt(row + 1, tag);
    const double t1 = recorder.timeAt(row + 1);
    if (std::isnan(v1) || t1 <= t0)
        return v0;
    return v0 + (v1 - v0) * (t - t0) / (t1 - t0);
}

/// The series searched for crossings: the cursor points (t1, y0) and (t2, y100) around the
/// (smoothed) rows of [t1, t2]. The search therefore never leaves the cursors: 0 % is at or
/// after C1 and 100 % at or before C2.
Series searchSeries(const Series &rows, const QList<double> &values, double t1, double y0,
                    double t2, double y100)
{
    Series s;
    s.t.reserve(rows.t.size() + 2);
    s.v.reserve(rows.t.size() + 2);
    s.t.append(t1);
    s.v.append(y0);
    s.t.append(rows.t);
    s.v.append(values);
    s.t.append(t2);
    s.v.append(y100);
    return s;
}

/// Series without its NaN samples.
Series dropNaN(const QList<double> &times, const QList<double> &values)
{
    Series s;
    const qsizetype n = std::min(times.size(), values.size());
    s.t.reserve(n);
    s.v.reserve(n);
    for (qsizetype i = 0; i < n; ++i) {
        if (!std::isnan(values[i])) {
            s.t.append(times[i]);
            s.v.append(values[i]);
        }
    }
    return s;
}

Series dropNaN(const Series &s)
{
    return dropNaN(s.t, s.v);
}

/// Linear interpolation of the (NaN-free) series at time `t`; clamps outside the range.
double interpolateAt(const Series &s, double t)
{
    const qsizetype n = s.t.size();
    if (n == 0 || std::isnan(t)) {
        return kNaN;
    }
    if (t <= s.t.first()) {
        return s.v.first();
    }
    if (t >= s.t.last()) {
        return s.v.last();
    }
    const auto it = std::upper_bound(s.t.begin(), s.t.end(), t); // first time > t
    const qsizetype hi = it - s.t.begin();
    const qsizetype lo = hi - 1;
    const double dt = s.t[hi] - s.t[lo];
    if (dt <= 0.0) {
        return s.v[lo];
    }
    return s.v[lo] + (s.v[hi] - s.v[lo]) * (t - s.t[lo]) / dt;
}

/// Time between samples a and b at which the series reaches `target`.
double interpolateCrossing(double ta, double va, double tb, double vb, double target)
{
    const double dv = vb - va;
    if (dv == 0.0) {
        return ta;
    }
    return ta + (target - va) / dv * (tb - ta);
}

/// Standard deviation (n - 1) of the raw samples of `tag` in [from, to]; nullopt with fewer than
/// 3 samples.
std::optional<double> rawStdDev(const Recorder &recorder, TagId tag, double from, double to)
{
    const Series s = dropNaN(extractRows(recorder, tag, from, to));
    if (s.t.size() < 3) {
        return std::nullopt;
    }
    const double n = double(s.t.size());
    double mean = 0.0;
    for (const double v : s.v) {
        mean += v;
    }
    mean /= n;
    double ss = 0.0;
    for (const double v : s.v) {
        ss += (v - mean) * (v - mean);
    }
    return std::sqrt(ss / (n - 1.0));
}

/// Steepest point of a series in direction `dir` (+1 rising, -1 falling): the slope is the
/// least-squares line over the samples within +-widthS/2 of each sample (at least 3 samples);
/// the point is the line's value at that sample time. nullopt when no window qualifies or the
/// steepest slope is not in the step's direction.
std::optional<StepResult::TangentLine> steepestTangent(const Series &s, double dir, double widthS)
{
    const qsizetype n = s.t.size();
    if (n < 3) {
        return std::nullopt;
    }
    // Prefix sums of centred values (time from the first sample, value from the first value).
    const double tRef = s.t.first();
    const double vRef = s.v.first();
    QList<double> st(n + 1, 0.0), sv(n + 1, 0.0), stt(n + 1, 0.0), stv(n + 1, 0.0);
    for (qsizetype i = 0; i < n; ++i) {
        const double x = s.t[i] - tRef;
        const double y = s.v[i] - vRef;
        st[i + 1] = st[i] + x;
        sv[i + 1] = sv[i] + y;
        stt[i + 1] = stt[i] + x * x;
        stv[i + 1] = stv[i] + x * y;
    }
    const double half = widthS / 2.0;
    double bestSlope = 0.0;
    std::optional<StepResult::TangentLine> best;
    for (qsizetype i = 0; i < n; ++i) {
        const qsizetype lo = std::lower_bound(s.t.begin(), s.t.end(), s.t[i] - half) - s.t.begin();
        const qsizetype hi = std::upper_bound(s.t.begin(), s.t.end(), s.t[i] + half) - s.t.begin();
        const double m = double(hi - lo);
        if (m < 3.0) {
            continue;
        }
        const double sumT = st[hi] - st[lo];
        const double sumV = sv[hi] - sv[lo];
        const double den = m * (stt[hi] - stt[lo]) - sumT * sumT;
        if (!(den > 0.0)) {
            continue;
        }
        const double slope = (m * (stv[hi] - stv[lo]) - sumT * sumV) / den;
        if (slope * dir > bestSlope) {
            bestSlope = slope * dir;
            const double meanT = sumT / m;
            const double meanV = sumV / m;
            StepResult::TangentLine line;
            line.time = s.t[i];
            line.value = vRef + meanV + slope * ((s.t[i] - tRef) - meanT);
            line.slope = slope;
            best = line;
        }
    }
    return best;
}

/// Least-squares line of the (NaN-free) series: slope and centroid.
struct LineFit {
    double slope = 0.0;
    double meanT = 0.0;
    double meanV = 0.0;
    double residualSd = 0.0; ///< standard deviation of the samples around the line
};

/// Needs at least 3 samples with distinct times.
std::optional<LineFit> fitLine(const Series &s)
{
    if (s.t.size() < 3) {
        return std::nullopt;
    }
    const double n = double(s.t.size());
    double mt = 0.0;
    double mv = 0.0;
    for (qsizetype i = 0; i < s.t.size(); ++i) {
        mt += s.t[i];
        mv += s.v[i];
    }
    mt /= n;
    mv /= n;
    double sxy = 0.0;
    double sxx = 0.0;
    for (qsizetype i = 0; i < s.t.size(); ++i) {
        sxy += (s.t[i] - mt) * (s.v[i] - mv);
        sxx += (s.t[i] - mt) * (s.t[i] - mt);
    }
    if (!(sxx > 0.0)) {
        return std::nullopt;
    }
    const double slope = sxy / sxx;
    double ss = 0.0;
    for (qsizetype i = 0; i < s.t.size(); ++i) {
        const double e = s.v[i] - (mv + slope * (s.t[i] - mt));
        ss += e * e;
    }
    return LineFit{slope, mt, mv, std::sqrt(ss / n)};
}

/// Line fitted to the raw samples of `tag` with time in [from, to].
std::optional<LineFit> fitRawLine(const Recorder &recorder, TagId tag, double from, double to)
{
    return fitLine(dropNaN(extractRows(recorder, tag, from, to)));
}

/// The steepest tangent of the smoothed rows of [t1, t2] (as analyzeStep() does for the Tangent
/// method), in the direction of `dir`.
std::optional<StepResult::TangentLine> steepestOfWindow(const Recorder &recorder, TagId tag,
                                                        double t1, double t2, double smoothingS,
                                                        double dir)
{
    const Series rows = extractRows(recorder, tag, t1, t2);
    const Series smooth = dropNaN(rows.t, smoothValues(rows.t, rows.v, smoothingS));
    double interval = 0.0;
    if (smooth.t.size() >= 2) {
        interval = (smooth.t.last() - smooth.t.first()) / double(smooth.t.size() - 1);
    }
    return steepestTangent(smooth, dir, std::max(smoothingS, 5.0 * interval));
}

} // namespace

QList<double> smoothValues(const QList<double> &times, const QList<double> &values, double widthS)
{
    if (!(widthS > 0.0)) {
        return values;
    }
    const qsizetype n = std::min(times.size(), values.size());
    const double half = widthS / 2.0;
    QList<double> out;
    out.reserve(n);

    qsizetype lo = 0; // first index inside the window
    qsizetype hi = 0; // one past the last index inside the window
    double sum = 0.0;
    qsizetype count = 0;
    for (qsizetype i = 0; i < n; ++i) {
        while (hi < n && times[hi] - times[i] <= half) {
            if (!std::isnan(values[hi])) {
                sum += values[hi];
                ++count;
            }
            ++hi;
        }
        while (lo < hi && times[i] - times[lo] > half) {
            if (!std::isnan(values[lo])) {
                sum -= values[lo];
                --count;
            }
            ++lo;
        }
        if (count == 0) {
            sum = 0.0; // avoid accumulating rounding residue
            out.append(kNaN);
        } else {
            out.append(sum / double(count));
        }
    }
    return out;
}

std::optional<double> referenceLevel(const Recorder &recorder, TagId tag, double t,
                                     ReferenceMode mode, double windowS)
{
    if (std::isnan(t)) {
        return std::nullopt;
    }
    if (mode == ReferenceMode::CursorValue) {
        const double v = valueAtTime(recorder, tag, t);
        if (std::isnan(v)) {
            return std::nullopt;
        }
        return v;
    }
    const auto [first, last] = recorder.rowRange(t - windowS, t);
    double sum = 0.0;
    qsizetype count = 0;
    for (qsizetype row = first; row < last; ++row) {
        const double v = recorder.valueAt(row, tag);
        if (!std::isnan(v)) {
            sum += v;
            ++count;
        }
    }
    if (count == 0) {
        return std::nullopt;
    }
    return sum / double(count);
}

std::optional<double> findCrossingTime(const QList<double> &times, const QList<double> &values,
                                       double y0, double y100, double percent)
{
    const double span = y100 - y0;
    if (span == 0.0 || std::isnan(span)) {
        return std::nullopt;
    }
    const double dir = span > 0.0 ? 1.0 : -1.0;
    const Series s = dropNaN(times, values);
    const qsizetype n = s.t.size();

    const double level50 = y0 + 0.5 * span;
    qsizetype anchor = -1;
    for (qsizetype i = 0; i < n; ++i) {
        if ((s.v[i] - level50) * dir >= 0.0) {
            anchor = i;
            break;
        }
    }
    if (anchor < 0) {
        return std::nullopt;
    }

    const double target = y0 + percent / 100.0 * span;
    if (percent >= 50.0) {
        for (qsizetype k = anchor; k < n; ++k) {
            if ((s.v[k] - target) * dir >= 0.0) {
                if (k == 0 || s.v[k] == target) {
                    return s.t[k];
                }
                return interpolateCrossing(s.t[k - 1], s.v[k - 1], s.t[k], s.v[k], target);
            }
        }
        return std::nullopt;
    }

    for (qsizetype k = anchor - 1; k >= 0; --k) {
        if ((s.v[k] - target) * dir <= 0.0) {
            if (s.v[k] == target) {
                return s.t[k];
            }
            return interpolateCrossing(s.t[k], s.v[k], s.t[k + 1], s.v[k + 1], target);
        }
    }
    return std::nullopt;
}

std::optional<StepInput> analyzeStepInput(const Recorder &recorder, TagId coTag, double t1,
                                          double t2, const AnalysisSettings &settings)
{
    if (std::isnan(t1) || std::isnan(t2)) {
        return std::nullopt;
    }
    if (t1 > t2) {
        std::swap(t1, t2);
    }
    const auto y0 = referenceLevel(recorder, coTag, t1, settings.reference,
                                   settings.referenceWindowS);
    const auto y100 = referenceLevel(recorder, coTag, t2, settings.reference,
                                     settings.referenceWindowS);
    if (!y0 || !y100 || *y0 == *y100) {
        return std::nullopt;
    }
    const Series rows = extractRows(recorder, coTag, t1, t2);
    const Series search = searchSeries(rows, rows.v, t1, *y0, t2, *y100);
    const auto crossing = findCrossingTime(search.t, search.v, *y0, *y100, 50.0);
    if (!crossing) {
        return std::nullopt;
    }
    StepInput in;
    in.delta = *y100 - *y0;
    in.stepTime = *crossing;
    return in;
}

double fopdtModelValue(const StepResult &result, double t)
{
    if (!result.valid || !result.deadTime || !result.timeConstant) {
        return kNaN;
    }
    const double start = result.stepTime + *result.deadTime;
    if (t <= start) {
        return result.y0;
    }
    return result.y0
           + result.deltaPv * (1.0 - std::exp(-(t - start) / *result.timeConstant));
}

StepResult analyzeStep(const Recorder &recorder, TagId pvTag, double t1, double t2,
                       const AnalysisSettings &settings)
{
    StepResult r;
    r.tagId = pvTag;
    if (std::isnan(t1) || std::isnan(t2)) {
        r.error = QCoreApplication::translate("mb::StepAnalysis", "Place both cursors");
        return r;
    }
    if (t1 > t2) {
        std::swap(t1, t2);
    }
    r.t1 = t1;
    r.t2 = t2;

    const auto y0 = referenceLevel(recorder, pvTag, t1, settings.reference,
                                   settings.referenceWindowS);
    if (!y0) {
        r.error = QCoreApplication::translate("mb::StepAnalysis", "No data at C1");
        return r;
    }
    const auto y100 = referenceLevel(recorder, pvTag, t2, settings.reference,
                                     settings.referenceWindowS);
    if (!y100) {
        r.error = QCoreApplication::translate("mb::StepAnalysis", "No data at C2");
        return r;
    }
    if (*y0 == *y100) {
        r.error = QCoreApplication::translate("mb::StepAnalysis", "No change between C1 and C2");
        return r;
    }
    r.valid = true;
    r.y0 = *y0;
    r.y100 = *y100;
    r.deltaPv = r.y100 - r.y0;

    const Series rows = extractRows(recorder, pvTag, t1, t2);
    const Series raw = dropNaN(rows.t, rows.v); // recorded samples only (fit RMS)
    const Series search = searchSeries(rows, smoothValues(rows.t, rows.v, settings.smoothingS),
                                       t1, r.y0, t2, r.y100);
    // Recorded values for "measured", including the interpolated values at the cursors.
    const Series rawAtCursors = [&] {
        Series s = searchSeries(rows, rows.v, t1, valueAtTime(recorder, pvTag, t1), t2,
                                valueAtTime(recorder, pvTag, t2));
        return dropNaN(s.t, s.v);
    }();

    for (const double percent : settings.percents) {
        SetpointResult sp;
        sp.percent = percent;
        sp.target = r.y0 + percent / 100.0 * r.deltaPv;
        if (percent == 0.0) {
            // 0 % is always C1 itself (y0), even if a periodic PV crosses y0 again later.
            sp.found = true;
            sp.time = t1;
            sp.measured = interpolateAt(rawAtCursors, t1);
        } else if (const auto tc = findCrossingTime(search.t, search.v, r.y0, r.y100, percent)) {
            sp.found = true;
            sp.time = *tc;
            sp.measured = interpolateAt(rawAtCursors, *tc);
        }
        r.setpoints.append(sp);
    }

    // Input step.
    r.stepTime = t1;
    if (settings.deltaCoTagId != 0 && settings.deltaCoTagId != pvTag) {
        if (const auto in = analyzeStepInput(recorder, settings.deltaCoTagId, t1, t2, settings)) {
            r.deltaCo = in->delta;
            r.stepTime = in->stepTime;
        }
    } else if (settings.deltaCoTagId == 0 && settings.manualDeltaCo != 0.0
               && !std::isnan(settings.manualDeltaCo)) {
        r.deltaCo = settings.manualDeltaCo;
    }
    if (r.deltaCo && *r.deltaCo != 0.0) {
        r.gain = r.deltaPv / *r.deltaCo;
    }

    // First-order plus dead-time model.
    const auto [percentA, percentB] = modelPercents(settings);
    const double a = percentA / 100.0;
    const double b = percentB / 100.0;
    if (settings.method == ModelMethod::Tangent) {
        // Steepest-slope tangent on the smoothed rows of [t1, t2].
        const Series smooth = dropNaN(rows.t, smoothValues(rows.t, rows.v, settings.smoothingS));
        double interval = 0.0;
        if (smooth.t.size() >= 2) {
            interval = (smooth.t.last() - smooth.t.first()) / double(smooth.t.size() - 1);
        }
        const double width = std::max(settings.smoothingS, 5.0 * interval);
        const double dir = r.deltaPv > 0.0 ? 1.0 : -1.0;
        if (const auto line = steepestTangent(smooth, dir, width)) {
            r.tangent = line;
            const double reachY0 = line->time + (r.y0 - line->value) / line->slope;
            const double L = reachY0 - r.stepTime;
            std::optional<double> T;
            if (settings.tangentT632) {
                if (const auto t632 = findCrossingTime(search.t, search.v, r.y0, r.y100, 63.2)) {
                    T = *t632 - r.stepTime - L;
                }
            } else {
                T = r.deltaPv / line->slope;
            }
            if (T && *T > 0.0) {
                r.timeConstant = T;
                r.deadTime = L;
            }
        }
    } else if (a >= 0.0 && a < b && b < 1.0) {
        // Searched on the same series even when a / b are not in settings.percents.
        const auto ta = findCrossingTime(search.t, search.v, r.y0, r.y100, percentA);
        const auto tb = findCrossingTime(search.t, search.v, r.y0, r.y100, percentB);
        if (ta && tb) {
            const double denom = std::log(1.0 - a) - std::log(1.0 - b);
            const double T = (*tb - *ta) / denom;
            if (T > 0.0) {
                r.timeConstant = T;
                r.deadTime = *ta - T * (-std::log(1.0 - a)) - r.stepTime;
            }
        }
    }

    // Model fit residual over the raw (unsmoothed) non-NaN samples between the cursors.
    if (r.deadTime && r.timeConstant) {
        double sumSq = 0.0;
        qsizetype count = 0;
        for (qsizetype i = 0; i < raw.t.size(); ++i) {
            if (raw.t[i] < t1 || raw.t[i] > t2) {
                continue;
            }
            const double e = raw.v[i] - fopdtModelValue(r, raw.t[i]);
            sumSq += e * e;
            ++count;
        }
        if (count > 0) {
            const double rms = std::sqrt(sumSq / double(count));
            r.fitRms = rms;
            r.fitRmsPercent = rms / std::abs(r.deltaPv) * 100.0;
        }
    }
    return r;
}

QString toString(ModelMethod method)
{
    switch (method) {
    case ModelMethod::ZeroTo632:
        return QCoreApplication::translate("mb::StepAnalysis", "0 % / 63.2 % (two points)");
    case ModelMethod::Smith:
        return QStringLiteral("Smith (28.3 % / 63.2 %)");
    case ModelMethod::Sundaresan:
        return QStringLiteral("Sundaresan-Krishnaswamy (35.3 % / 85.3 %)");
    case ModelMethod::Custom:
        return QCoreApplication::translate("mb::StepAnalysis", "Custom");
    case ModelMethod::Tangent:
        return QCoreApplication::translate("mb::StepAnalysis", "Tangent (steepest slope)");
    }
    return {};
}

std::optional<std::pair<double, double>> methodPercents(ModelMethod method)
{
    switch (method) {
    case ModelMethod::ZeroTo632:
        return std::pair{0.0, 63.2};
    case ModelMethod::Smith:
        return std::pair{28.3, 63.2};
    case ModelMethod::Sundaresan:
        return std::pair{35.3, 85.3};
    case ModelMethod::Custom:
    case ModelMethod::Tangent:
        break;
    }
    return std::nullopt;
}

std::pair<double, double> modelPercents(const AnalysisSettings &settings)
{
    if (const auto p = methodPercents(settings.method))
        return *p;
    if (settings.method == ModelMethod::Tangent)
        return {0.0, 100.0};
    return {settings.modelPercentA, settings.modelPercentB};
}

std::optional<StepWindow> findStep(const Recorder &recorder, TagId coTag, TagId pvTag, double from,
                                   double to)
{
    if (std::isnan(from) || std::isnan(to) || !(from < to)) {
        return std::nullopt;
    }
    const Series co = dropNaN(extractRows(recorder, coTag, from, to));
    if (co.t.size() < 2 || dropNaN(extractRows(recorder, pvTag, from, to)).t.isEmpty()) {
        return std::nullopt;
    }

    // 1. Largest jump (ties: the latest).
    qsizetype jump = -1;
    double best = 0.0;
    for (qsizetype i = 1; i < co.t.size(); ++i) {
        const double d = std::abs(co.v[i] - co.v[i - 1]);
        if (d > 0.0 && d >= best) {
            best = d;
            jump = i;
        }
    }
    if (jump < 0) {
        return std::nullopt;
    }
    const double stepTime = co.t[jump];

    // 2. c1: before the step, at most 5 s and at most half the gap to the previous CO change.
    double prev = from;
    for (qsizetype i = jump - 1; i >= 1; --i) {
        if (co.v[i] != co.v[i - 1]) {
            prev = co.t[i];
            break;
        }
    }
    StepWindow w;
    w.stepTime = stepTime;
    // Never after the pre-step sample: with slow sampling the interpolated CO at c1 would already
    // contain part of the jump.
    w.c1 = std::min(stepTime - std::min(5.0, (stepTime - prev) / 2.0), co.t[jump - 1]);

    // 3. end: the sample before the next CO change.
    double end = to;
    for (qsizetype i = jump + 1; i < co.t.size(); ++i) {
        if (co.v[i] != co.v[i - 1]) {
            end = co.t[i - 1];
            break;
        }
    }
    w.c2 = end;
    if (!(end > stepTime)) {
        return w;
    }

    // 4. Settling of the PV.
    const double y0 = valueAtTime(recorder, pvTag, w.c1);
    const Series pv = dropNaN(extractRows(recorder, pvTag, stepTime, end));
    const double tailStart = end - 0.1 * (end - stepTime);
    double sum = 0.0;
    qsizetype count = 0;
    for (qsizetype i = 0; i < pv.t.size(); ++i) {
        if (pv.t[i] >= tailStart) {
            sum += pv.v[i];
            ++count;
        }
    }
    if (count == 0 || std::isnan(y0)) {
        return w;
    }
    const double finalValue = sum / double(count);
    const double tol = 0.02 * std::abs(finalValue - y0);
    if (!(tol > 0.0)) {
        return w;
    }
    qsizetype first = pv.t.size(); // start of the trailing run within tolerance
    while (first > 0 && std::abs(pv.v[first - 1] - finalValue) <= tol) {
        --first;
    }
    if (first == pv.t.size()) {
        return w;
    }
    const double ts = pv.t[first];
    w.settled = true;
    w.c2 = std::min(end, ts + 0.2 * (ts - stepTime));
    return w;
}

FitQuality fitQuality(double fitRmsPercent)
{
    if (fitRmsPercent < 3.0)
        return FitQuality::Good;
    if (fitRmsPercent < 8.0)
        return FitQuality::Acceptable;
    return FitQuality::Poor;
}

QList<StepCheck> checkStep(const Recorder &recorder, const StepResult &result)
{
    QList<StepCheck> out;
    if (!result.valid) {
        return out;
    }
    const double span = result.t2 - result.t1;
    if (!result.deltaCo) {
        out.append(StepCheck::NoDeltaCo);
    }
    if (!result.deadTime || !result.timeConstant) {
        out.append(StepCheck::NoModel);
    }

    // NotSettled: least-squares slope over the last 10 % before C2.
    {
        const Series s = dropNaN(extractRows(recorder, result.tagId, result.t2 - 0.1 * span,
                                             result.t2));
        if (s.t.size() >= 3) {
            const double n = double(s.t.size());
            double mt = 0.0;
            double mv = 0.0;
            for (qsizetype i = 0; i < s.t.size(); ++i) {
                mt += s.t[i];
                mv += s.v[i];
            }
            mt /= n;
            mv /= n;
            double sxy = 0.0;
            double sxx = 0.0;
            for (qsizetype i = 0; i < s.t.size(); ++i) {
                sxy += (s.t[i] - mt) * (s.v[i] - mv);
                sxx += (s.t[i] - mt) * (s.t[i] - mt);
            }
            if (sxx > 0.0) {
                const double slope = sxy / sxx;
                if (std::abs(slope) * 0.1 * span > 0.05 * std::abs(result.deltaPv)) {
                    out.append(StepCheck::NotSettled);
                }
            }
        }
    }

    // SmallStep: noise before C1.
    {
        const Series s = dropNaN(extractRows(recorder, result.tagId, result.t1 - 0.1 * span,
                                             result.t1));
        if (s.t.size() >= 3) {
            const double n = double(s.t.size());
            double mean = 0.0;
            for (const double v : s.v) {
                mean += v;
            }
            mean /= n;
            double ss = 0.0;
            for (const double v : s.v) {
                ss += (v - mean) * (v - mean);
            }
            const double sd = std::sqrt(ss / (n - 1.0));
            if (std::abs(result.deltaPv) < 5.0 * sd) {
                out.append(StepCheck::SmallStep);
            }
        }
    }

    if (result.deadTime && *result.deadTime < 0.0) {
        out.append(StepCheck::NegativeDeadTime);
    }
    if (result.deadTime && result.timeConstant && *result.timeConstant > 0.0
        && *result.deadTime / *result.timeConstant > 1.0) {
        out.append(StepCheck::DeadTimeDominant);
    }
    if (result.fitRmsPercent && fitQuality(*result.fitRmsPercent) == FitQuality::Poor) {
        out.append(StepCheck::FitPoor);
    }
    return out;
}

QList<StepCheck> checkStep(const Recorder &recorder, const StepResult &result,
                           const AnalysisSettings &settings)
{
    QList<StepCheck> out = checkStep(recorder, result);
    if (!result.valid) {
        return out;
    }
    const bool ruleDividesByL = settings.tuningRule == TuningRule::ZieglerNichols
                                || settings.tuningRule == TuningRule::CohenCoon;
    const bool lowerIsZero = settings.method != ModelMethod::Tangent
                             && std::abs(modelPercents(settings).first) < 1e-9;
    const auto insertInOrder = [&out](StepCheck check) {
        qsizetype pos = 0;
        while (pos < out.size() && out.at(pos) < check)
            ++pos;
        out.insert(pos, check);
    };
    if (ruleDividesByL && lowerIsZero && result.deadTime && *result.deadTime > 0.0
        && result.timeConstant && *result.timeConstant > 0.0) {
        insertInOrder(StepCheck::DeadTimeFromFirstMove);
    }
    if (settings.processType == ProcessType::SelfRegulating && out.contains(StepCheck::NotSettled)) {
        const double span = result.t2 - result.t1;
        const double dir = result.deltaPv > 0.0 ? 1.0 : -1.0;
        const auto last = fitRawLine(recorder, result.tagId, result.t2 - 0.1 * span, result.t2);
        const auto steepest = steepestOfWindow(recorder, result.tagId, result.t1, result.t2,
                                               settings.smoothingS, dir);
        if (last && steepest && last->slope * dir >= 0.5 * steepest->slope * dir) {
            insertInOrder(StepCheck::LooksIntegrating);
        }
    }
    if (settings.method == ModelMethod::Tangent && !(settings.smoothingS > 0.0)) {
        const double span = result.t2 - result.t1;
        const auto sd = rawStdDev(recorder, result.tagId, result.t1 - 0.1 * span, result.t1);
        if (sd && *sd > 0.02 * std::abs(result.deltaPv)) {
            insertInOrder(StepCheck::TangentNoisy);
        }
    }
    return out;
}

} // namespace mb

namespace mb {

QList<KeptCheck> checkKept(const QList<KeptResult> &kept)
{
    QList<KeptCheck> out;

    bool varies = false;
    for (const ProcessType type : {ProcessType::SelfRegulating, ProcessType::Integrating}) {
        double lo = std::numeric_limits<double>::infinity();
        double hi = 0.0;
        int count = 0;
        for (const KeptResult &k : kept) {
            if (k.processType != type) {
                continue;
            }
            lo = std::min(lo, std::abs(k.gain));
            hi = std::max(hi, std::abs(k.gain));
            ++count;
        }
        if (count >= 2 && hi > 1.2 * lo) {
            varies = true;
        }
    }
    if (varies) {
        out.append(KeptCheck::GainVaries);
    }

    double pvMin = std::numeric_limits<double>::infinity();
    double pvMax = -std::numeric_limits<double>::infinity();
    for (const KeptResult &k : kept) {
        pvMin = std::min(pvMin, k.pvAtStart);
        pvMax = std::max(pvMax, k.pvAtStart);
    }
    const double pvSpan = pvMax - pvMin;
    bool differ = false;
    for (qsizetype i = 0; i < kept.size() && !differ; ++i) {
        for (qsizetype j = 0; j < kept.size() && !differ; ++j) {
            const KeptResult &up = kept[i];
            const KeptResult &down = kept[j];
            if (!(up.deltaCo > 0.0) || !(down.deltaCo < 0.0) || up.processType != down.processType) {
                continue;
            }
            if (pvSpan > 0.0 && std::abs(up.pvAtStart - down.pvAtStart) > 0.1 * pvSpan) {
                continue;
            }
            const double ga = std::abs(up.gain);
            const double gb = std::abs(down.gain);
            if (std::abs(ga - gb) > 0.2 * std::max(ga, gb)) {
                differ = true;
            }
        }
    }
    if (differ) {
        out.append(KeptCheck::UpDownDiffer);
    }
    return out;
}

double integratingModelValue(const IntegratingResult &result, double t)
{
    if (!result.valid || !result.deadTime) {
        return kNaN;
    }
    const double before = result.levelAtStep + result.slopeBefore * (t - result.stepTime);
    const double kvDeltaCo = result.slopeAfter - result.slopeBefore;
    double rampEnd = t;
    if (result.pulse) {
        rampEnd = std::min(t, result.pulseEnd + *result.deadTime);
    }
    const double run = rampEnd - result.stepTime - *result.deadTime;
    return run > 0.0 ? before + kvDeltaCo * run : before;
}

IntegratingResult analyzeIntegrating(const Recorder &recorder, TagId pvTag, double t1, double t2,
                                     const AnalysisSettings &settings)
{
    IntegratingResult r;
    r.tagId = pvTag;
    if (std::isnan(t1) || std::isnan(t2)) {
        r.error = QCoreApplication::translate("mb::StepAnalysis", "Place both cursors");
        return r;
    }
    if (t1 > t2) {
        std::swap(t1, t2);
    }
    r.t1 = t1;
    r.t2 = t2;
    if (std::isnan(valueAtTime(recorder, pvTag, t1))) {
        r.error = QCoreApplication::translate("mb::StepAnalysis", "No data at C1");
        return r;
    }

    // The CO step (and a pulse: the CO comes back).
    r.stepTime = t1;
    const bool coUsable = settings.deltaCoTagId != 0 && settings.deltaCoTagId != pvTag
                          && recorder.tagIds().contains(settings.deltaCoTagId);
    if (coUsable) {
        const Series co = dropNaN(extractRows(recorder, settings.deltaCoTagId, t1, t2));
        const qsizetype n = co.t.size();
        double best = 0.0;
        QList<double> absInc;
        for (qsizetype i = 1; i < n; ++i) {
            const double d = std::abs(co.v[i] - co.v[i - 1]);
            best = std::max(best, d);
            absInc.append(d);
        }
        // The step is the first edge of at least half the largest jump, so a pulse whose return
        // edge is larger (it comes back a little past its start) is still read from its first
        // edge. Consecutive moves in the same direction (a rate-limited or mid-poll step) are
        // merged into one edge.
        qsizetype jump = -1;
        for (qsizetype i = 1; i < n && best > 0.0; ++i) {
            if (std::abs(co.v[i] - co.v[i - 1]) >= 0.5 * best) {
                jump = i;
                break;
            }
        }
        if (jump > 0) {
            const double sign = co.v[jump] - co.v[jump - 1] > 0.0 ? 1.0 : -1.0;
            qsizetype edgeEnd = jump;
            while (edgeEnd + 1 < n && (co.v[edgeEnd + 1] - co.v[edgeEnd]) * sign >= 0.1 * best) {
                ++edgeEnd;
            }
            const double first = co.v[edgeEnd] - co.v[jump - 1];
            // A real step stands out from the CO noise: robust noise of the increments.
            std::sort(absInc.begin(), absInc.end());
            const double noise = 1.4826 * absInc[absInc.size() / 2];
            if (std::abs(first) > 5.0 * noise) {
                r.stepTime = co.t[jump];
                const double before = referenceLevel(recorder, settings.deltaCoTagId, t1,
                                                     settings.reference, settings.referenceWindowS)
                                          .value_or(co.v[jump - 1]);
                r.deltaCo = co.v[edgeEnd] - before;
                if (*r.deltaCo == 0.0) {
                    r.deltaCo.reset();
                }
                qsizetype returnStart = -1;
                for (qsizetype j = edgeEnd + 1; j < n; ++j) {
                    const double d = co.v[j] - co.v[j - 1];
                    if (d * first < 0.0) {
                        if (returnStart < 0) {
                            returnStart = j;
                        }
                        if (std::abs(co.v[j] - before) <= 0.2 * std::abs(first)) {
                            r.pulse = true;
                            r.pulseEnd = co.t[returnStart];
                            break;
                        }
                    } else if (d != 0.0) {
                        returnStart = -1;
                    }
                }
            }
        }
    } else if (settings.deltaCoTagId == 0 && settings.manualDeltaCo != 0.0
               && !std::isnan(settings.manualDeltaCo)) {
        r.deltaCo = settings.manualDeltaCo;
    }

    const double end = r.pulse ? r.pulseEnd : t2;
    if (!(end > r.stepTime)) {
        r.error = QCoreApplication::translate("mb::StepAnalysis",
                                              "Not enough data after the step to measure the ramp");
        return r;
    }

    // Before line.
    if (const auto before = fitRawLine(recorder, pvTag, t1, r.stepTime)) {
        r.slopeBefore = before->slope;
        r.levelAtStep = before->meanV + before->slope * (r.stepTime - before->meanT);
    } else {
        r.slopeBefore = 0.0;
        r.levelAtStep = valueAtTime(recorder, pvTag, r.stepTime);
    }
    if (std::isnan(r.levelAtStep)) {
        r.error = QCoreApplication::translate("mb::StepAnalysis", "No data at C1");
        return r;
    }

    // After line: last 40 % of [stepTime, end].
    const auto after = fitRawLine(recorder, pvTag, r.stepTime + 0.6 * (end - r.stepTime), end);
    if (!after) {
        r.error = QCoreApplication::translate("mb::StepAnalysis",
                                              "Not enough data after the step to measure the ramp");
        return r;
    }
    r.slopeAfter = after->slope;
    r.afterTime = after->meanT;
    r.afterValue = after->meanV;
    // No ramp: neither line moves the PV by more than its noise (3 sigma of the residuals), and
    // the PV did not move after the step either (a self-regulating step stays valid, so its
    // LooksSelfRegulating check can be shown).
    const double noiseTol = std::max(3.0 * after->residualSd, 1e-12);
    const double afterMove = std::abs(r.slopeAfter) * (end - r.stepTime);
    const double beforeMove = std::abs(r.slopeBefore) * std::max(r.stepTime - t1, end - r.stepTime);
    const double levelMove = std::abs(r.afterValue - r.levelAtStep);
    if (afterMove <= noiseTol && beforeMove <= noiseTol && levelMove <= noiseTol) {
        r.error = QCoreApplication::translate("mb::StepAnalysis", "The PV does not ramp after the step");
        return r;
    }
    r.valid = true;

    const double kvDeltaCo = r.slopeAfter - r.slopeBefore;
    if (r.deltaCo) {
        r.kv = kvDeltaCo / *r.deltaCo;
    }
    if (std::abs(kvDeltaCo) >= 1e-12) {
        r.deadTime = (r.afterValue - r.levelAtStep - r.slopeAfter * (r.afterTime - r.stepTime))
                     / (r.slopeBefore - r.slopeAfter);
    }

    if (r.deadTime) {
        const Series raw = dropNaN(extractRows(recorder, pvTag, t1, end));
        double sumSq = 0.0;
        for (qsizetype i = 0; i < raw.t.size(); ++i) {
            const double e = raw.v[i] - integratingModelValue(r, raw.t[i]);
            sumSq += e * e;
        }
        if (!raw.t.isEmpty()) {
            const double rms = std::sqrt(sumSq / double(raw.t.size()));
            r.fitRms = rms;
            const double endValue = valueAtTime(recorder, pvTag, end);
            const double denom = std::abs(endValue - r.levelAtStep);
            if (!std::isnan(denom) && denom > 0.0) {
                r.fitRmsPercent = rms / denom * 100.0;
            }
        }
    }
    return r;
}

QList<IntegratingCheck> checkIntegrating(const Recorder &recorder, const IntegratingResult &result)
{
    QList<IntegratingCheck> out;
    if (!result.valid) {
        return out;
    }
    if (!result.deltaCo) {
        out.append(IntegratingCheck::NoDeltaCo);
    }
    if (!result.deadTime) {
        out.append(IntegratingCheck::NoModel);
    }
    if (result.deadTime && *result.deadTime < 0.0) {
        out.append(IntegratingCheck::NegativeDeadTime);
    }

    if (!result.pulse) {
        const double span = result.t2 - result.stepTime;
        const double width = 0.1 * span;
        const double sign = (result.slopeAfter - result.slopeBefore) >= 0.0 ? 1.0 : -1.0;
        if (span > 0.0) {
            double largest = 0.0;
            std::optional<double> last;
            constexpr int kWindows = 90;
            for (int j = 0; j <= kWindows; ++j) {
                const double from = result.stepTime + j * 0.01 * span;
                const auto line = fitRawLine(recorder, result.tagId, from, from + width);
                if (!line) {
                    continue;
                }
                const double d = (line->slope - result.slopeBefore) * sign;
                largest = std::max(largest, d);
                if (j == kWindows) {
                    last = d;
                }
            }
            // Ignore round-off: the PV slope must have changed by a real amount somewhere.
            const double scale = std::abs(result.slopeBefore) + std::abs(result.slopeAfter);
            if (last && largest > 1e-6 * scale && *last < 0.3 * largest) {
                out.append(IntegratingCheck::LooksSelfRegulating);
            }
        }
    }

    if (std::abs(result.slopeBefore) > 0.1 * std::abs(result.slopeAfter)) {
        out.append(IntegratingCheck::RampBeforeStep);
    }
    if (result.fitRmsPercent && fitQuality(*result.fitRmsPercent) == FitQuality::Poor) {
        out.append(IntegratingCheck::FitPoor);
    }
    return out;
}

} // namespace mb
