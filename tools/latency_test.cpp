// Measures the real round-trip latency of a sound card the same way the engine drives it, with a cable loop.
//
// Patch an output of the interface straight into an input (e.g. UMC22: a jack cable from LINE OUT L into the
// INSTRUMENT input, gain low). Turn speakers down and any direct-monitor switch off first: with direct monitoring on,
// input and output form a feedback loop.
//
// The tool opens the card exactly like the engine (same AlsaDuplex, same calibration and safety margin), then sends
// short clicks and finds them in the input. Because the engine plays input frame i at output frame i, the delay from
// "frame written" to "frame read back" is the round trip a player hears: prefill + converters + USB/bus transport.
//
// Usage: latency_test [--device hw:U22,0] [--period N] [--safety MS] [--prefill N] [--trials N] [--usb-min-period N]
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "audio/AlsaDuplex.h"
#include "audio/DeviceReserve.h"
#include "audio/RtKit.h"

using namespace gs;

static void usage() {
    std::printf(
        "Usage: latency_test [--device hw:U22,0] [--period N] [--safety MS] [--prefill N] [--trials N]\n"
        "                    [--usb-min-period N]\n"
        "Patch an output of the card into an input with a cable before running. Turn monitoring off.\n\n"
        "Cards:\n");
    for (const auto& d : AlsaDuplex::listDevices())
        if (d.canCapture && d.canPlayback)
            std::printf("  %-14s %s%s\n", d.id.c_str(), d.name.c_str(), d.usb ? "  [USB]" : "");
}

