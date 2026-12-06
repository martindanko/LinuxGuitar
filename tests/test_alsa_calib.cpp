// Offline tests for the prefill that ALSA calibration settles on (no sound card needed): on HDA the minimum
// playback delay seen decides it; on USB a few packet-sized dips are ignored, and the result never drops below a
// floor of a few packets.
#include <cstdio>
#include <vector>

#include "audio/AlsaDuplex.h"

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

int main() {
    const unsigned X = 768;

    // HDA: steady delays with one deep dip -> the dip counts
    {
        std::vector<long> d(200, 700);
        d[37] = 650;
        const unsigned used = calibrationUsedFrames(d, X, 16, false);
        CHECK(used == X - 650, "HDA used %u, expected %u", used, X - 650);
    }
    // USB: delays alternate by one 48-frame packet, plus 1% one-packet-lower outliers -> outliers ignored
    {
        std::vector<long> d;
        for (int i = 0; i < 200; ++i) d.push_back(i % 2 ? 720 : 672);
        d[10] = d[90] = 624;  // 1%
        const unsigned used = calibrationUsedFrames(d, X, 48, true);
        CHECK(used == X - 672, "USB used %u, expected %u", used, X - 672);
        const unsigned hda = calibrationUsedFrames(d, X, 48, false);
        CHECK(hda == X - 624, "same data as HDA used %u, expected %u", hda, X - 624);
    }
    // USB with many low readings: they are real and must count
    {
        std::vector<long> d(200, 720);
        for (int i = 0; i < 20; ++i) d[i * 10] = 600;  // 10%
        const unsigned used = calibrationUsedFrames(d, X, 48, true);
        CHECK(used == X - 600, "USB frequent lows used %u, expected %u", used, X - 600);
    }
    // Never less than one period; no readings -> one period
    {
        std::vector<long> d(50, (long)X);
        CHECK(calibrationUsedFrames(d, X, 48, true) == 48, "floor at one period");
        CHECK(calibrationUsedFrames({}, X, 16, false) == 16, "empty -> one period");
    }

    // USB whose delay readings all look roomy (as a UMC22's did): the packet floor decides, HDA is unaffected
    {
        std::vector<long> d(200, (long)X - 10);
        CHECK(calibrationUsedFrames(d, X, 48, true, 144) == 144, "USB floor of three packets not applied");
        CHECK(calibrationUsedFrames(d, X, 48, false, 144) == 48, "the USB floor must not apply to HDA");
        std::vector<long> lows(200, 500);  // a card that really needs more than the floor keeps its measurement
        CHECK(calibrationUsedFrames(lows, X, 48, true, 144) == X - 500, "measurement above the floor must win");
    }

    std::printf(g_fail ? "test_alsa_calib: %d failure(s)\n" : "test_alsa_calib: OK\n", g_fail);
    return g_fail ? 1 : 0;
}
