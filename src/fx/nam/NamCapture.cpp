// NAM Capture: runs a Neural Amp Modeler capture (.nam) of a real pedal, amp or preamp through
// NeuralAmpModelerCore (MIT, third_party/nam). The card takes its label and colour from the capture's gear type,
// so a captured pedal shows as a pedal and a captured amp as an amp; add the effect twice for a pedal into an amp.
//
// NAM itself is built as its own library (gs_nam, linked whole so its model types register); this file is the only
// part of the app that includes NAM's headers, and is compiled as C++20 for them.
// Threading as for the Cabinet's IR: loadFile() parses and prepares the model on the UI thread, hands it to the audio
// thread through an atomic pointer, and the audio thread hands the old one back to be freed. A model change
// crossfades over one block.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "NAM/dsp.h"
#include "NAM/get_dsp.h"
#include "common/I18n.h"
#include "dsp/Biquad.h"
#include "fx/FxCommon.h"

namespace gs::fx {

using namespace gs::dsp;

namespace {

constexpr float kTargetLoudnessDb = -18.f;  // level-matched captures play at this loudness (as the NAM plugin does)

struct Model {
    std::unique_ptr<nam::DSP> dsp;
    float levelGain = 1.f;  // brings the capture's own loudness to kTargetLoudnessDb
};

// What the .nam file says about itself
struct Info {
    std::string name;      // capture name, or the file name
    std::string gear;      // "Marshall JCM800", may be empty
    std::string gearType;  // "pedal", "amp", "amp_cab", ...
    std::string size;      // "Nano" / "Feather" / "Lite" / "Standard" (WaveNet only, from the weight count)
    double rate = -1;      // trained sample rate, -1 if unknown
    bool arbitraryRate = false;
    bool levelMatched = false;
};

std::string str(const nlohmann::json& j, const char* key) {
    auto it = j.find(key);
    return (it != j.end() && it->is_string()) ? it->get<std::string>() : std::string();
}

// The standard NAM WaveNet sizes differ mainly in channel count; the weight count tells them apart well enough
std::string sizeClass(const std::string& arch, size_t weights) {
    if (arch != "WaveNet" || weights == 0) return {};
    if (weights >= 10000) return "Standard";
    if (weights >= 5000) return "Lite";
    if (weights >= 1800) return "Feather";
    return "Nano";
}

}  // namespace

class NamCapture final : public Effect {
public:
    enum { kInput, kOutput, kTone };
    NamCapture()
        : Effect({pLin("input", "Input", -12.f, 12.f, 0.f, "dB"), pLin("output", "Output", -24.f, 12.f, 0.f, "dB"),
                  pLin("tone", "Tone", -6.f, 6.f, 0.f, "dB")}) {}
    ~NamCapture() override {
        delete pending_.exchange(nullptr);
        for (auto& g : grave_) delete g.exchange(nullptr);
        delete cur_;
        delete staged_;
    }
    const char* typeId() const override { return "namcapture"; }
    const char* displayName() const override {
        if (info_.gearType.empty()) return "NAM Capture";
        if (info_.gearType == "pedal") return "Capture: Pedal";
        if (info_.gearType == "preamp") return "Capture: Preamp";
        if (info_.gearType == "amp_cab") return "Capture: Amp + Cab";
        if (info_.gearType == "amp_pedal" || info_.gearType == "amp_pedal_cab") return "Capture: Rig";
        if (info_.gearType == "studio" || info_.gearType == "outboard") return "Capture: Studio";
        return "Capture: Amp";
    }
    FxCategory category() const override {
        if (info_.gearType == "pedal") return FxCategory::Drive;
        if (info_.gearType == "studio" || info_.gearType == "outboard") return FxCategory::EQ;
        return FxCategory::Amp;
    }

    void prepare(double sampleRate, int maxBlock) override {
        // The audio thread isn't running during prepare
        sr_ = sampleRate;
        maxBlock_ = std::max(1, maxBlock);
        if (Model* p = pending_.exchange(nullptr)) {
            delete cur_;
            cur_ = p;
        }
        if (staged_) {
            delete cur_;
            cur_ = staged_;
            staged_ = nullptr;
        }
        if (cur_) cur_->dsp->Reset(sr_, maxBlock_);
        mono_.assign((size_t)maxBlock_, 0.f);
        out_.assign((size_t)maxBlock_, 0.f);
        fade_.assign((size_t)maxBlock_, 0.f);
        reset();
    }

