// Settings load: values outside the supported range are clamped (here the judging tolerance)
#include <cmath>
#include <cstdio>
#include <string>
#include <unistd.h>

#include "practice/ChordCheck.h"
#include "ui/Settings.h"

using namespace gs;

static int g_fail = 0;
#define CHECK(c, ...)                             \
    do {                                          \
        if (!(c)) {                               \
            std::printf("  [FAIL] " __VA_ARGS__); \
            std::printf("\n");                    \
            ++g_fail;                             \
        }                                         \
    } while (0)

static float loadTolerance(const char* stored) {
    char path[] = "/tmp/gs_settings_testXXXXXX";
    const int fd = mkstemp(path);
    const std::string text = std::string("tolerance=") + stored + "\n";
    if (write(fd, text.data(), text.size()) != (ssize_t)text.size()) std::printf("  write failed\n");
    close(fd);
    Settings s;
    s.load(path);
    unlink(path);
    return s.tolerance;
}

int main() {
    std::printf("== Saved judging tolerance ==\n");
    struct {
        const char* stored;
        float expect;
    } cases[] = {{"0.1", 0.6f}, {"-3", 0.6f}, {"0.6", 0.6f}, {"1.25", 1.25f}, {"1.6", 1.6f}, {"2.5", 1.6f}, {"40", 1.6f}, {"nan", 1.f}};
    for (const auto& c : cases) {
        const float t = loadTolerance(c.stored);
        std::printf("  stored %-5s -> %.2f\n", c.stored, t);
        CHECK(std::fabs(t - c.expect) < 1e-6f, "tolerance %s loaded as %.3f, expected %.2f", c.stored, t, c.expect);
    }
    // The chord thresholds see the same range, whoever passes the value
    CHECK(chordMatchThreshold(5.f) == chordMatchThreshold(1.6f), "chroma threshold not clamped above");
    CHECK(chordMatchThreshold(-1.f) == chordMatchThreshold(0.6f), "chroma threshold not clamped below");
    std::printf(g_fail ? "\n%d check(s) FAILED\n" : "\nAll tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
