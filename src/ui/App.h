#pragma once
// Application: wires up the audio engine, analysis, practice and song library, and draws the whole UI.
#include <future>
#include <imgui.h>

#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "analysis/Analyzer.h"
#include "audio/Engine.h"
#include "practice/ChordCheck.h"
#include "practice/PhraseTrainer.h"
#include "practice/Practice.h"
#include "song/Song.h"
#include "ui/FileDialog.h"
#include "ui/Library.h"
#include "ui/Settings.h"
#include "ui/TabStrip.h"

namespace gs {

struct AppOptions {
    bool simulate = false;  // no-sound-card mode
    bool demo = false;      // demo: a simulated player plays the current song (no-sound-card mode only)
    std::string song;       // song to import and open at startup
    std::string device;     // overrides the sound card from the settings
    std::string preset;     // preset name to load at startup
    int tab = -1;
    bool autoplay = false;
    int phrase = 0;         // > 0: start the phrase trainer on this phrase (1-based) after opening
    bool stage = false;     // start with the practice view filling the window
    float dpiScale = 1.f;  // UI scale suggested by the screen DPI
};

enum class Tab { Rack = 0, Practice, Tuner, Looper, Settings, Strum, Fretboard, Chords, Scales, Count };

// Registers the Chinese catalog for UI strings (ui/I18nZh.cpp)
void registerUiTranslations();

namespace scene {
class GuitarScene;
}

class App {
public:
    explicit App(const AppOptions& opt);
    ~App();
    bool init();
    void frame();  // called every frame after ImGui::NewFrame()
    void onDropFile(const std::string& path);
    void shutdown();
    bool quitRequested() const { return quit_; }
    bool takeScaleChange() {
        bool c = scaleDirty_;
        scaleDirty_ = false;
        return c;
    }
    float uiScale() const { return settings_.uiScale; }
    // Whether the window should be fullscreen (F11, or the view's fullscreen button); main() applies it
    bool wantsFullscreen() const { return windowFull_; }
    void setFullscreen(bool on) { windowFull_ = on; }
    void setUiScale(float scale);
    void setLanguage(int lang);  // 0 English, 1 Chinese
    // main() reports the window state before exiting so it can be restored next time
    void setWindowState(int w, int h, bool maximized) {
        settings_.winW = w;
        settings_.winH = h;
        settings_.winMax = maximized;
    }

private:
    // ---- UI ----
    void drawTopBar(float h);
    void drawNav(float w);
    void drawRack();
    void drawFxCard(int idx, float cardW, float cardH);
    float fxCardHeight(int idx, float cardW) const;
    std::string fxFileText(int idx) const;
    void drawAddFxPopup();
    void drawPractice();
    void drawLibrary(float w);
    void drawSongHeader();
    void drawTransport();
    void drawMetronomeOptions(float width);  // metronome volume, count-in and ending beats (practice popup + Settings)
    void drawTimeline(float h);
    void drawHighway(ImVec2 size);
    void drawHighway3D(ImVec2 size);  // Lane3DView.cpp
    bool drawNeck3D(ImVec2 size);  // Neck3DView.cpp: the OpenGL guitar scene; false if it cannot run (draw the simple view)
    void drawLaneHud(ImDrawList* dl, ImVec2 p, ImVec2 q);  // section, streak, count-in, banner over a 3D view
    void spawnSparks(ImVec2 at, ImU32 col, int count, int seed);
    void drawSparks(ImDrawList* dl, float dt);
    void drawLaneBanner(ImDrawList* dl, ImVec2 p, ImVec2 q);
    void drawPhraseTrainerMenu();
    void drawTrainerPanel(ImVec2 size);
    void drawPitchRoll(ImVec2 size);
    void drawInfoPanel(ImVec2 size);
    void drawSummaryPopup();
    void drawTuner();
    void drawLooper();
    void drawSettings();
    void drawStrum();
    void drawStrumTimeline(ImVec2 size, double heard);
    void drawStrumResults();
    void drawStrumLineUp(double heard);
    void drawToasts();
    void drawWelcome();

