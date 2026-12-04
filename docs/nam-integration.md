# NAM captures and IRs in Guitar Studio

Status: **Step 1 is built** on branch `nam-capture` (the NAM Capture effect, local files). Step 2 (browsing TONE3000 in
the app) is not started. First written 2026-12-03 after reading
[tone-3000/tone3000-plugin](https://github.com/tone-3000/tone3000-plugin) and
[sdatkinson/NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore).

## Summary

- **IRs:** the Cabinet effect already loads WAV impulse responses, so IRs from TONE3000 work as they are.
- **NAM captures:** one new effect, **NAM Capture**, runs a `.nam` capture through NeuralAmpModelerCore. It is not
  limited to amps: a capture of an overdrive pedal, an amp, a preamp or a whole rig is the same kind of file. Add the
  effect more than once for a pedal into an amp:

  Noise Gate → **NAM Capture (pedal)** → **NAM Capture (amp)** → Cabinet (IR) → Delay → Reverb

- **What can be captured:** drive pedals (overdrive, distortion, fuzz, boost), amps, preamps and EQ-like "colour"
  boxes. NAM learns a fixed response over a few milliseconds, so delay, reverb, chorus, phaser, flanger, tremolo and
  wah can't be captured; the built-in effects cover those.
- **Recognition is unaffected:** the analyzer listens to the dry signal, before the chain
  (`src/audio/Engine.cpp`, "2. Analysis (dry signal)").

## What is used, and what isn't

| Piece | Licence | Use |
|---|---|---|
| NeuralAmpModelerCore (`NAM/`) | MIT | Loads and runs `.nam` files. Fetched into `third_party/nam` by `scripts/fetch_deps.sh`, pinned to commit `d3189ed`. |
| Eigen | MPL 2.0 (headers) | NAM's maths library, fetched with it. Unmodified. |
| nlohmann/json | MIT | NAM reads `.nam` files with it; ships inside NAM's repo. |
| TONE3000 plugin | MIT | **Read, not copied.** It is built on JUCE (AGPLv3 or a paid licence), which Guitar Studio doesn't use. Its API client, sign-in flow and notes on latency and multicore were useful reading. |
| TONE3000 catalogue | Each tone's own terms | Not bundled. Users download captures themselves (Step 2 would use the API). |

Credits are in both READMEs.

## Step 1: the NAM Capture effect (built)

**Build** (`CMakeLists.txt`):
- NAM's sources build as `gs_nam`, C++20, with `NAM_SAMPLE_FLOAT` (float in and out, as the engine uses) and NAM's own
  A2 fast path.
- `gs_nam` is linked as a whole archive. NAM registers its model types (WaveNet, LSTM, ...) from static initialisers,
  and a plain static link silently drops them. Every capture then fails with "no config parser registered".
- `src/fx/nam/NamCapture.cpp` is the only file that includes NAM headers. It is part of `gs_fx`, compiled as C++20, and
  the rest of the app stays C++17.
- If `third_party/nam` is missing, the app builds without the effect, and CMake prints a warning.
- `src/fx/nam/JsonAssert.h` is force-included so that a malformed `.nam` file makes nlohmann/json throw, not abort the
  whole app. The tests found this: a file missing its `version` field crashed the app before the fix.

**The effect** (`src/fx/nam/NamCapture.cpp`, type id `namcapture`):
- **Loading:** `loadFile()` parses and prepares the model on the UI thread (`Reset()` allocates and prewarms). It then
  hands the model to the audio thread through an atomic pointer, the same pattern as the Cabinet's IR. A change of
  capture crossfades over one block. Old models are freed off the audio thread.
- **Label and colour:** taken from the file's `gear_type`: "Capture: Pedal" in the drive colour, "Capture: Amp",
  "Capture: Preamp", "Capture: Amp + Cab" and "Capture: Rig" in the amp colour, and "Capture: Studio" in the EQ
  colour. An empty slot is "NAM Capture" and passes the guitar through.
- **Card text:** the capture's name, the gear (make and model), and tags: size (Nano, Feather, Lite or Standard, from
  the weight count, WaveNet only), training sample rate, and "level-matched".
