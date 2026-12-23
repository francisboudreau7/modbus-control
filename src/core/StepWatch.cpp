#include "StepWatch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace mb {

namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
/// Tolerance on time differences: poll times are sums of binary fractions.
constexpr double kTimeEps = 1e-6;

constexpr double kSteadyWindowS = 30.0;
constexpr double kSteadyMinS = 10.0;
constexpr std::size_t kSteadyMinSamples = 10;
/// Standard errors the drift must exceed to be called Moving: well beyond the 1 % allowed for
/// false alarms, while a drift of 5 noise widths is 14 standard errors at 10 samples/s.
constexpr double kSteadyT = 4.0;

constexpr double kPreWindowS = 30.0;
/// A pre-step slope is only extrapolated when it is this many standard errors from zero: an
/// error in a slope taken from 30 s grows without bound over a slow response.
constexpr double kPreSlopeT = 4.0;
constexpr double kDetectNoise = 5.0;   ///< response: median of 3 samples this many noise widths away
constexpr double kDetectQuantum = 1.5; ///< ... and more than one step of a quantised signal
/// A quantised signal must have moved this many of its steps before "flat" means anything:
/// below that it shows the same value for long stretches of a slow response.
constexpr double kSettledQuanta = 8.0;
/// A PV that changed only once since the step is either a single jump or the first step of a
/// quantised signal. Only waiting tells them apart: it is believed to be a jump when it has
/// held this many times as long as it took to appear (a slow response would have taken its next
/// step after about twice that), and at least this long.
constexpr double kJumpHoldFactor = 10.0;
constexpr double kJumpHoldS = 60.0;
/// Most rows read after the step: longer recordings are thinned, which keeps a call short and
/// loses nothing on a response that slow. An output change shorter than the thinned interval
/// (under 1 s in a full recording at 10 samples/s) can then go unseen.
constexpr qsizetype kMaxRows = 8000;
constexpr double kNoResponseS = 60.0;
constexpr qsizetype kDenseRows = 16; ///< rows after the step that are always all read
constexpr double kOutputBand = 0.1;    ///< CO may differ from the step's end value by this part of it
constexpr double kStaleSamples = 5.0;  ///< no verdict when the newest PV is this many polls old

// Settled: two trailing windows that grow with the time since the response started, so the test
// scales itself to the unknown time constant.
constexpr double kShortPart = 0.3;
constexpr double kLongPart = 0.6;
constexpr std::size_t kShortMinSamples = 8;
constexpr std::size_t kLongMinSamples = 14;
/// Short window: difference of its halves (plus one standard error) as part of the total change.
/// A first-order response reaches this at about 3.6 T (97 %).
constexpr double kShortFlat = 0.025;
/// ... and the noise must leave that judgeable: the standard error alone at most this part of
/// the limit, else the window is widened.
constexpr double kShortMaxError = 0.6;
/// Long window: distance of its earlier quarters from the last one. The short window alone is
/// flat for a moment at the peak of an overshoot; the long one still sees the way up.
constexpr double kLongFlat = 0.08;

// RampLongEnough.
constexpr double kRampMinS = 10.0;
constexpr double kRampResponseFactor = 2.0;
constexpr double kRampPart = 0.5;   ///< window as part of the time since the response
constexpr double kRampBend = 0.15;  ///< slope change between the halves, part of the slope
constexpr std::size_t kRampMinSamples = 12;

struct Point {
    double t;
    double v;
};

/// Least-squares line v = mean + slope (t - tMean).
struct Line {
    double tMean = 0.0;
    double mean = 0.0;
    double slope = 0.0;
    double sxx = 0.0;
    double sigma = 0.0;       ///< standard deviation around the line
    double correlation = 1.0; ///< factor on standard errors for correlated (damped) noise

    double at(double t) const { return mean + slope * (t - tMean); }
    double slopeError() const { return sxx > 0.0 ? sigma * correlation / std::sqrt(sxx) : 0.0; }
};

Line fitLine(const Point *p, std::size_t n)
{
    Line line;
    if (n == 0)
        return line;
    for (std::size_t i = 0; i < n; ++i) {
        line.tMean += p[i].t;
        line.mean += p[i].v;
    }
    line.tMean /= double(n);
    line.mean /= double(n);
    double sxy = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double x = p[i].t - line.tMean;
        line.sxx += x * x;
        sxy += x * (p[i].v - line.mean);
    }
    if (line.sxx > 0.0)
        line.slope = sxy / line.sxx;
    if (n < 3)
        return line;
    double ss = 0.0;
    double lagged = 0.0;
    double previous = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double r = p[i].v - line.at(p[i].t);
        ss += r * r;
        if (i > 0)
            lagged += r * previous;
        previous = r;
    }
    line.sigma = std::sqrt(ss / double(n - 2));
    // A transmitter's damping makes neighbouring samples alike: they carry less information
    // than independent ones (first-order autoregressive noise).
    if (ss > 0.0) {
        // Less what white noise shows by chance in that few samples.
        const double r1 = std::clamp(lagged / ss - 1.0 / std::sqrt(double(n)), 0.0, 0.9);
        line.correlation = std::sqrt((1.0 + r1) / (1.0 - r1));
    }
    return line;
}