    // ---- logic ----
    void startAudio();
    void restartAudio();
    void applyInputSettings(bool force);
    void applyOutputSettings(bool force);
    static void setPulsePort(const std::string& port);
    void pollDevices();
    bool openSong(const std::string& path, bool autoStart, int track = -1);
    void importSong(const std::string& path);
    void pasteSong();
    void scanPresets();
    bool loadPresetNamed(const std::string& name);
    void saveCurrentPreset(const std::string& name);
    void handleShortcuts();
    void toast(const std::string& msg, bool error = false);
    void syncPractice();
    void refreshPhrases();  // rebuilds the phrase list when the timeline changes
    void startTrainer(int phrase);
    void stopTrainer();
    void stepTrainer();     // every frame: score finished loops and change the speed
    void laneBanner(const std::string& text, ImU32 col);
    std::string phraseLabel(int i) const;
    void autoGainStep();
    void beginStrum(bool lineUp);
    void stopStrum();
    void stepStrum();     // every frame: collect strums, score, finish
    void strumKeys();
    void setLineUp(float ms);  // saves the timing correction, keeping the old value to revert to
    bool strumActive() const { return strumId_ != 0; }
    double strumHeard();  // seconds since the run's first click, as the player hears it (negative before it)
    float songBpm() const;
    int nextEventIndex() const;
    // Song position the player hears right now: the transport runs ahead of the speakers/headphones by the output
    // latency (a few ms on the sound card, ~0.2 s over Bluetooth). Updated once per frame.
    void updateHeardPosition();
    std::string outputLabel(const std::string& sink) const;  // "Sound card" / the device's description

    AppOptions opt_;
    Settings settings_;
    Analyzer analyzer_;
    Practice practice_{analyzer_};
    Engine engine_;
    Library library_;
    FileDialog fileDlg_;

    bool quit_ = false, scaleDirty_ = false, inited_ = false;
    Tab tab_ = Tab::Practice;

    // Presets
    struct PresetItem {
        PresetData data;
        bool builtin;
        std::string path;
    };
    std::vector<PresetItem> presets_;
    std::string curPreset_;
    char presetName_[128] = {0};
    bool addFxOpen_ = false;
    int dragFx_ = -1;  // the effect card being dragged to a new place in the chain (-1: none)
    int addFxInsertAt_ = -1;
    bool deviceLostShown_ = false;  // the "sound card disconnected" message has been shown
    int irTargetSlot_ = -1;  // id of the effect waiting for the IR file dialog
    // NAM captures loading on worker threads (see loadCaptureAsync)
    struct CaptureLoad {
        struct Result {
            std::unique_ptr<Effect> fx;
            std::string err;
        };
        uint64_t slotId = 0;
        std::string path;
        std::future<Result> result;
    };
    std::vector<CaptureLoad> captureLoads_;
    void loadCaptureAsync(uint64_t slotId, const std::string& path);
    void pollCaptureLoads();

    // Practice
    std::shared_ptr<Song> song_;
    std::string songPath_;
    std::vector<TrackInfo> tracks_;
    int track_ = -1;
    // Export (Guitar Pro 5 / tab / MIDI) of the open song's guitar tracks
    int exportFormat_ = 0;           // 0 = Guitar Pro 5, 1 = tab text, 2 = MIDI
    std::vector<char> exportSel_;    // per entry of tracks_: include it
    void drawExportPopup();
    void exportSong(std::string path);
    double autoPlayAt_ = -1;
    std::vector<EventResult> results_;
    PracticeStats stats_;
    std::vector<PitchPoint> pitchHist_;
    bool showSummary_ = false;
    PassSummary lastSummary_;
    float libFilterLevel_ = 0;
    char libFilter_[64] = {0};
    bool loopSetMode_ = false;
    double loopDragStart_ = -1;

