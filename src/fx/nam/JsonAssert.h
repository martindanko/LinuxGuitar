// Force-included into the NAM sources (see CMakeLists.txt): a .nam file with missing or wrong-typed fields makes
// nlohmann::json fail an assertion, which would abort the whole app. Throwing instead lets NamCapture::loadFile
// report "can't run this capture" and carry on.
// (In the few noexcept spots inside nlohmann a failed check still terminates, as before; those are internal
// invariants, not fields read from the file.)
#pragma once
#include <stdexcept>
#define JSON_ASSERT(x) \
    do { \
        if (!(x)) throw std::runtime_error("malformed NAM file"); \
    } while (0)