    void reset() override {
        inGain_.snap(dbToGain(param(kInput)));
        outGain_.snap(dbToGain(param(kOutput)) * (cur_ ? cur_->levelGain : 1.f));
        lastTone_ = 1e9f;
        lo_.z1 = lo_.z2 = hi_.z1 = hi_.z2 = 0;
        updateTone();
    }

    void process(float* L, float* R, int n) override {
        if (sr_ <= 0.0 || n <= 0) return;
        // The buffers (and NAM's own) are sized for maxBlock_; anything longer goes through in pieces
        for (int at = 0; at < n; at += maxBlock_) processChunk(L + at, R + at, std::min(maxBlock_, n - at));
    }

    void processChunk(float* L, float* R, int n) {
        Model* prev = nullptr;
        if (Model* p = pending_.exchange(nullptr, std::memory_order_acq_rel)) {
            prev = cur_;
            cur_ = p;
        }
        if (!cur_) return;  // nothing loaded yet: pass the guitar through
        for (int i = 0; i < n; ++i) {
            const float x = 0.5f * (L[i] + R[i]);
            mono_[(size_t)i] = std::isfinite(x) ? x : 0.f;
        }
        inGain_.begin(dbToGain(param(kInput)), n, (float)sr_);
        for (int i = 0; i < n; ++i) mono_[(size_t)i] *= inGain_.at(i);
        inGain_.end();

        run(*cur_, out_.data(), n);
        if (prev) {  // crossfade from the old capture over this block
            run(*prev, fade_.data(), n);
            const float inc = 1.f / (float)n;
            for (int i = 0; i < n; ++i) {
                const float t = (float)i * inc;
                out_[(size_t)i] = out_[(size_t)i] * t + fade_[(size_t)i] * (1.f - t);
            }
            bury(prev);
        }

        updateTone();
        outGain_.begin(dbToGain(param(kOutput)) * cur_->levelGain, n, (float)sr_);
        for (int i = 0; i < n; ++i) {
            float y = out_[(size_t)i] * outGain_.at(i);
            if (!std::isfinite(y)) {  // never let a bad sample into the Tone filter: it would stay stuck there
                y = 0.f;
                lo_.z1 = lo_.z2 = hi_.z1 = hi_.z2 = 0;
            }
            if (toneOn_) y = hi_.process(lo_.process(y));
            L[i] = R[i] = y;
        }
        outGain_.end();
    }

