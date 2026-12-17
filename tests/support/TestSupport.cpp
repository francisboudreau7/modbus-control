#include "TestSupport.h"

#include <QtGlobal>

#include <chrono>

namespace mbtest {

std::uint64_t testSeed(std::uint64_t defaultSeed, const char *what)
{
    std::uint64_t seed = defaultSeed;
    const QByteArray env = qgetenv("MC_TEST_SEED");
    if (!env.isEmpty()) {
        bool ok = false;
        const qulonglong v = env.toULongLong(&ok);
        if (ok)
            seed = v;
    }
    qInfo("%s: seed %llu (replay with MC_TEST_SEED=%llu)", what, static_cast<unsigned long long>(seed),
          static_cast<unsigned long long>(seed));
    return seed;
}

bool longMode()
{
    return qgetenv("MC_TEST_LONG") == "1";
}

int scaled(int shortCount, int longCount)
{
    return longMode() ? longCount : shortCount;
}

double TestRandom::uniform(double lo, double hi)
{
    return std::uniform_real_distribution<double>(lo, hi)(m_gen);
}

int TestRandom::intIn(int lo, int hi)
{
    return std::uniform_int_distribution<int>(lo, hi)(m_gen);
}

bool TestRandom::chance(double p)
{
    return std::uniform_real_distribution<double>(0.0, 1.0)(m_gen) < p;
}

QByteArray TestRandom::bytes(int n)
{
    QByteArray out(n, '\0');
    for (int i = 0; i < n; ++i)
        out[i] = static_cast<char>(intIn(0, 255));
    return out;
}

Watchdog::Watchdog(double seconds, QString what)
{
    m_thread = std::thread([this, seconds, what = std::move(what)] {
        std::unique_lock lock(m_mutex);
        const auto limit = std::chrono::milliseconds(static_cast<long long>(seconds * 1000.0));
        if (!m_cv.wait_for(lock, limit, [this] { return m_done; }))
            qFatal("watchdog: %s did not finish in %.0f s", qPrintable(what), seconds);
    });
}

Watchdog::~Watchdog()
{
    disarm();
}

void Watchdog::disarm()
{
    {
        std::lock_guard lock(m_mutex);
        m_done = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable())
        m_thread.join();
}

} // namespace mbtest