- **Knobs:** Input (−12 to +12 dB, into the model), Output (−24 to +12 dB) and Tone (a gentle ±6 dB tilt). There is
  no gate, because the Noise Gate before it does that.
- **Level matching:** when the file has a `loudness` value, the output is brought to −18 dB, as the NAM plugin does.
  Switching captures then doesn't jump in volume.
- **Warnings** (under the card, in plain words):
  - A capture trained at a different sample rate from the sound card's says so.
  - An "amp + cab" or rig capture followed by an active Cabinet suggests turning the Cabinet off.
- **Loading a file:** "Load capture..." on the card, or drop a `.nam` onto the window. A dropped file goes into the
  first empty capture slot, else the first capture, else a new one added just before the Cabinet. WAV drops still go
  only to the Cabinet.
- **Presets** remember the capture by path, as they do the Cabinet's IR (`src/fx/Preset.cpp`, `file=` lines).
- **Translations:** all new strings have Chinese translations.

**Measured CPU** (i7-1270P, 48 kHz):
- NAM's own `benchmodel_bufsize` tool on NAM's example models:
  - WaveNet standard: 7.1% of one core at 16-frame blocks, 5.9% at 64
  - A2: 6.3% at 16, 5.2% at 64
  - LSTM: 0.3%
- Through the effect itself (`test_nam`), a standard capture uses 8–9% at 16-frame blocks. That's about 28 µs of each
  block's 333 µs budget.

Worst-case timing inside the running engine is not measured yet. If xruns show up, the options in order are:
1. warn when a capture is too heavy for the current period
2. suggest 32- or 64-frame periods while captures are in the chain
3. run captures on a worker thread, one block behind (see the TONE3000 plugin's `multicore.md`)

**Tests** (`tests/test_nam.cpp`, offline, in CTest; they use NAM's example captures):
- registration, and pass-through with no capture loaded
- metadata: name, gear, tags; pedal and amp + cab relabelling; the sample-rate warning at 44.1 kHz
- silence in gives silence out, for WaveNet, LSTM, standard and A2 captures
- identical output with 16- and 256-frame blocks
- no click or NaN when swapping captures mid-stream
- missing, garbage and unknown-architecture files fail with a message and leave the slot unchanged
- CPU of a standard capture at 16-frame blocks

**Not done yet in Step 1:**
- testing with real captures from TONE3000 and your interface
- checking the card layout on screen
- resampling captures made at other sample rates (AudioDSPTools could do it). For now these only get the warning.
- NAM's newer "parametric" captures that keep their knobs

## Step 2 (optional): browse TONE3000 in the app

Only if Step 1 earns its keep. What their plugin does, from its source:
- **Sign-in:** OAuth 2.0 with PKCE. A browser opens `tone3000.com/api/v1/oauth/authorize` and the redirect comes back
  to a small local loopback listener. If the listener can't start, there is a device-code fallback
  (`/api/v1/oauth/device_authorization`).
- **Catalogue:** `/api/v1/tones/…` (search, trending, favourites), `/api/v1/models?tone_id=…` for a tone's files,
  `/api/v1/user`.
- **Client ID:** the plugin identifies itself with a publishable key. Guitar Studio would need **its own key from
  TONE3000** and must follow their API terms. Ask them first; don't reuse the plugin's key.

For Guitar Studio that means:
- an HTTPS client (libcurl)
- token storage in the desktop keyring (libsecret)
- a calm browser panel: search, a list with gear type and creator, "Add to chain"
- a download cache in `~/.local/share/guitarstudio/tones/`

Effort: 1–2 weeks, plus waiting on TONE3000 for a key. Until then, downloading on the website and loading the file
covers the same need.