    bool acceptsFile() const override { return true; }
    FileKind fileKind() const override { return FileKind::Capture; }
    bool loadFile(const std::string& path, std::string& err) override {
        nlohmann::json j;
        try {
            std::ifstream f(path);
            if (!f) {
                err = tr("Could not open the file");
                return false;
            }
            j = nlohmann::json::parse(f);
        } catch (const std::exception&) {
            err = tr("Not a NAM capture (.nam) file");
            return false;
        }
        auto m = std::make_unique<Model>();
        Info info;
        try {
            nam::dspData data;
            m->dsp = nam::get_dsp(j, data);
            if (!m->dsp) throw std::runtime_error("no model");
            const nlohmann::json& md = data.metadata.is_object() ? data.metadata : nlohmann::json::object();
            info.name = str(md, "name");
            info.gearType = str(md, "gear_type");
            const std::string make = str(md, "gear_make"), model = str(md, "gear_model");
            info.gear = make.empty() ? model : (model.empty() ? make : make + " " + model);
            info.size = sizeClass(data.architecture, data.weights.size());
            info.rate = data.expected_sample_rate;
        } catch (const std::exception&) {
            err = tr("This capture uses a format Guitar Studio can't run");
            return false;
        }
        if (info.name.empty()) info.name = std::filesystem::path(path).stem().string();
        info.arbitraryRate = m->dsp->SupportsArbitrarySampleRate();
        if (m->dsp->HasLoudness()) {
            m->levelGain = dbToGain(std::clamp(kTargetLoudnessDb - (float)m->dsp->GetLoudness(), -30.f, 30.f));
            info.levelMatched = true;
        }

        info_ = info;
        path_ = path;
        Model* ready = m.release();
        if (sr_ > 0.0) {
            ready->dsp->Reset(sr_, maxBlock_);  // allocates and prewarms, here on the UI thread
            for (auto& g : grave_) delete g.exchange(nullptr, std::memory_order_acq_rel);
            delete pending_.exchange(ready, std::memory_order_acq_rel);
        } else {
            delete staged_;  // not prepared yet (e.g. loading a preset at start-up): prepare() picks it up
            staged_ = ready;
        }
        return true;
    }
    bool adoptFile(Effect& other) override {
        auto* o = dynamic_cast<NamCapture*>(&other);
        if (!o || o == this || o->path_.empty()) return false;
        Model* m = o->pending_.exchange(nullptr);  // `other` never ran, so its model is still waiting
        if (!m) std::swap(m, o->staged_);
        if (!m) std::swap(m, o->cur_);
        if (!m) return false;
        info_ = o->info_;
        path_ = o->path_;
        if (sr_ > 0.0) {
            if (o->sr_ != sr_ || o->maxBlock_ != maxBlock_) m->dsp->Reset(sr_, maxBlock_);  // the engine restarted meanwhile
            for (auto& g : grave_) delete g.exchange(nullptr, std::memory_order_acq_rel);
            delete pending_.exchange(m, std::memory_order_acq_rel);
        } else {
            delete staged_;
            staged_ = m;
        }
        return true;
    }
    std::string fileLabel() const override {
        if (path_.empty()) return {};
        std::string l = info_.name;
        if (!info_.gear.empty() && info_.gear != info_.name) l += "\n" + info_.gear;
        std::string tags;
        auto add = [&](const std::string& t) { tags += (tags.empty() ? "" : " \xc2\xb7 ") + t; };
        if (!info_.size.empty()) add(tr(info_.size.c_str()));
        if (info_.rate > 0) add(std::to_string((int)std::lround(info_.rate / 1000.0)) + " kHz");
        if (info_.levelMatched) add(tr("level-matched"));
        if (!tags.empty()) l += "\n" + tags;
        return l;
    }
    std::string filePath() const override { return path_; }
    std::string fileWarning() const override {
        if (path_.empty() || info_.rate <= 0 || info_.arbitraryRate || sr_ <= 0) return {};
        if (std::fabs(info_.rate - sr_) < 1.0) return {};
        char b[200];
        std::snprintf(b, sizeof b, tr("This capture was made at %d kHz but the sound card runs at %.1f kHz, so it won't sound quite right."),
                      (int)std::lround(info_.rate / 1000.0), sr_ / 1000.0);
        return b;
    }
    bool includesCabinet() const override { return info_.gearType.find("cab") != std::string::npos; }

private:
    void run(Model& m, float* out, int n) {
        float* in[1] = {mono_.data()};
        float* o[1] = {out};
        m.dsp->process(in, o, n);
    }

    void updateTone() {
        const float t = param(kTone);
        if (t == lastTone_) return;
        lastTone_ = t;
        toneOn_ = std::fabs(t) > 0.01f;
        // A gentle tilt around 800 Hz: + brightens, - darkens
        lo_.c = rbj::lowShelf(sr_, 300.0, -t * 0.5);
        hi_.c = rbj::highShelf(sr_, 2500.0, t);
    }

    void bury(Model* old) {
        for (auto& g : grave_) {
            Model* expected = nullptr;
            if (g.compare_exchange_strong(expected, old, std::memory_order_acq_rel)) return;
        }
        // Graveyard full (very rare): better to leak than to free memory on the real-time thread
    }

    double sr_ = 0.0;
    int maxBlock_ = 0;
    Model* cur_ = nullptr;                   // audio thread (prepare also changes it, while audio is stopped)
    Model* staged_ = nullptr;                // loaded before prepare()
    std::atomic<Model*> pending_{nullptr};   // UI -> audio
    std::atomic<Model*> grave_[8] = {};      // audio -> UI (freed on the next load or at destruction)
    std::vector<float> mono_, out_, fade_;
    BlockRamp inGain_, outGain_;
    Biquad lo_, hi_;
    float lastTone_ = 1e9f;
    bool toneOn_ = false;
    Info info_;
    std::string path_;
};

std::unique_ptr<Effect> makeNamCapture() { return std::make_unique<NamCapture>(); }

}  // namespace gs::fx
