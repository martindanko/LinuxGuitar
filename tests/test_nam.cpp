// Offline tests for the NAM Capture effect: loading .nam files and what they say about themselves, pass-through with no
// capture, silence in / silence out, the same output whatever the block size, clean model swaps, bad files, and the
// CPU cost of a standard-size capture at the engine's 16-frame periods.
// Uses NeuralAmpModelerCore's example captures (third_party/nam/example_models, MIT).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#include "fx/Effect.h"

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

static const std::string kModels = std::string(GS_NAM_DIR) + "/example_models/";
static constexpr double kRate = 48000.0;

// Per-process temp file names, so parallel test runs don't collide
static std::string tmpPath(const char* tag) { return "/tmp/gs_test_nam_" + std::to_string(getpid()) + "_" + tag + ".nam"; }

// A plucked-ish test tone: a decaying 110 Hz saw with some harmonics, about guitar DI level
static std::vector<float> testSignal(int n) {
    std::vector<float> x((size_t)n);
    for (int i = 0; i < n; ++i) {
        const double t = i / kRate, ph = std::fmod(t * 110.0, 1.0);
        x[(size_t)i] = (float)(0.3 * std::exp(-2.0 * t) * (2.0 * ph - 1.0));
    }
    return x;
}

static std::vector<float> run(Effect& fx, const std::vector<float>& in, int block) {
    std::vector<float> L = in, R = in;
    for (size_t i = 0; i < in.size(); i += (size_t)block) {
        const int n = (int)std::min<size_t>((size_t)block, in.size() - i);
        fx.process(L.data() + i, R.data() + i, n);
    }
    return L;
}

static std::unique_ptr<Effect> loaded(const std::string& file, int maxBlock = 1024) {
    auto fx = createEffect("namcapture");
    if (!fx) return nullptr;
    fx->prepare(kRate, maxBlock);
    std::string err;
    if (!fx->loadFile(file, err)) {
        std::printf("  load %s: %s\n", file.c_str(), err.c_str());
        return nullptr;
    }
    fx->prepare(kRate, maxBlock);  // as the engine does after a change; also takes the model in without the audio thread
    return fx;
}

static void testRegistered() {
    std::printf("registered\n");
    auto fx = createEffect("namcapture");
    CHECK(fx != nullptr, "namcapture is not a known effect type");
    if (!fx) return;
    CHECK(fx->acceptsFile() && fx->fileKind() == Effect::FileKind::Capture, "should take a capture file");
    CHECK(std::string(fx->displayName()) == "NAM Capture", "empty slot name is %s", fx->displayName());
}

static void testPassThroughWhenEmpty() {
    std::printf("pass-through with no capture\n");
    auto fx = createEffect("namcapture");
    fx->prepare(kRate, 256);
    const auto in = testSignal(4800);
    const auto out = run(*fx, in, 64);
    float d = 0.f;
    for (size_t i = 0; i < in.size(); ++i) d = std::max(d, std::fabs(out[i] - in[i]));
    CHECK(d == 0.f, "an empty capture slot changed the signal (max diff %g)", d);
}

