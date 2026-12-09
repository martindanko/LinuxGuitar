#pragma once
// User settings (~/.config/guitarstudio/settings.ini) plus common path/file helpers.
#include <string>
#include <vector>

namespace gs {

struct Settings {
    // Audio device
    std::string device = "hw:PCH,0";
    int rate = 48000;
    int period = 16;
    float safetyMs = 1.0f;
    bool reserveDevice = true;
    bool systemAudio = true;     // system audio passthrough
    float systemAudioDb = -6.f;
    // Input
    std::string inputSource = "auto";  // "auto" or a mixer input source name (Rear Mic / Front Mic / Line)
    int boost = 2;                      // hardware boost step (Realtek: 0/10/20/30 dB)
    float captureDb = 10.f;             // capture gain (dB)
    bool applyHwGain = true;            // let this app manage the hardware gain
    int inputChannel = 0;               // 0 auto, 1 left, 2 right, 3 mix
    float inputGainDb = 0.f;            // digital gain
    // Output
    int outputTarget = 0;  // 0 speakers (rear green line out), 1 front headphones, 2 both
    std::string outputDevice;  // PulseAudio sink to play through (e.g. Bluetooth headphones); empty = the sound card
    float masterDb = -6.f;
    float guitarDb = 0.f;
    // Practice
    float speed = 1.f;
    bool waitMode = false;
    bool noteNames = true;  // note names (C, F#...) on the tiles beside the fret number
    bool metronome = true;
    float metronomeVol = 0.45f;
    bool reference = true;
    float referenceVol = 0.45f;
    bool countIn = true;
    int countInBeats = 2;               // count-in clicks before a song starts
    int endBeats = 2;                   // beats after the last note before the run ends
    float tolerance = 1.f;
    static constexpr float kToleranceMin = 0.6f, kToleranceMax = 1.6f;  // the judging tolerance slider's range
    float latencyOffsetMs = 0.f;
    float latencyPrevMs = 0.f;          // value before the last "line up timing" save, to revert to
    bool autoStart = true;
    float zoom = 1.f;
    float freeBpm = 80.f;
    int beatsPerBar = 4;
    bool lane3d = false;                // Practice highway: 3D lane instead of the flat view
    bool fbShowSame = true;             // Fretboard tab: light up every note with the same name
    bool fbAllNames = false;
    bool showSummary = true;
    int chordA = 5, chordB = 0;         // Chords tab: the pair to switch between (chordLibrary() indices)
    bool chordRandom = false, chordBarre = false, chordSong = false;  // Chords tab: random next chord, barre chords included
    int leadHelp = 0;                   // Fretboard view help: 0 full, 1 roots only, 2 none (play from memory), 3 auto (fades as you play cleanly)
    bool leadRoles = false, leadPath = false, leadTrail = false;  // Fretboard view: colour notes by role (root, chord, scale); join the next notes as a path; pitch-trail feedback
    bool leadFingers = false;           // Fretboard view: finger numbers in the dots
    int leadScale = 0;                  // Roles: 0 the key's pentatonic, else ScaleType + 1
    // Drills (Practice page, "Drills..."): key, scale, box, pattern, tempo; call and response rounds
    int scMode = 0;                     // Scales tab: 0 explore, 1 run, 2 call and response
    bool scNames = true;                // Scales tab: note names beside the dots
    bool scWait = true;                 // Scales tab: Run and your answers wait until you play the right note
    bool tabView = false;  // Fretboard view and Scales Run: a page of tab instead of the neck (T)
    int scSys = 1, scFrom = 5, scWidth = 4;  // Scales tab shape: 0 full, 1 CAGED, 2 3-NPS, 3 range
    int drillTonic = 9, drillScale = 0, drillBox = 0, drillPattern = 0, drillBpm = 70, crRounds = 8, crBpm = 70;
    bool laneBoard = false;             // Practice highway: the fretboard view (overrides lane3d)
    // Phrase trainer
    int phraseStart = 50, phraseTarget = 100, phraseStep = 10, phraseGoal = 90, phraseClean = 1;
    // Tuner
    float a4 = 440.f;
    bool tunerMute = true;
    int tuning = 0;  // 0 standard, 1 half step down, 2 drop D
    // Strum
    int strumPattern = 2;
    int strumTempo[4] = {72, 72, 72, 72};  // per pattern
    int strumBest[4] = {0, 0, 0, 0};       // best tempo with a clean run, 0 = none yet
    bool strumMute = true;                 // mute the guitar (for interfaces with direct monitoring)
    // Interface
    static constexpr float kDefaultUiScale = 1.5f;
    int language = 0;                   // 0 English, 1 Chinese
    float uiScale = kDefaultUiScale;    // 150% by default
    int winW = 0, winH = 0;             // 0 = size from the screen
    bool winMax = false;
    int tab = 1;
    std::string lastSong;
    std::string lastPreset;
    bool showLibrary = true;

    bool load(const std::string& path);
    bool save(const std::string& path) const;
};

std::string homeDir();
std::string configDir();      // ~/.config/guitarstudio
std::string dataDir();        // ~/.local/share/guitarstudio
std::string userSongDir();    // ~/.local/share/guitarstudio/songs
std::string builtinSongDir(); // built-in lessons: <prefix>/share/guitarstudio/lessons once installed, else assets/songs
std::string userPresetDir();  // ~/.config/guitarstudio/presets
bool ensureDir(const std::string& path);
bool fileExists(const std::string& path);
std::string readFile(const std::string& path, bool* ok = nullptr);
bool writeFile(const std::string& path, const std::string& data);
std::vector<std::string> listDir(const std::string& dir);  // full paths, sorted by file name
std::string baseName(const std::string& path);
std::string extLower(const std::string& path);              // ".gtab"
std::string sanitizeFileName(const std::string& s);

}  // namespace gs