/// Non-NaN samples of `tag` in every `stride`-th row of [first, last), counted from the newest
/// row so that it is always among them.
std::vector<Point> samples(const Recorder &recorder, TagId tag, qsizetype first, qsizetype last,
                           qsizetype stride = 1)
{
    std::vector<Point> out;
    if (last <= first)
        return out;
    out.reserve(std::size_t((last - first) / stride + 1));
    for (qsizetype row = first + (last - 1 - first) % stride; row < last; row += stride) {
        const double v = recorder.valueAt(row, tag);
        if (!std::isnan(v))
            out.push_back({recorder.timeAt(row), v});
    }
    return out;
}

/// Differences below this are rounding of the value, not a change of the signal.
double roundingFloor(double level)
{
    return 1e-6 * std::max(1.0, std::abs(level));
}

/// Index of the first point with time >= t.
std::size_t firstAt(const std::vector<Point> &p, double t)
{
    const auto it = std::lower_bound(p.begin(), p.end(), t - kTimeEps,
                                     [](const Point &a, double time) { return a.t < time; });
    return std::size_t(it - p.begin());
}

/// Means of the consecutive equal time slices of [from, to]; false when one of them is empty.
template<std::size_t N>
bool sliceMeans(const std::vector<Point> &p, double from, double to, std::array<double, N> &means,
                std::array<std::size_t, N> &counts)
{
    std::array<double, N> sum{};
    counts = {};
    const double width = (to - from) / double(N);
    for (std::size_t i = firstAt(p, from); i < p.size(); ++i) {
        const auto k = std::size_t(std::clamp((p[i].t - from) / width, 0.0, double(N - 1)));
        sum[k] += p[i].v;
        ++counts[k];
    }
    for (std::size_t k = 0; k < N; ++k) {
        if (counts[k] == 0)
            return false;
        means[k] = sum[k] / double(counts[k]);
    }
    return true;
}

struct Noise {
    double sigma;       ///< before the step
    double correlation; ///< see Line::correlation
    double threshold;   ///< smallest distance from the pre-step line that counts as a change
    double quantum;     ///< smallest change seen between samples, 0 for none
    bool singleJump;    ///< the PV changed once since before the step: see kJumpHoldFactor
};

/// Standard error of the difference of two means of the noise.
double meanDifferenceError(const Noise &noise, std::size_t a, std::size_t b)
{
    return noise.sigma * noise.correlation * std::sqrt(1.0 / double(a) + 1.0 / double(b));
}

/// `r` is the PV minus the pre-step line, from the step on; `dt` the sample interval.
bool isSettled(const std::vector<Point> &r, const Noise &noise, double responseTime,
               double responseDelay, double dt)
{
    const double end = r.back().t;
    const double since = end - responseTime;
    double shortW = std::max(kShortPart * since, double(kShortMinSamples) * dt);
    double longW = std::max(kLongPart * since, double(kLongMinSamples) * dt);
    if (longW > since)
        return false;
    if (noise.singleJump && since < std::max(kJumpHoldS, kJumpHoldFactor * responseDelay))
        return false;

    std::array<double, 2> half{};
    std::array<std::size_t, 2> halfN{};
    if (!sliceMeans(r, end - shortW, end, half, halfN))
        return false;
    // With much noise the window is made wide enough to judge (which also demands more of the
    // response's flatness): n samples give a standard error of 2 sigma / sqrt(n).
    const double limit = kShortMaxError * kShortFlat * std::abs(half[1]);
    if (limit <= 0.0)
        return false;
    const double needed = std::pow(2.0 * noise.sigma * noise.correlation / limit, 2);
    if (needed * dt > shortW) {
        shortW = needed * dt;
        longW = std::max(longW, shortW);
        if (longW > since || !sliceMeans(r, end - shortW, end, half, halfN))
            return false;
    }
    const double change = std::abs(half[1]);
    if (change <= noise.threshold
        || (!noise.singleJump && change < kSettledQuanta * noise.quantum))
        return false; // back where it was, never left, or too coarse to tell
    if (std::abs(half[1] - half[0]) + meanDifferenceError(noise, halfN[0], halfN[1])
        > kShortFlat * change)
        return false;

    std::array<double, 4> quarter{};
    std::array<std::size_t, 4> quarterN{};
    if (!sliceMeans(r, end - longW, end, quarter, quarterN))
        return false;
    for (std::size_t k = 0; k < 3; ++k) {
        if (std::abs(quarter[k] - quarter[3])
            > kLongFlat * change + 2.0 * meanDifferenceError(noise, quarterN[k], quarterN[3]))
            return false;
    }
    return true;
}

