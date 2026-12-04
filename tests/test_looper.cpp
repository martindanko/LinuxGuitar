// Offline looper tests: record and play back, the fade-out after Stop plays the loop (not one held sample), and a
// recorded loop survives an audio restart at the same sample rate.
#include <cmath>
#include <cstdio>
#include <vector>

#include "audio/Looper.h"

using namespace gs;

static int g_fail = 0;
#define CHECK(cond, ...)              \
    do {                              \
        if (!(cond)) {                \
            std::printf("  FAIL: ");  \
            std::printf(__VA_ARGS__); \
            std::printf("\n");        \
            ++g_fail;                 \
        }                             \
    } while (0)

static constexpr double kFs = 48000.0;
static constexpr int kBlock = 64;
static uint64_t g_t = 0;

// Runs `frames` frames: a 440 Hz sine in (or silence), the looper's output collected
static std::vector<float> runFor(Looper& lp, int frames, bool input) {
    std::vector<float> out;
    std::vector<float> in(kBlock), L(kBlock), R(kBlock);
    for (int done = 0; done < frames; done += kBlock) {
        for (int i = 0; i < kBlock; ++i) {
            in[(size_t)i] = input ? 0.5f * (float)std::sin(2.0 * M_PI * 440.0 * (double)(g_t + (uint64_t)i) / kFs) : 0.f;
            L[(size_t)i] = R[(size_t)i] = 0.f;
        }
        g_t += kBlock;
        lp.process(in.data(), in.data(), L.data(), R.data(), kBlock);
        out.insert(out.end(), L.begin(), L.end());
    }
    return out;
}

static int zeroCrossings(const std::vector<float>& x, size_t from, size_t to) {
    int n = 0;
    for (size_t i = from + 1; i < to && i < x.size(); ++i)
        if ((x[i - 1] < 0.f) != (x[i] < 0.f)) ++n;
    return n;
}

int main() {
    std::printf("record and play\n");
    Looper lp;
    lp.prepare(kFs, 10.0);
    lp.pressMain();  // record
    runFor(lp, 24000, true);
    lp.pressMain();  // play
    const auto play = runFor(lp, 9600, false);
    CHECK(lp.state() == Looper::Playing, "state %d after record + play", (int)lp.state());
    CHECK(std::fabs(lp.lengthSec() - 0.5f) < 0.01f, "loop length %.3f s, expected 0.5", lp.lengthSec());
    CHECK(zeroCrossings(play, 4800, 9600) > 70, "playback isn't the recorded sine");

    std::printf("fade-out after Stop\n");
    lp.pressStop();
    const auto fade = runFor(lp, 960, false);  // the fade is 10 ms = 480 frames
    CHECK(zeroCrossings(fade, 0, 400) >= 5, "the fade-out holds one sample instead of playing the loop (%d crossings)",
          zeroCrossings(fade, 0, 400));
    float tail = 0.f;
    for (size_t i = 600; i < fade.size(); ++i) tail = std::max(tail, std::fabs(fade[i]));
    CHECK(tail == 0.f, "still sounding after the fade (%g)", tail);

    std::printf("audio restart keeps the loop\n");
    lp.prepare(kFs, 10.0);
    CHECK(lp.state() == Looper::Stopped, "state %d after a restart, expected Stopped", (int)lp.state());
    CHECK(std::fabs(lp.lengthSec() - 0.5f) < 0.01f, "loop length %.3f s after a restart", lp.lengthSec());
    lp.pressMain();  // play again
    const auto again = runFor(lp, 4800, false);
    CHECK(zeroCrossings(again, 1000, 4800) > 60, "the kept loop doesn't play");

    std::printf("a different sample rate starts empty\n");
    lp.prepare(44100.0, 10.0);
    CHECK(lp.state() == Looper::Empty && lp.lengthSec() == 0.f, "expected an empty looper at a new rate");

    if (g_fail) {
        std::printf("%d check(s) FAILED\n", g_fail);
        return 1;
    }
    std::printf("all looper checks passed\n");
    return 0;
}