int main(int argc, char** argv) {
    AlsaConfig cfg;
    int trials = 10;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> const char* {
            if (i + 1 >= argc) {
                usage();
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--device") cfg.device = next();
        else if (a == "--period") cfg.period = (unsigned)std::atoi(next());
        else if (a == "--safety") cfg.safetyMs = (float)std::atof(next());
        else if (a == "--prefill") cfg.fixedPrefill = (unsigned)std::atoi(next());
        else if (a == "--trials") trials = std::max(1, std::atoi(next()));
        else if (a == "--usb-min-period") cfg.usbMinPeriod = (unsigned)std::atoi(next());
        else {
            usage();
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }

    DeviceReservation reservation;
    std::string msg;
    const int card = AlsaDuplex::cardIndexOf(cfg.device);
    if (card >= 0) reservation.acquire(card, cfg.device, msg);

    AlsaDuplex alsa;
    std::string err;
    bool ok = alsa.open(cfg, err);
    for (int i = 0; i < 10 && !ok && reservation.held(); ++i) {  // PipeWire may still be letting go
        struct timespec ts{0, 100'000'000};
        nanosleep(&ts, nullptr);
        ok = alsa.open(cfg, err);
    }
    if (!ok) {
        std::printf("Cannot open %s: %s\n\n", cfg.device.c_str(), err.c_str());
        usage();
        return 1;
    }
    std::string rtMsg;
    const int rt = makeThreadRealtime(80, rtMsg);

    const unsigned rate = alsa.rate(), period = alsa.period();
    unsigned prefill = cfg.fixedPrefill;
    AlsaCalibration cal;
    if (prefill == 0) {
        cal = alsa.calibrate(0.5);
        const unsigned safety = (unsigned)std::lround(std::max(0.f, cfg.safetyMs) * rate / 1000.0);
        prefill = cal.ok ? cal.usedFrames + safety : period * 8;
    }
    prefill = std::clamp(prefill, period * 2, alsa.maxPrefill());

    std::printf("Device    %s%s\n", cfg.device.c_str(), alsa.usb() ? " (USB)" : "");
    std::printf("Format    %s\n", alsa.formatDesc().c_str());
    std::printf("Rate      %u Hz, period %u frames (%.2f ms)\n", rate, period, 1000.0 * period / rate);
    if (cal.ok)
        std::printf("Calibrate FIFO %u, needed %u frames (+%.1f ms safety)\n", cal.fifoFrames, cal.usedFrames,
                    cfg.safetyMs);
    std::printf("Prefill   %u frames (%.2f ms)\n", prefill, 1000.0 * prefill / rate);
    std::printf("Realtime  %s\n\n", rt > 0 ? "yes" : rtMsg.c_str());

    if (!alsa.start(prefill)) {
        std::printf("Failed to start the card\n");
        return 1;
    }

    std::vector<float> inL(period), inR(period), outL(period), outR(period);
    const unsigned gap = rate * 3 / 10;  // 300 ms between clicks: the previous one has died away
    const unsigned clickLen = 8;
    uint64_t written = 0, readPos = 0;  // frames, counted from start()
    int xruns = 0;
    std::vector<double> results;
    float noisePeak = 0.f;

    // First 300 ms: silence, to learn the noise floor of the input
    auto cycle = [&](const auto& makeOut, const auto& onIn) -> bool {
        if (alsa.readPeriod(inL.data(), inR.data()) < 0) return false;
        onIn(readPos);
        readPos += period;
        makeOut(written);
        if (alsa.writePeriod(outL.data(), outR.data()) < 0) return false;
        written += period;
        return true;
    };
    auto silence = [&](uint64_t) {
        std::fill(outL.begin(), outL.end(), 0.f);
        std::fill(outR.begin(), outR.end(), 0.f);
    };
    while (readPos < gap) {
        if (!cycle(silence, [&](uint64_t) {
                for (unsigned i = 0; i < period; ++i)
                    noisePeak = std::max({noisePeak, std::fabs(inL[i]), std::fabs(inR[i])});
            })) {
            std::printf("xrun while measuring the noise floor; try a larger --safety\n");
            return 1;
        }
    }
    const float threshold = std::max(0.01f, noisePeak * 4.f);
    std::printf("Noise peak %.4f, detection threshold %.4f\n\n", noisePeak, threshold);

    for (int t = 0; t < trials; ++t) {
        const uint64_t clickAt = written + period;  // a period from now, aligned to a period start
        int64_t found = -1;
        bool failed = false;
        while (readPos < clickAt + gap) {
            auto makeOut = [&](uint64_t pos) {
                for (unsigned i = 0; i < period; ++i) {
                    const uint64_t s = pos + i;
                    float v = 0.f;
                    if (s >= clickAt && s < clickAt + clickLen) v = (s - clickAt) < clickLen / 2 ? 0.8f : -0.8f;
                    outL[i] = outR[i] = v;
                }
            };
            auto onIn = [&](uint64_t pos) {
                if (found >= 0 || pos + period <= clickAt) return;
                for (unsigned i = 0; i < period && found < 0; ++i)
                    if (pos + i >= clickAt && (std::fabs(inL[i]) > threshold || std::fabs(inR[i]) > threshold))
                        found = (int64_t)(pos + i);
            };
            if (!cycle(makeOut, onIn)) {
                failed = true;
                break;
            }
        }
        if (failed) {
            ++xruns;
            std::printf("  trial %2d: xrun, restarting\n", t + 1);
            alsa.start(prefill);
            written = readPos = 0;
            continue;
        }
        if (found < 0) {
            std::printf("  trial %2d: click not detected (is the cable patched and the gain up?)\n", t + 1);
            continue;
        }
        const double ms = 1000.0 * (double)(found - (int64_t)clickAt) / rate;
        results.push_back(ms);
        std::printf("  trial %2d: %.2f ms (%lld frames)\n", t + 1, ms, (long long)(found - (int64_t)clickAt));
    }
    alsa.stop();

    if (results.empty()) {
        std::printf("\nNo measurements.\n");
        return 1;
    }
    std::sort(results.begin(), results.end());
    double sum = 0;
    for (double r : results) sum += r;
    std::printf("\nRound trip: median %.2f ms, min %.2f, max %.2f, mean %.2f  (%zu/%d trials, %d xruns)\n",
                results[results.size() / 2], results.front(), results.back(), sum / (double)results.size(),
                results.size(), trials, xruns);
    std::printf("Prefill accounts for %.2f ms; the rest is converters and transport.\n", 1000.0 * prefill / rate);
    return 0;
}