bool isRamping(const std::vector<Point> &r, const Noise &noise, double responseTime,
               double responseDelay, double dt)
{
    const double end = r.back().t;
    const double since = end - responseTime;
    const double width = std::max({kRampMinS, kRampResponseFactor * responseDelay,
                                   kRampPart * since, double(kRampMinSamples) * dt});
    if (width > since + kTimeEps)
        return false;
    const std::size_t first = firstAt(r, end - width);
    const std::size_t n = r.size() - first;
    const std::size_t half = firstAt(r, end - width / 2.0) - first;
    if (half < 4 || n - half < 4)
        return false;
    const Line all = fitLine(r.data() + first, n);
    const Line a = fitLine(r.data() + first, half);
    const Line b = fitLine(r.data() + first + half, n - half);
    const double slope = std::abs(all.slope);
    if (slope * width <= noise.threshold)
        return false;
    // The error uses the pre-step noise: a bent response must not widen its own tolerance.
    const double error = noise.sigma * noise.correlation * std::sqrt(1.0 / a.sxx + 1.0 / b.sxx);
    return std::abs(a.slope - b.slope) + error <= kRampBend * slope;
}

} // namespace

SteadyCheck checkSteady(const Recorder &recorder, TagId pv, TagId co, double now)
{
    SteadyCheck check;
    auto [first, last] = recorder.rowRange(now - kSteadyWindowS - kTimeEps, now);
    // Only what follows the last output change says anything about the PV now.
    double previous = kNan;
    const qsizetype windowFirst = first;
    for (qsizetype row = windowFirst; row < last; ++row) {
        const double v = recorder.valueAt(row, co);
        if (std::isnan(v))
            continue;
        if (!std::isnan(previous) && std::abs(v - previous) > roundingFloor(previous))
            first = row;
        previous = v;
    }
    const std::vector<Point> p = samples(recorder, pv, first, last);
    if (p.empty())
        return check;
    check.seconds = now - p.front().t;
    if (p.size() < kSteadyMinSamples || check.seconds < kSteadyMinS - kTimeEps)
        return check;

    const Line line = fitLine(p.data(), p.size());
    check.level = line.mean;
    check.noise = line.sigma;
    check.drift = line.slope * check.seconds;
    const double limit = std::max(kSteadyT * line.slopeError() * check.seconds,
                                  roundingFloor(line.mean));
    check.state = std::abs(check.drift) > limit ? SteadyState::Moving : SteadyState::Steady;
    return check;
}

std::optional<OutputStep> findOutputStep(const Recorder &recorder, TagId co, double since,
                                         double minChange, bool settledOnly)
{
    double base = kNan;
    double baseTime = kNan;
    const qsizetype sinceRow = recorder.rowAtOrBefore(since);
    for (qsizetype row = sinceRow; row >= 0 && std::isnan(base); --row) {
        base = recorder.valueAt(row, co);
        baseTime = recorder.timeAt(row);
    }
    if (std::isnan(base))
        return std::nullopt;

    const std::vector<Point> p = samples(recorder, co, sinceRow + 1, recorder.size());
    const double least = minChange * (1.0 - 1e-9);
    double lastBefore = baseTime;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const double change = p[i].v - base;
        if (std::abs(change) < least) {
            lastBefore = p[i].t;
            continue;
        }
        const bool newest = i + 1 == p.size();
        const bool stays = !newest && (p[i + 1].v - base) * change > 0.0
                           && std::abs(p[i + 1].v - base) >= least;
        if (!stays && (settledOnly || !newest))
            continue; // a single-sample spike, or not confirmed yet
        // A step caught in the middle of a write takes more than one poll: follow it to its end.
        std::size_t end = i;
        while (end + 1 < p.size() && (p[end + 1].v - p[end].v) * change > 0.0)
            ++end;
        OutputStep step;
        step.before = base;
        step.after = p[end].v;
        step.lastBefore = lastBefore;
        step.time = p[i].t;
        return step;
    }
    return std::nullopt;
}

