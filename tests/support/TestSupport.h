#pragma once

// Shared helpers for the stress, fuzz, rule and guide-number tests (library mctestsupport).
// Header contract: owned by the orchestrator; tasks add helpers only in their own test files.

#include <QByteArray>
#include <QString>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <random>
#include <thread>

namespace mbtest {

/// Seed for a random test: the MC_TEST_SEED environment variable (decimal) when set, else
/// `defaultSeed`. Prints "<what>: seed N (replay with MC_TEST_SEED=N)" with qInfo, so a failing
/// run can be replayed. Call once per test function and pass the seed on.
std::uint64_t testSeed(std::uint64_t defaultSeed, const char *what);

/// True when MC_TEST_LONG=1: tests run their long version (more seeds, longer stress).
bool longMode();

/// `shortCount` in the default gate, `longCount` with MC_TEST_LONG=1.
int scaled(int shortCount, int longCount);

/// Seeded random source (std::mt19937_64). Same seed -> same sequence on every machine.
class TestRandom
{
public:
    explicit TestRandom(std::uint64_t seed) : m_seed(seed), m_gen(seed) {}
    std::uint64_t seed() const { return m_seed; }
    /// Uniform in [lo, hi].
    double uniform(double lo, double hi);
    /// Uniform integer in [lo, hi].
    int intIn(int lo, int hi);
    /// True with probability p.
    bool chance(double p);
    /// One of the values, uniformly.
    template<typename T, std::size_t N> const T &pick(const T (&values)[N])
    {
        return values[static_cast<std::size_t>(intIn(0, static_cast<int>(N) - 1))];
    }
    /// n random bytes.
    QByteArray bytes(int n);
    /// Raw generator, for std distributions.
    std::mt19937_64 &engine() { return m_gen; }

private:
    std::uint64_t m_seed;
    std::mt19937_64 m_gen;
};

/// Fails fast instead of hanging: if not disarmed (destroyed or disarm()) within `seconds`, it
/// prints "watchdog: <what> did not finish in N s" and aborts the test process (qFatal), so a
/// deadlock shows up as a clear failure rather than the 120 s ctest timeout.
class Watchdog
{
public:
    Watchdog(double seconds, QString what);
    ~Watchdog();
    Watchdog(const Watchdog &) = delete;
    Watchdog &operator=(const Watchdog &) = delete;
    void disarm();

private:
    std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_done = false;
    std::thread m_thread;
};

} // namespace mbtest
