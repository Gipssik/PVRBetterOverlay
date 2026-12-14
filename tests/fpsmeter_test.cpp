#include <cmath>
#include <cstdio>

#include "fpsmeter.h"

using namespace pd;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static bool near(double a, double b, double eps = 0.01) { return std::fabs(a - b) < eps; }

static void rateFromCounter() {
    RateMeter m(1.0);
    CHECK(!m.rate());
    m.add(10.0, 1000);
    CHECK(!m.rate());
    m.add(10.1, 1009);  // too short a span yet
    CHECK(!m.rate());
    for (int i = 2; i <= 20; ++i) m.add(10.0 + i * 0.1, 1000 + i * 9);  // 90 fps
    CHECK(m.rate() && near(*m.rate(), 90.0));
    // Drops to 45 fps: after a window the old rate is gone.
    double t = 12.0;
    long long f = 1180;
    for (int i = 0; i < 12; ++i) m.add(t += 0.1, f += 4), m.add(t += 0.1, f += 5);
    CHECK(m.rate() && near(*m.rate(), 45.0, 2.6));
}

static void counterRestarts() {
    RateMeter m(1.0);
    for (int i = 0; i <= 10; ++i) m.add(i * 0.1, 5000 + i * 9);
    CHECK(m.rate());
    m.add(1.1, 3);  // a new app's frame index
    CHECK(!m.rate());
    for (int i = 1; i <= 10; ++i) m.add(1.1 + i * 0.1, 3 + i * 12);
    CHECK(m.rate() && near(*m.rate(), 120.0));
}

static void gapStartsOver() {
    RateMeter m(1.0);
    for (int i = 0; i <= 10; ++i) m.add(i * 0.1, i * 9);  // 90 fps
    m.add(60.0, 2000);  // a minute later: no average over the pause
    CHECK(!m.rate());
    m.add(60.5, 2030);
    CHECK(m.rate() && near(*m.rate(), 60.0));
}

static void sameInstantIgnored() {
    RateMeter m(1.0);
    m.add(1.0, 0);
    m.add(1.0, 50);
    m.add(1.5, 45);  // not backwards against the kept sample (0)
    CHECK(m.rate() && near(*m.rate(), 90.0));
}

static void tones() {
    CHECK(fpsTone(90, 90) == 0);
    CHECK(fpsTone(82, 90) == 0);
    CHECK(fpsTone(79, 90) == 1);
    CHECK(fpsTone(45, 90) == 1);
    CHECK(fpsTone(30, 90) == 2);
    CHECK(fpsTone(12, 0) == 0);  // unknown refresh rate
}

static void historySummary() {
    FpsHistory h(60);
    CHECK(!h.summary(0, 60, 90).valid);
    // 50 s at 90 fps, then 10 s at 45 with Smart Smoothing, a reading every half second.
    double t = 0;
    for (; t < 50; t += 0.5) h.add(t, 90, false);
    for (; t < 60; t += 0.5) h.add(t, 45, true);
    const FpsSummary s = h.summary(60, 60, 90);
    CHECK(s.valid);
    CHECK(near(s.seconds, 60, 0.01));
    CHECK(near(s.average, 82.5, 0.01));
    CHECK(near(s.minimum, 45));
    CHECK(near(s.low1, 45));
    CHECK(near(s.fullRate, 50.0 / 60, 0.001));
    CHECK(near(s.smoothing, 10.0 / 60, 0.001));
    // Only the last 30 s: 20 at 90, 10 at 45.
    const FpsSummary half = h.summary(60, 30, 90);
    CHECK(near(half.seconds, 30, 0.01));
    CHECK(near(half.average, 75, 0.01));
}

static void historyLowAndGaps() {
    FpsHistory h(60);
    // One short dip in a minute: the 1% low finds it, the average barely moves.
    for (int i = 0; i < 240; ++i) h.add(i * 0.25, i == 100 ? 30.0f : 90.0f, false);
    const FpsSummary s = h.summary(60, 60, 90);
    CHECK(near(s.minimum, 30));
    CHECK(near(s.low1, 90));  // a quarter second of 60 s is under 1%
    // Unknown readings and pauses don't count as time.
    FpsHistory g(60);
    g.add(0, 90, false);
    g.add(1, 0, false);       // unknown for the next 9 s
    g.add(10, 60, false);
    const FpsSummary gs = g.summary(11, 60, 90);
    CHECK(near(gs.seconds, 2, 0.01));
    CHECK(near(gs.average, 75, 0.01));
    // A reading stands for at most a second when sampling stopped.
    FpsHistory p(60);
    p.add(0, 90, false);
    CHECK(near(p.summary(30, 60, 90).seconds, 1, 0.01));
}

static void historyKeepsAMinute() {
    FpsHistory h(60);
    for (int i = 0; i <= 400; ++i) h.add(i * 0.5, 90, false);
    CHECK(h.points().front().t >= 200 - 60);
    h.add(10, 90, false);  // back in time: starts over
    CHECK(h.points().size() == 1);
    h.add(10, 45, false);  // same instant: replaces
    CHECK(h.points().size() == 1 && near(h.points().back().fps, 45));
}

int main() {
    rateFromCounter();
    counterRestarts();
    gapStartsOver();
    sameInstantIgnored();
    tones();
    historySummary();
    historyLowAndGaps();
    historyKeepsAMinute();
    if (g_failures == 0) std::printf("fpsmeter_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