    // Phrases and the phrase trainer
    std::vector<phrase::Phrase> phrases_;
    const SongTimeline* phrasesTl_ = nullptr;
    const Song* phrasesSong_ = nullptr;
    std::vector<int> phraseBest_;     // best per phrase (saved)
    std::vector<int> lastPhraseAcc_;  // per phrase, the pass in the summary popup
    bool trainerOn_ = false;
    float boardDim_[6] = {};   // fretboard view: the strings' dimming, eased
    float stringDim_[6] = {};  // 3D view: the strings' dimming, eased (Neck3DView.cpp)
    float stageSpeed_ = -1.f;      // full view: the speed last shown
    double speedChangedAt_ = -10;  // full view: when the wheel last changed the speed (it lights up)
    bool stage_ = false;       // the practice view fills the window (PracticeView.cpp: drawStage)
    bool windowFull_ = false;  // the window itself is fullscreen
    void drawStage();
    void drawNextCard(ImVec2 p, ImVec2 q);
    void drawFretboardView(ImVec2 size);
    const SongTimeline* keyOf_ = nullptr;  // the timeline the key below was found for
    int keyTonic_ = 9;                     // pitch class of the song's key (A)
    bool keyMinor_ = true;
    int helpLevel_ = 0;          // the Fretboard view's help right now: 0 full, 1 roots only, 2 none
    double holdSince_ = -1;      // when wait mode started waiting for the next note (-1: not waiting)
    // Fretboard tab (FretboardTab.cpp): what you play, shown on the fretboard
    void drawFretboardTab();
    void listenFretboard();
    void fretboardKeys();
    // ScalesTab.cpp: pick a scale and practise it (Explore, Run, Call and response)
    void drawScalesTab();
    void scalesKeys();
    void startScaleSession(int mode);  // 1 run, 2 call and response: a generated drill on the practice engine
    void stopScaleSession();           // back to the song that was open
    void stepScaleSession();           // every frame: Run's tempo after each loop, leaving the tab
    void onScaleSessionFinished();
    void loadScaleProgress();
    void saveScaleProgress() const;
    // Tab view: the song's tab, built once per timeline (and Roles setting)
    std::vector<ui::TabColumn> tabCols_;
    std::vector<int> tabColOfEvent_;          // event -> its column (or the next one)
    std::vector<std::string> tabBarNames_;    // a chord name where the chord changes
    const SongTimeline* tabColsOf_ = nullptr;
    bool tabColsRoles_ = false;
    ui::TabPage tabPagePractice_, tabPageScales_;
    void drawTabView(ImVec2 size);
    std::string scaleKey(int box) const;  // progress key of a box of the chosen key and scale
    bool scOn_ = false;                   // a Run or Call and response is on the practice engine
    int scSession_ = 0;                   // which: 1 run, 2 call and response
    double scTempo_ = 70;                 // Run: the tempo now
    int scLastPass_ = 0;
    std::string scMsg_;                   // the last thing worth saying ("Clean run! 74 -> 78 BPM")
    ImU32 scMsgCol_ = 0;
    std::vector<bool> scFound_;           // Explore: box notes found
    size_t scHeardSeen_ = 0;              // Explore: heard_ entries already looked at
    int scStage_ = 0;                     // Explore: 0 every dot, 1 roots only, 2 none (from memory)
    std::string scWhat_;                  // key, scale and box the state above belongs to
    int scWrongMidi_ = -1;                // Explore: the last note outside the scale
    double scWrongAt_ = -10;
    std::map<std::string, std::pair<int, long long>> scProg_;  // box -> (best Run tempo, last practised, unix time)
    // Chords tab (ChordsTab.cpp): a chord-change drill, each strum checked string by string
    void drawChordsTab();
    void chordsKeys();
    void chordsSetNow(int now, int next);
    ChordChecker chordCheck_;
    int chordNow_ = -1, chordNext_ = -1, chordTarget_ = 0, chordTuning_ = -1;
    uint64_t chordSeen_ = 0;
    ChordVerdict chordShown_;
    double chordShownAt_ = -1e9, chordPassedAt_ = -1e9, chordQuietAt_ = -1e9;
    std::string chordPassed_;
    std::deque<double> chordChanges_;
    int chordTotal_ = 0, chordStreak_ = 0;
    // "From song": the loaded song's chord shapes and its changes in order
    const ChordShape& chordShape(int i) const;
    void chordsFromSong();
    const void* songChordsFor_ = nullptr;
    int songChordsTuning_ = -1;
    std::vector<ChordShape> songChords_;      // for drawing; the targets are songChordData_'s pitches
    std::deque<std::string> songChordNames_;  // ChordShape::name points into these
    SongChords songChordData_;
    int chordNowMidi_[6] = {-1, -1, -1, -1, -1, -1};  // the target pitches of the chord to play now
    std::vector<int> songSeq_;                // songChords_ indices, one per change
    int songPos_ = 0;
    struct HeardNote {
        int midi, string, fret;
        double at;
        float pitch;  // the detected pitch (fractional MIDI)
    };
    std::vector<HeardNote> heard_;
    int heardLast_ = -1, heardCand_ = -1, heardCandFrames_ = 0;
    double heardQuietSince_ = 0;
    float heardHand_ = 3.f, heardMinDb_ = 0.f;
    bool heardPaused_ = false;  // FretboardView.cpp: where to play next, on a big front-on fretboard  // full view: the floating "next note / chord" card
    int cardEv_ = -1;        // the event the card shows
    double cardAt_ = -10;    // when it changed (for the slide-in)
    int cardFlash_ = 0;      // how the one before went: 1 hit, -1 missed
    void drawPracticeView(ImVec2 size);  // the 3D (or 2D) note view with its fullscreen button
    int phrasePick_ = 0;              // phrase selected in the trainer menu
    phrase::Trainer trainer_;
    int trainerLastPass_ = 0;         // passes up to this number are already scored
    float trainerPrevSpeed_ = 1.f;    // speed to restore when the trainer stops
    std::string bannerText_;
    ImU32 bannerCol_ = 0;
    double bannerAt_ = -10;
    // 3D lane
    struct Spark {
        ImVec2 pos, vel;
        float life;
        ImU32 col;
    };
    std::vector<Spark> sparks_;
    std::vector<Judge> laneJudged_;   // per event, the judgment already shown (sparks fire on a change)
    const SongTimeline* laneTl_ = nullptr;
    float laneFocus_ = 0;             // 3D camera: point along the neck it centres on (mm from the nut, smoothed)
    float laneSpan_ = 230;            // 3D camera: length of neck it frames (mm, smoothed)
    // OpenGL guitar scene (the 3D view)
    std::unique_ptr<scene::GuitarScene> neckScene_;
    std::string neckError_;
    bool neckCamOpen_ = false;
    bool neckFollow_ = true;          // the camera follows the frets coming up
    float glFocus_ = 9.f, glSpan_ = 21.f;  // what it frames along the neck (cm, smoothed)
    const SongTimeline* glTl_ = nullptr;   // song the framing was set for