static void testMetadata() {
    std::printf("metadata\n");
    auto fx = loaded(kModels + "wavenet.nam");
    CHECK(fx != nullptr, "wavenet.nam did not load");
    if (!fx) return;
    CHECK(std::string(fx->displayName()) == "Capture: Amp", "amp capture shows as %s", fx->displayName());
    CHECK(fx->category() == FxCategory::Amp, "amp capture should use the Amp colour");
    const std::string l = fx->fileLabel();
    CHECK(l.find("Test Model") != std::string::npos, "label lacks the capture name: %s", l.c_str());
    CHECK(l.find("Darkglass Electronics Microtubes 900 v2") != std::string::npos, "label lacks the gear: %s", l.c_str());
    CHECK(l.find("48 kHz") != std::string::npos && l.find("level-matched") != std::string::npos, "label lacks tags: %s", l.c_str());
    CHECK(fx->fileWarning().empty(), "no warning expected at 48 kHz: %s", fx->fileWarning().c_str());
    CHECK(!fx->includesCabinet(), "an amp capture doesn't include a cab");

    // The same capture relabelled as a pedal / amp + cab
    std::ifstream f(kModels + "wavenet.nam");
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();
    for (const char* gt : {"pedal", "amp_cab"}) {
        std::string t = text;
        const size_t at = t.find("\"gear_type\": \"amp\"");
        CHECK(at != std::string::npos, "test model format changed");
        if (at == std::string::npos) return;
        t.replace(at, 18, std::string("\"gear_type\": \"") + gt + "\"");
        const std::string tmp = tmpPath(gt);
        std::ofstream(tmp) << t;
        auto p = loaded(tmp);
        CHECK(p != nullptr, "relabelled capture did not load");
        if (!p) continue;
        if (std::string(gt) == "pedal") {
            CHECK(std::string(p->displayName()) == "Capture: Pedal", "pedal shows as %s", p->displayName());
            CHECK(p->category() == FxCategory::Drive, "a pedal should use the drive colour");
        } else {
            CHECK(p->includesCabinet(), "amp_cab should report a cabinet");
        }
        std::remove(tmp.c_str());
    }

    // A capture made at 48 kHz on a 44.1 kHz card gets a warning
    auto w = createEffect("namcapture");
    w->prepare(44100.0, 256);
    std::string err;
    w->loadFile(kModels + "wavenet.nam", err);
    CHECK(!w->fileWarning().empty(), "expected a sample-rate warning at 44.1 kHz");
}

static void testSilenceAndBlocks() {
    for (const char* m : {"wavenet.nam", "lstm.nam", "wavenet_a1_standard.nam", "A2.nam"}) {
        std::printf("%s: silence, block sizes\n", m);
        auto a = loaded(kModels + m), b = loaded(kModels + m);
        CHECK(a && b, "%s did not load", m);
        if (!a || !b) continue;
        const auto quiet = run(*a, std::vector<float>(4800, 0.f), 64);
        float mx = 0.f;
        for (float v : quiet) mx = std::max(mx, std::fabs(v));
        CHECK(mx < 0.02f, "%s: silence in gives %g out", m, mx);

        a->reset();
        auto a2 = loaded(kModels + m), b2 = loaded(kModels + m);
        const auto in = testSignal(9600);
        const auto o16 = run(*a2, in, 16), o256 = run(*b2, in, 256);
        float d = 0.f, peak = 0.f;
        bool finite = true;
        for (size_t i = 0; i < in.size(); ++i) {
            d = std::max(d, std::fabs(o16[i] - o256[i]));
            peak = std::max(peak, std::fabs(o16[i]));
            finite = finite && std::isfinite(o16[i]);
        }
        CHECK(finite, "%s: output not finite", m);
        CHECK(peak > 1e-3f && peak < 8.f, "%s: output level %g out of range", m, peak);
        CHECK(d < 1e-3f * std::max(1.f, peak), "%s: 16- and 256-frame blocks differ by %g", m, d);
    }
}

static void testSwap() {
    std::printf("swap mid-stream\n");
    auto fx = loaded(kModels + "wavenet.nam", 64);
    if (!fx) return;
    const auto in = testSignal(9600);
    std::vector<float> L = in, R = in;
    float jump = 0.f;
    for (size_t i = 0; i < in.size(); i += 64) {
        if (i == 4800) {
            std::string err;
            CHECK(fx->loadFile(kModels + "lstm.nam", err), "swap load failed: %s", err.c_str());
        }
        fx->process(L.data() + i, R.data() + i, 64);
        if (i >= 64) jump = std::max(jump, std::fabs(L[i] - L[i - 1]));
    }
    bool finite = true;
    for (float v : L) finite = finite && std::isfinite(v);
    CHECK(finite, "output not finite across a swap");
    CHECK(jump < 0.5f, "click at a block edge (step %g)", jump);
}

