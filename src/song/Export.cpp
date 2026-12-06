// Song export: Guitar Pro 5 (.gp5), ASCII tab (.txt) and Standard MIDI File (.mid).
//
// All three take one or more tracks of the same piece (ExportTrack), as loaded from one file: the first track's
// tempo, time signatures, bars and sections are used for the whole export. Repeats were already expanded on import,
// so the export is the piece as played.
//
// Guitar Pro 5 follows the same public format analyses as the reader in GuitarPro.cpp (PyGuitarPro / TuxGuitar /
// alphaTab), written as version 5.00. Rhythm is quantized to 1/48 of a beat and written with plain, dotted and
// triplet durations; anything else is split into tied notes.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include "song/SongInternal.h"

namespace gs {

using namespace detail;

namespace {

constexpr int kQ = 48;  // grid steps per beat (quarter note)

int toGrid(double beats) { return (int)std::lround(beats * kQ); }

// ---------------------------------------------------------------- the shared, quantized timeline

struct QNote {
    int string = 0;  // 0..5, 0 = highest string
    int fret = 0;
    uint32_t flags = 0;
};

// A stretch of a track: notes sounding from start to end (grid steps), or a rest when notes is empty
struct QSlot {
    int start = 0, end = 0;
    std::vector<QNote> notes;
    std::string chord, lyric;
};

// One track as back-to-back slots covering [0, length): overlapping events are cut where the next one starts,
// events that land on the same grid step are merged, gaps become rests
std::vector<QSlot> slotsOf(const Song& song, int length) {
    std::vector<QSlot> ev;
    for (const SongEvent& e : song.events) {
        QSlot s;
        s.start = std::max(0, toGrid(e.beat));
        s.end = std::max(s.start + 1, toGrid(e.beat + e.durBeats));
        s.chord = e.chordName;
        s.lyric = e.lyric;
        for (const SongNote& n : e.notes) {
            if (n.string < 0 || n.string > 5) continue;
            QNote q;
            q.string = n.string;
            q.fret = std::clamp(n.fret, 0, 30);
            q.flags = n.flags;
            s.notes.push_back(q);
        }
        if (s.notes.empty()) continue;
        if (!ev.empty() && ev.back().start == s.start) {  // same grid step: one chord
            for (const QNote& q : s.notes) {
                bool dup = false;
                for (const QNote& o : ev.back().notes) dup = dup || o.string == q.string;
                if (!dup) ev.back().notes.push_back(q);
            }
            ev.back().end = std::max(ev.back().end, s.end);
            continue;
        }
        ev.push_back(std::move(s));
    }
    std::vector<QSlot> out;
    int cur = 0;
    for (size_t i = 0; i < ev.size() && cur < length; ++i) {
        QSlot s = ev[i];
        if (s.start < cur) s.start = cur;
        if (i + 1 < ev.size()) s.end = std::min(s.end, ev[i + 1].start);
        s.end = std::min(s.end, length);
        if (s.end <= s.start) continue;
        if (s.start > cur) out.push_back({cur, s.start, {}, {}, {}});
        cur = s.end;
        out.push_back(std::move(s));
    }
    if (cur < length) out.push_back({cur, length, {}, {}, {}});
    return out;
}

// Note durations Guitar Pro can write: length in grid steps, GP duration value (-2 whole .. 4 sixty-fourth),
// dotted, triplet
struct Dur {
    int len;
    int8_t value;
    bool dotted, triplet;
};
const Dur kDurs[] = {
    {192, -2, false, false}, {144, -1, true, false}, {96, -1, false, false}, {72, 0, true, false}, {64, -1, false, true},
    {48, 0, false, false},   {36, 1, true, false},   {32, 0, false, true},   {24, 1, false, false}, {18, 2, true, false},
    {16, 1, false, true},    {12, 2, false, false},  {9, 3, true, false},    {8, 2, false, true},   {6, 3, false, false},
    {4, 3, false, true},     {3, 4, false, false},   {2, 4, false, true},
};

// Splits len grid steps into writable durations (fewest pieces; a leftover step joins the last piece's rounding)
std::vector<Dur> splitDur(int len) {
    std::vector<Dur> out;
    while (len > 0) {
        const Dur* pick = nullptr;
        for (const Dur& d : kDurs)
            if (d.len <= len) {
                // prefer a duration whose remainder can still be written exactly
                const int rest = len - d.len;
                bool ok = rest == 0;
                for (const Dur& e : kDurs) ok = ok || (rest % e.len == 0);
                if (ok) {
                    pick = &d;
                    break;
                }
            }
        if (!pick) {  // 1 step (1/48 beat) left: too short to write; give up the remainder
            if (out.empty()) out.push_back(kDurs[sizeof kDurs / sizeof kDurs[0] - 1]);
            break;
        }
        out.push_back(*pick);
        len -= pick->len;
    }
    return out;
}

// Bars of the export: [start, end) in grid steps, with the time signature
struct QBar {
    int start, end, num, den;
    std::string marker;
};

std::vector<QBar> barsOf(const Song& s) {
    std::vector<QBar> bars;
    for (size_t i = 0; i < s.bars.size(); ++i) {
        const double b0 = s.bars[i].beat, b1 = i + 1 < s.bars.size() ? s.bars[i + 1].beat : s.lengthBeats;
        if (b1 <= b0) continue;
        const TimeSig& ts = s.timeSigAt(b0);
        QBar q{toGrid(b0), toGrid(b1), ts.num, ts.den, {}};
        for (const Section& sec : s.sections)
            if (toGrid(sec.beat) >= q.start && toGrid(sec.beat) < q.end && q.marker.empty()) q.marker = loc(sec.name);
        bars.push_back(q);
    }
    if (bars.empty()) bars.push_back({0, 4 * kQ, 4, 4, {}});
    return bars;
}

std::string plainText(const std::string& s) { return trim(loc(s)); }

// ---------------------------------------------------------------- Guitar Pro 5 writer

class ByteWriter {
public:
    std::string out;
    void u8(int v) { out.push_back((char)(uint8_t)v); }
    void s8(int v) { out.push_back((char)(int8_t)v); }
    void s16(int v) {
        u8(v & 0xff);
        u8((v >> 8) & 0xff);
    }
    void s32(int32_t v) {
        for (int i = 0; i < 4; ++i) u8((int)(((uint32_t)v >> (8 * i)) & 0xff));
    }
    void zeros(size_t n) { out.append(n, '\0'); }
    // GP strings are cp1252; characters outside it become '?'
    static std::string cp1252(const std::string& u) {
        std::string o;
        for (size_t i = 0; i < u.size();) {
            const unsigned char c = (unsigned char)u[i];
            if (c < 0x80) {
                o += (char)c;
                ++i;
            } else if ((c & 0xE0) == 0xC0 && i + 1 < u.size()) {
                const int cp = ((c & 0x1F) << 6) | ((unsigned char)u[i + 1] & 0x3F);
                o += cp < 0x100 ? (char)cp : '?';
                i += 2;
            } else {
                o += '?';
                i += (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
            }
        }
        return o;
    }
    // byte length + exactly `size` bytes
    void byteSizeString(const std::string& s0, int size) {
        std::string s = cp1252(s0).substr(0, (size_t)size);
        u8((int)s.size());
        out += s;
        zeros((size_t)size - s.size());
    }
    // int (length + 1) + byte length + bytes
    void intByteSizeString(const std::string& s0) {
        std::string s = cp1252(s0).substr(0, 255);
        s32((int32_t)s.size() + 1);
        u8((int)s.size());
        out += s;
    }
};

}  // namespace

std::string writeGp5(const std::vector<ExportTrack>& tracks) {
    ByteWriter w;
    if (tracks.empty()) return {};
    const Song& ref = tracks[0].song;
    const std::vector<QBar> bars = barsOf(ref);
    const int length = bars.back().end;

    w.byteSizeString("FICHIER GUITAR PRO v5.00", 30);
    // song info: title, subtitle, artist, album, words, music, copyright, tab, instructions
    w.intByteSizeString(plainText(ref.title));
    w.intByteSizeString("");
    w.intByteSizeString(plainText(ref.artist));
    w.intByteSizeString(plainText(ref.album));
    w.intByteSizeString("");
    w.intByteSizeString("");
    w.intByteSizeString("");
    w.intByteSizeString("Guitar Studio");
    w.intByteSizeString("");
    w.s32(0);  // notices
    // lyrics: track, then 5 lines of (starting bar, text)
    w.s32(0);
    for (int i = 0; i < 5; ++i) {
        w.s32(1);
        w.s32(0);
    }
    // page setup: width, height, 4 margins (mm), score size %, header/footer flags, then 10 header/footer strings
    for (int v : {210, 297, 10, 10, 15, 10, 100}) w.s32(v);
    w.s16(0x01FF);
    for (const char* t : {"%TITLE%", "%SUBTITLE%", "%ARTIST%", "%ALBUM%", "Words by %WORDS%", "Music by %MUSIC%",
                          "Words & Music by %WORDSMUSIC%", "Copyright %COPYRIGHT%", "All Rights Reserved - International Copyright Secured",
                          "Page %N%/%P%"})
        w.intByteSizeString(t);
    w.intByteSizeString("Moderate");
    w.s32((int32_t)std::lround(std::clamp(ref.tempo.empty() ? 120.0 : ref.tempo[0].bpm, 30.0, 300.0)));
    w.s32(0);  // key
    w.s8(0);   // octave
    // 64 MIDI channels: program, volume, balance, chorus, reverb, phaser, tremolo, 2 blank
    for (int ch = 0; ch < 64; ++ch) {
        const int t = ch / 2;  // two channels per track (main + effects), as Guitar Pro lays them out
        w.s32(t < (int)tracks.size() ? tracks[(size_t)t].program : 25);
        for (int v : {13, 8, 0, 0, 0, 0}) w.s8(v);
        w.zeros(2);
    }
    for (int i = 0; i < 19; ++i) w.s16(-1);  // directions (coda, segno, ...): none
    w.s32(0);                                 // master reverb
    w.s32((int32_t)bars.size());
    w.s32((int32_t)tracks.size());

    // bar headers
    for (size_t i = 0; i < bars.size(); ++i) {
        const QBar& b = bars[i];
        if (i > 0) w.u8(0);
        int f = 0;
        const bool sigChange = i == 0 || b.num != bars[i - 1].num || b.den != bars[i - 1].den;
        if (sigChange) f |= 0x01 | 0x02;
        if (!b.marker.empty()) f |= 0x20;
        w.u8(f);
        if (f & 0x01) w.s8(b.num);
        if (f & 0x02) w.s8(b.den);
        if (f & 0x20) {
            w.intByteSizeString(b.marker);
            for (int c : {255, 0, 0, 0}) w.u8(c);  // colour
        }
        if (f & 0x03) {  // beam grouping: eighths per beat group
            const int g = b.den >= 8 ? 3 : 2;
            for (int k = 0; k < 4; ++k) w.u8(g);
        }
        w.u8(0);  // no alternate ending: placeholder
        w.u8(0);  // triplet feel: none
    }

    // tracks
    for (size_t t = 0; t < tracks.size(); ++t) {
        const ExportTrack& tr0 = tracks[t];
        w.u8(0);  // placeholder (every track in 5.00)
        w.u8(0);  // flags: not drums
        w.byteSizeString(tr0.name.empty() ? "Guitar" : tr0.name, 40);
        w.s32(6);
        for (int s = 0; s < 7; ++s) w.s32(s < 6 ? tr0.song.tuning[s] : 0);
        w.s32(1);                    // port
        w.s32((int32_t)(t * 2 + 1)); // channel (1-based)
        w.s32((int32_t)(t * 2 + 2)); // effects channel
        w.s32(24);                   // frets
        w.s32(tr0.song.capo);
        for (int c : {200, 60, 60, 0}) w.u8(c);  // colour
        w.s16(0x0003);  // show tablature + standard notation
        w.u8(0);        // auto accentuation
        w.u8(0);        // MIDI bank
        w.u8(0);        // RSE humanize
        w.s32(0);
        w.s32(0);
        w.s32(100);
        w.zeros(12);
        w.s32(-1);  // RSE instrument
        w.s32(-1);
        w.s32(-1);  // sound bank
        w.s16(-1);  // effect number
        w.u8(0);
    }
    w.zeros(2);

    // bar contents: per bar, per track, two voices (the second empty), then a line-break byte
    std::vector<std::vector<QSlot>> slots;
    for (const ExportTrack& t : tracks) slots.push_back(slotsOf(t.song, length));
    std::vector<size_t> at(tracks.size(), 0);
    for (const QBar& bar : bars) {
        for (size_t t = 0; t < tracks.size(); ++t) {
            const std::vector<QSlot>& sl = slots[t];
            // the pieces of slots that fall into this bar
            struct Piece {
                const QSlot* slot;
                int start, end;
            };
            std::vector<Piece> pieces;
            size_t k = at[t];
            while (k < sl.size() && sl[k].end <= bar.start) ++k;
            at[t] = k;
            for (size_t j = k; j < sl.size() && sl[j].start < bar.end; ++j)
                pieces.push_back({&sl[j], std::max(sl[j].start, bar.start), std::min(sl[j].end, bar.end)});
            struct Beat {
                Dur d;
                const QSlot* slot;
                bool tied;      // continues the slot's notes (tie)
                bool first;     // the slot's first beat (chord name, text)
            };
            std::vector<Beat> beatsOut;
            for (const Piece& p : pieces)
                for (const Dur& d : splitDur(p.end - p.start)) {
                    const bool first = beatsOut.empty() || beatsOut.back().slot != p.slot;
                    beatsOut.push_back({d, p.slot, !first || p.start > p.slot->start, first && p.start == p.slot->start});
                }
            w.s32((int32_t)beatsOut.size());
            for (size_t bi = 0; bi < beatsOut.size(); ++bi) {
                const Beat& b = beatsOut[bi];
                const bool rest = b.slot->notes.empty();
                const std::string text = b.first ? b.slot->chord : std::string();
                int f = 0;
                if (b.d.dotted) f |= 0x01;
                if (!text.empty()) f |= 0x04;
                if (b.d.triplet) f |= 0x20;
                if (rest) f |= 0x40;
                w.u8(f);
                if (rest) w.u8(0x02);
                w.s8(b.d.value);
                if (b.d.triplet) w.s32(3);
                if (!text.empty()) w.intByteSizeString(text);
                int strings = 0;
                for (const QNote& n : b.slot->notes) strings |= 1 << (6 - n.string);  // GP string s (1 = highest) -> bit 7-s
                w.u8(rest ? 0 : strings);
                if (!rest)
                    for (int s = 0; s < 6; ++s)
                        for (const QNote& n : b.slot->notes) {
                            if (n.string != s) continue;
                            // effects on this note; hammer/pull and slide are marked on the note they start from
                            bool legatoNext = false, slideNext = false;
                            if (!b.tied) {
                                const size_t si = (size_t)(b.slot - sl.data());
                                for (size_t j = si + 1; j < sl.size() && j < si + 2; ++j)
                                    for (const QNote& m : sl[j].notes)
                                        if (m.string == s) {
                                            legatoNext = (m.flags & (NF_Hammer | NF_Pull)) != 0;
                                            slideNext = (m.flags & NF_Slide) != 0;
                                        }
                            }
                            const uint32_t fl = b.tied ? 0u : n.flags;
                            int e1 = 0, e2 = 0;
                            if (fl & NF_Bend) e1 |= 0x01;
                            if (legatoNext) e1 |= 0x02;
                            if (fl & NF_LetRing) e1 |= 0x08;
                            if (fl & NF_PalmMute) e2 |= 0x02;
                            if (slideNext) e2 |= 0x08;
                            if (fl & NF_Harmonic) e2 |= 0x10;
                            if (fl & NF_Vibrato) e2 |= 0x40;
                            int nf = 0x20;
                            if (e1 || e2) nf |= 0x08;
                            if (fl & NF_Ghost) nf |= 0x04;
                            if (fl & NF_Accent) nf |= 0x40;
                            w.u8(nf);
                            const bool tie = b.tied || (n.flags & NF_TieFromPrev);
                            w.u8(tie ? 2 : (n.flags & NF_Dead) ? 3 : 1);
                            w.s8(n.fret);
                            w.u8(0);  // flags2
                            if (nf & 0x08) {
                                w.u8(e1);
                                w.u8(e2);
                                if (e1 & 0x01) {  // a whole-step bend: up, then held
                                    w.u8(1);
                                    w.s32(50);
                                    w.s32(3);
                                    for (int pt : {0, 6, 12}) {
                                        w.s32(pt);
                                        w.s32(pt ? 50 : 0);
                                        w.u8(0);
                                    }
                                }
                                if (e2 & 0x08) w.u8(2);  // legato slide
                                if (e2 & 0x10) w.s8(1);  // natural harmonic
                            }
                        }
                w.s16(0);  // beat flags2
            }
            w.s32(0);  // voice 2: empty
            w.u8(0);   // line break
        }
    }
    return w.out;
}

// ---------------------------------------------------------------- ASCII tab

std::string writeAsciiTab(const std::vector<ExportTrack>& tracks) {
    if (tracks.empty()) return {};
    const Song& ref = tracks[0].song;
    const std::vector<QBar> bars = barsOf(ref);
    const int length = bars.back().end;
    constexpr int kStep = kQ / 4;  // one column group per sixteenth note
    constexpr int kCol = 3;        // characters per sixteenth note (room for two-digit frets)
    constexpr int kLineChars = 96; // wrap the staff after about this many characters
    static const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

    std::string o;
    const std::string title = plainText(ref.title), artist = plainText(ref.artist);
    if (!title.empty()) o += "Title: " + title + "\n";
    if (!artist.empty()) o += "Artist: " + artist + "\n";
    o += strFormat("Tempo: %d bpm\n", (int)std::lround(ref.tempo.empty() ? 120.0 : ref.tempo[0].bpm));
    const TimeSig& ts0 = ref.timeSigAt(0);
    o += strFormat("Time: %d/%d\n", ts0.num, ts0.den);
    o += "Exported from Guitar Studio. Rhythm is shown by spacing, one sixteenth note per 3 characters.\n";
    for (const ExportTrack& t : tracks) {
        const Song& s = t.song;
        o += "\n";
        if (tracks.size() > 1 || !t.name.empty()) o += "== " + (t.name.empty() ? std::string("Guitar") : t.name) + " ==\n";
        std::string tun;
        for (int k = 5; k >= 0; --k) tun += std::string(k < 5 ? " " : "") + kNames[s.tuning[k] % 12];
        o += "Tuning: " + tun + "\n";
        if (s.capo > 0) o += strFormat("Capo: %d\n", s.capo);
        const std::vector<QSlot> sl = slotsOf(s, length);
        // label per string (high to low); the highest E as lower case, as usual
        std::string label[6];
        for (int k = 0; k < 6; ++k) {
            label[k] = kNames[s.tuning[k] % 12];
            if (k == 0 && label[k] == "E") label[k] = "e";
        }
        size_t lab = 0;
        for (auto& l : label) lab = std::max(lab, l.size());
        size_t bi = 0;
        while (bi < bars.size()) {
            // a line of bars that fits kLineChars
            size_t be = bi;
            int width = 0;
            while (be < bars.size()) {
                const int w = (bars[be].end - bars[be].start) / kStep * kCol + 1;
                if (be > bi && width + w > kLineChars) break;
                width += w;
                ++be;
            }
            std::string row[6], top;
            for (int k = 0; k < 6; ++k) {
                row[k] = label[k] + std::string(lab - label[k].size(), ' ') + "|";
            }
            top = std::string(lab + 1, ' ');
            for (size_t b = bi; b < be; ++b) {
                const QBar& bar = bars[b];
                const int cols = (bar.end - bar.start) / kStep * kCol;
                std::string cell[6], over(cols + 1, ' ');
                for (auto& c : cell) c.assign((size_t)cols, '-');
                if (!bar.marker.empty()) over.replace(0, std::min(over.size(), bar.marker.size() + 2), "[" + bar.marker.substr(0, over.size() - 2) + "]");
                for (const QSlot& q : sl) {
                    if (q.notes.empty() || q.start < bar.start || q.start >= bar.end) continue;
                    const int c = (int)std::lround((double)(q.start - bar.start) / kStep) * kCol + 1;
                    if (c >= cols) continue;
                    if (!q.chord.empty() && bar.marker.empty()) over.replace((size_t)c, std::min(q.chord.size(), over.size() - (size_t)c), q.chord.substr(0, over.size() - (size_t)c));
                    for (const QNote& n : q.notes) {
                        if (n.flags & NF_TieFromPrev) continue;  // still sounding from the previous note
                        std::string f = (n.flags & NF_Dead) ? "x" : std::to_string(n.fret);
                        char mark = 0;
                        if (n.flags & NF_Hammer) mark = 'h';
                        else if (n.flags & NF_Pull) mark = 'p';
                        else if (n.flags & NF_Slide) mark = '/';
                        std::string& line = cell[n.string];
                        if (mark && c >= 1 && line[(size_t)c - 1] == '-') line[(size_t)c - 1] = mark;
                        if (n.flags & NF_Bend) f += "b";
                        else if (n.flags & NF_Vibrato) f += "~";
                        for (size_t i = 0; i < f.size() && (size_t)c + i < line.size(); ++i) line[(size_t)c + i] = f[i];
                    }
                }
                for (int k = 0; k < 6; ++k) row[k] += cell[k] + "|";
                top += over;
            }
            while (!top.empty() && top.back() == ' ') top.pop_back();
            if (!top.empty()) o += top + "\n";
            for (int k = 0; k < 6; ++k) o += row[k] + "\n";
            o += "\n";
            bi = be;
        }
    }
    return o;
}

// ---------------------------------------------------------------- Standard MIDI File

namespace {

void vlq(std::string& o, uint32_t v) {
    char buf[5];
    int n = 0;
    buf[n++] = (char)(v & 0x7F);
    while ((v >>= 7)) buf[n++] = (char)((v & 0x7F) | 0x80);
    while (n) o += buf[--n];
}

void be32(std::string& o, uint32_t v) {
    for (int i = 3; i >= 0; --i) o += (char)((v >> (8 * i)) & 0xff);
}

std::string chunk(const char* id, const std::string& body) {
    std::string o(id, 4);
    be32(o, (uint32_t)body.size());
    return o + body;
}

struct MidiEv {
    uint32_t tick;
    int order;  // at the same tick: note offs (0) before meta (1) before note ons (2)
    std::string bytes;
};

std::string trackChunk(std::vector<MidiEv> ev) {
    std::stable_sort(ev.begin(), ev.end(), [](const MidiEv& a, const MidiEv& b) { return a.tick != b.tick ? a.tick < b.tick : a.order < b.order; });
    std::string body;
    uint32_t last = 0;
    for (const MidiEv& e : ev) {
        vlq(body, e.tick - last);
        last = e.tick;
        body += e.bytes;
    }
    body += std::string("\x00\xFF\x2F\x00", 4);  // end of track
    return chunk("MTrk", body);
}

std::string metaText(int type, const std::string& s) {
    std::string o;
    o += (char)0xFF;
    o += (char)type;
    vlq(o, (uint32_t)s.size());
    return o + s;
}

}  // namespace

std::string writeMidi(const std::vector<ExportTrack>& tracks) {
    if (tracks.empty()) return {};
    constexpr int kPpq = 480;
    const Song& ref = tracks[0].song;
    auto tick = [&](double beat) { return (uint32_t)std::max(0L, std::lround(beat * kPpq)); };

    std::string file = "MThd";
    be32(file, 6);
    file += std::string("\x00\x01", 2);  // format 1
    file += (char)(((tracks.size() + 1) >> 8) & 0xff);
    file += (char)((tracks.size() + 1) & 0xff);
    file += (char)(kPpq >> 8);
    file += (char)(kPpq & 0xff);

    // conductor track: title, tempo map, time signatures, section markers
    std::vector<MidiEv> c;
    c.push_back({0, 1, metaText(0x03, plainText(ref.title))});
    for (const TempoPoint& tp : ref.tempo) {
        const uint32_t us = (uint32_t)std::lround(60e6 / std::clamp(tp.bpm, 10.0, 1000.0));
        std::string b = "\xFF\x51\x03";
        b += (char)((us >> 16) & 0xff);
        b += (char)((us >> 8) & 0xff);
        b += (char)(us & 0xff);
        c.push_back({tick(tp.beat), 1, b});
    }
    for (const TimeSig& ts : ref.timeSigs) {
        int pow2 = 0;
        while ((1 << pow2) < ts.den && pow2 < 6) ++pow2;
        std::string b = "\xFF\x58\x04";
        b += (char)ts.num;
        b += (char)pow2;
        b += (char)24;
        b += (char)8;
        c.push_back({tick(ts.beat), 1, b});
    }
    for (const Section& s : ref.sections) c.push_back({tick(s.beat), 1, metaText(0x06, plainText(s.name))});
    file += trackChunk(std::move(c));

    for (size_t t = 0; t < tracks.size(); ++t) {
        const Song& s = tracks[t].song;
        int ch = (int)t % 15;
        if (ch >= 9) ++ch;  // channel 10 is drums
        std::vector<MidiEv> ev;
        ev.push_back({0, 1, metaText(0x03, tracks[t].name.empty() ? std::string("Guitar") : tracks[t].name)});
        ev.push_back({0, 1, std::string{(char)(0xC0 | ch), (char)std::clamp(tracks[t].program, 0, 127)}});
        // notes; a tied note extends the one sounding on its string
        struct Open {
            int midi = -1;
            double end = 0;
            size_t offIdx = 0;
        } open[6];
        for (const SongEvent& e : s.events)
            for (const SongNote& n : e.notes) {
                if (n.midi < 0 || n.midi > 127 || n.string < 0 || n.string > 5) continue;
                const double end = e.beat + std::max(n.durBeats, 1.0 / 32);
                Open& o = open[n.string];
                if ((n.flags & NF_TieFromPrev) && o.midi == n.midi && o.offIdx < ev.size()) {
                    o.end = std::max(o.end, end);
                    ev[o.offIdx].tick = tick(o.end);
                    continue;
                }
                const int vel = (n.flags & NF_Dead) ? 40 : (n.flags & NF_Ghost) ? 50 : (n.flags & NF_Accent) ? 115 : 90;
                ev.push_back({tick(e.beat), 2, std::string{(char)(0x90 | ch), (char)n.midi, (char)vel}});
                const uint32_t off = (n.flags & NF_Dead) ? tick(e.beat) + kPpq / 16 : tick(end);
                ev.push_back({off, 0, std::string{(char)(0x80 | ch), (char)n.midi, (char)0}});
                o.midi = n.midi;
                o.end = end;
                o.offIdx = ev.size() - 1;
            }
        file += trackChunk(std::move(ev));
    }
    return file;
}

}  // namespace gs
