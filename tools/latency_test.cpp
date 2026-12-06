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

// Where the burst template best matches the recording, at lag >= minLag. shape is the normalised correlation there
// (1 = exactly the burst's shape, scaled; noise gives low values); peak is the loudest sample in that stretch.
struct Match {
    long lag = -1;
    float shape = 0.f, peak = 0.f;
    bool inverted = false;
};
static Match findBurst(const std::vector<float>& x, const std::vector<float>& t, unsigned minLag) {
    Match best;
    double tt = 0;
    for (float v : t) tt += (double)v * v;
    double bestDot = 0;
    for (size_t lag = minLag; lag + t.size() <= x.size(); ++lag) {
        double dot = 0;
        for (size_t i = 0; i < t.size(); ++i) dot += (double)x[lag + i] * t[i];
        if (std::fabs(dot) > std::fabs(bestDot)) {
            bestDot = dot;
            best.lag = (long)lag;
        }
    }
    if (best.lag < 0) return best;
    double xx = 0;
    for (size_t i = 0; i < t.size(); ++i) {
        const float v = x[(size_t)best.lag + i];
        xx += (double)v * v;
        best.peak = std::max(best.peak, std::fabs(v));
    }
    best.shape = (xx > 0 && tt > 0) ? (float)(std::fabs(bestDot) / std::sqrt(xx * tt)) : 0.f;
    best.inverted = bestDot < 0;
    return best;
}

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
    const unsigned clickLen = rate / 250;  // 4 ms: four cycles of 1 kHz, faded in and out (see burst below)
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

    // The burst that is sent, used as a template to find it in the input (a matched filter): noise or hum that only
    // happens to be loud doesn't have its shape, so it isn't mistaken for the click
    std::vector<float> burst(clickLen);
    for (unsigned i = 0; i < clickLen; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * (double)i / (clickLen - 1));  // smooth start and end
        burst[i] = (float)(0.5 * w * std::sin(2.0 * M_PI * 1000.0 * (double)i / rate));
    }
    // The click can't come back sooner than the prefill; anything earlier is noise
    const unsigned minLag = prefill > period ? prefill - period : 0;

    for (int t = 0; t < trials; ++t) {
        const uint64_t clickAt = written + period;  // a period from now, aligned to a period start
        bool failed = false;
        std::vector<float> recL, recR;  // input from the click onwards
        recL.reserve(gap + period);
        recR.reserve(gap + period);
        while (readPos < clickAt + gap) {
            auto makeOut = [&](uint64_t pos) {
                for (unsigned i = 0; i < period; ++i) {
                    const uint64_t s = pos + i;
                    outL[i] = outR[i] = (s >= clickAt && s < clickAt + clickLen) ? burst[s - clickAt] : 0.f;
                }
            };
            auto onIn = [&](uint64_t pos) {
                for (unsigned i = 0; i < period; ++i)
                    if (pos + i >= clickAt) {
                        recL.push_back(inL[i]);
                        recR.push_back(inR[i]);
                    }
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
        const Match m = std::max(findBurst(recL, burst, minLag), findBurst(recR, burst, minLag),
                                 [](const Match& a, const Match& b) { return a.shape < b.shape; });
        if (m.lag < 0 || m.shape < 0.6f || m.peak < threshold) {
            const char* why = m.peak < threshold ? "no click in the input -- raise the output volume or input gain"
                                                 : "only noise, not the click's shape -- check the cable, and that monitoring and 48V are off";
            std::printf("  trial %2d: not found: %s (loudest %.4f, shape match %.2f)\n", t + 1, why, m.peak, m.shape);
            continue;
        }
        const double ms = 1000.0 * (double)m.lag / rate;
        results.push_back(ms);
        std::printf("  trial %2d: %.2f ms (%ld frames), level %.3f, shape match %.2f%s\n", t + 1, ms, m.lag, m.peak, m.shape,
                    m.inverted ? ", polarity inverted" : "");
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