static void testBadFiles() {
    std::printf("bad files\n");
    auto fx = createEffect("namcapture");
    fx->prepare(kRate, 256);
    std::string err;
    CHECK(!fx->loadFile("/nonexistent/x.nam", err) && !err.empty(), "missing file should fail with a message");
    const std::string tmp = tmpPath("bad");
    std::ofstream(tmp) << "this is not json";
    err.clear();
    CHECK(!fx->loadFile(tmp, err) && !err.empty(), "garbage should fail with a message");
    std::ofstream(tmp) << "{\"architecture\": \"Mystery\", \"config\": {}, \"weights\": []}";
    err.clear();
    CHECK(!fx->loadFile(tmp, err) && !err.empty(), "unknown architecture should fail with a message");
    std::remove(tmp.c_str());
    CHECK(fx->fileLabel().empty(), "a failed load must not change the slot");
}


static void testNanInput() {
    std::printf("NaN in the input, Tone on\n");
    auto fx = loaded(kModels + "wavenet.nam", 64);
    if (!fx) return;
    fx->setParam("tone", 4.f);
    auto in = testSignal(9600);
    in[1000] = std::nanf("");
    in[1001] = INFINITY;
    const auto out = run(*fx, in, 64);
    bool finite = true;
    float lateRms = 0.f;
    for (size_t i = 0; i < out.size(); ++i) {
        finite = finite && std::isfinite(out[i]);
        if (i >= 4800) lateRms += out[i] * out[i];
    }
    CHECK(finite, "a NaN in the input reached the output");
    CHECK(lateRms > 1e-6f, "the effect went silent after a NaN");
}

static void testLongBlocks() {
    std::printf("blocks longer than prepared\n");
    auto a = loaded(kModels + "wavenet.nam", 64), b = loaded(kModels + "wavenet.nam", 64);
    if (!a || !b) return;
    const auto in = testSignal(4096);
    const auto o64 = run(*a, in, 64), o1024 = run(*b, in, 1024);  // 1024 > the 64 it was prepared for
    float d = 0.f;
    for (size_t i = 0; i < in.size(); ++i) d = std::max(d, std::fabs(o64[i] - o1024[i]));
    CHECK(d < 1e-4f, "processing 1024 frames at once differs by %g", d);
}

static void testAdopt() {
    std::printf("adopting a capture loaded elsewhere\n");
    auto card = createEffect("namcapture");
    card->prepare(kRate, 64);
    auto worker = createEffect("namcapture");  // as the UI's loader thread does
    worker->prepare(kRate, 64);
    std::string err;
    CHECK(worker->loadFile(kModels + "wavenet.nam", err), "worker load failed: %s", err.c_str());
    CHECK(card->adoptFile(*worker), "adoptFile failed");
    CHECK(card->fileLabel().find("Test Model") != std::string::npos, "adopted label: %s", card->fileLabel().c_str());
    const auto in = testSignal(4800);
    const auto out = run(*card, in, 64);
    float d = 0.f;
    for (size_t i = 0; i < in.size(); ++i) d = std::max(d, std::fabs(out[i] - in[i]));
    CHECK(d > 1e-3f, "the adopted capture isn't running");
    auto other = createEffect("cabinet");
    CHECK(!card->adoptFile(*other), "adopting from a different effect type should fail");
    worker.reset();  // the worker's object goes away; the card must still work
    const auto out2 = run(*card, in, 64);
    bool finite = true;
    for (float v : out2) finite = finite && std::isfinite(v);
    CHECK(finite, "output not finite after the worker's effect was freed");
}

static void testCpu() {
    std::printf("CPU, standard capture at 16-frame blocks\n");
    auto fx = loaded(kModels + "wavenet_a1_standard.nam", 16);
    if (!fx) return;
    const auto in = testSignal(48000 * 2);
    const auto t0 = std::chrono::steady_clock::now();
    run(*fx, in, 16);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const double load = sec / 2.0;
    std::printf("  %.1f%% of one core\n", 100.0 * load);
    if (load > 0.5) std::printf("  note: that is slow (a loaded machine or a sanitizer build?)\n");  // timing only, never fails
}

int main() {
    testRegistered();
    testPassThroughWhenEmpty();
    testMetadata();
    testSilenceAndBlocks();
    testSwap();
    testBadFiles();
    testNanInput();
    testLongBlocks();
    testAdopt();
    testCpu();
    if (g_fail) {
        std::printf("%d check(s) FAILED\n", g_fail);
        return 1;
    }
    std::printf("all NAM checks passed\n");
    return 0;
}