StepProgress watchStep(const Recorder &recorder, TagId pv, TagId co, const OutputStep &step,
                       ProcessType type, double now)
{
    StepProgress progress;
    progress.elapsed = now - step.time;
    const auto waiting = [&progress] {
        progress.phase = progress.elapsed >= kNoResponseS ? StepPhase::NoResponse
                                                          : StepPhase::Waiting;
        return progress;
    };
    if (!(now >= step.time))
        return waiting();

    // Has the output moved again?
    const auto [stepRow, endRow] = recorder.rowRange(step.time, now);
    const double band = kOutputBand * std::abs(step.after - step.before);
    const double low = std::min(step.before, step.after) - band;
    const double high = std::max(step.before, step.after) + band;
    bool arrived = false;
    int onTheWay = 0;
    double lastTime = step.lastBefore;
    const qsizetype stride = std::max<qsizetype>(1, (endRow - stepRow) / kMaxRows);
    qsizetype seen = stepRow - 1; // newest row already checked
    for (qsizetype row = stepRow; row < endRow;) {
        const double v = recorder.valueAt(row, co);
        if (!std::isnan(v)) {
            const bool atEnd = std::abs(v - step.after) <= band;
            // The first polls may still show the edge itself.
            const bool edge = !arrived && !atEnd && v >= low && v <= high && ++onTheWay <= 3;
            if (!atEnd && !edge) {
                // The change may have happened among the rows skipped.
                for (qsizetype k = seen + 1; k < row; ++k) {
                    const double u = recorder.valueAt(k, co);
                    if (std::isnan(u))
                        continue;
                    if (std::abs(u - step.after) > band)
                        break;
                    lastTime = recorder.timeAt(k);
                }
                progress.phase = StepPhase::OutputChanged;
                progress.suggestedC2 = lastTime;
                return progress;
            }
            arrived = arrived || atEnd;
            lastTime = recorder.timeAt(row);
        }
        seen = row;
        const qsizetype next = row + (row - stepRow < kDenseRows ? 1 : stride);
        row = next >= endRow && row < endRow - 1 ? endRow - 1 : next;
    }

    const auto preRange = recorder.rowRange(step.time - kPreWindowS, step.time);
    std::vector<Point> pre = samples(recorder, pv, preRange.first, preRange.second);
    while (!pre.empty() && pre.back().t >= step.time - kTimeEps)
        pre.pop_back();
    if (pre.empty())
        return waiting();
    Line line = fitLine(pre.data(), pre.size());
    if (pre.size() < 3 || std::abs(line.slope) <= kPreSlopeT * line.slopeError())
        line.slope = 0.0;

    // Residuals: the PV minus where it was heading before the step.
    std::vector<Point> r = samples(recorder, pv, stepRow, endRow, stride);
    if (r.size() < 3)
        return waiting();
    const double floor = roundingFloor(line.mean);
    // The signal's quantum: the smallest change seen between two samples.
    double quantum = std::numeric_limits<double>::infinity();
    int changes = 0;
    const auto noteQuantum = [&quantum, &changes, floor](double a, double b) {
        const double d = std::abs(b - a);
        if (d > floor) {
            quantum = std::min(quantum, d);
            ++changes;
        }
    };
    for (std::size_t i = 1; i < pre.size(); ++i)
        noteQuantum(pre[i - 1].v, pre[i].v);
    double previous = pre.back().v;
    double largest = 0.0;
    for (Point &point : r) {
        noteQuantum(previous, point.v);
        previous = point.v;
        point.v -= line.at(point.t);
        largest = std::max(largest, std::abs(point.v));
    }
    if (!std::isfinite(quantum))
        quantum = 0.0;

    Noise noise;
    noise.sigma = line.sigma;
    noise.correlation = line.correlation;
    noise.quantum = quantum;
    noise.singleJump = changes == 1;
    noise.threshold = std::max({kDetectNoise * line.sigma, floor,
                                std::min(kDetectQuantum * quantum, 0.5 * largest)});

    std::size_t response = r.size();
    for (std::size_t i = 2; i < r.size(); ++i) {
        const double a = r[i - 2].v;
        const double b = r[i - 1].v;
        const double c = r[i].v;
        const double median = std::max(std::min(a, b), std::min(std::max(a, b), c));
        if (std::abs(median) > noise.threshold) {
            response = i - 1;
            break;
        }
    }
    if (response == r.size())
        return waiting();
    progress.responseTime = r[response].t;
    progress.phase = StepPhase::Responding;

    const double dt = (r.back().t - r.front().t) / double(r.size() - 1);
    if (now - r.back().t > kStaleSamples * dt + 1.0)
        return progress; // the PV is missing: nothing can be said about it now

    if (type == ProcessType::Integrating) {
        if (isRamping(r, noise, progress.responseTime, progress.responseTime - step.time, dt)) {
            progress.phase = StepPhase::RampLongEnough;
            progress.suggestedC2 = now;
        }
    } else if (isSettled(r, noise, progress.responseTime, progress.responseTime - step.time,
                         dt)) {
        progress.phase = StepPhase::Settled;
        progress.suggestedC2 = now;
    }
    return progress;
}

} // namespace mb