    // Strum trainer
    enum class StrumView { Timeline, Results, LineUp };
    StrumView strumView_ = StrumView::Timeline;
    strum::Run strumRun_;
    strum::Summary strumResult_;
    strum::OnsetFilter strumFilter_;
    SpscRing<uint64_t> strumOnsets_{1024};  // analysis thread -> UI (engine frames)
    uint32_t strumId_ = 0;                  // click track run, 0 = not running
    bool strumLineUp_ = false;              // the run is a "line up timing" measurement
    std::vector<double> lineUpStrums_;
    int lineUpState_ = 0;                   // 0 ready, 1 measured, 2 too few strums
    float lineUpMs_ = 0;

    // Meters
    float inPeakHold_ = -120, outPeakHold_ = -120;

    // Sound card input
    std::vector<std::string> inputSources_;
    std::vector<bool> jackState_;
    std::string activeSource_;
    double lastPoll_ = 0;
    bool hpPlugged_ = false, outputInit_ = false;
    int lastOutputTarget_ = -1;
    double signalSeenAt_ = -100;
    int lastXruns_ = 0;
    double xrunWarnUntil_ = 0;

    // Auto-gain wizard
    int agState_ = 0;  // 0 off, 1 measuring, 2 done
    bool agOk_ = false;
    double agStart_ = 0;
    float agPeak_ = -120;
    std::string agMsg_;

    // Toasts
    struct Toast {
        std::string msg;
        bool error;
        double until;
    };
    std::deque<Toast> toasts_;
    std::string sysAudioMsg_;
    std::vector<PulseSink> sinks_;  // PulseAudio playback devices (refreshed while Settings is open)
    double sinksTime_ = -10;
    std::deque<std::pair<uint64_t, double>> posHist_;  // (engine frame, transport position) once per frame
    const SongTimeline* posHistTl_ = nullptr;
    double heardPos_ = 0;
    bool welcomeShown_ = false;
    bool limiterUi_ = true;
};

}  // namespace gs
