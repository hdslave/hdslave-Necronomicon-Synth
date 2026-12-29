# Notes for coding agents

**hdslave Necronomicon** is a Subharmonicon-style synth: two oscillators with subharmonics, two 4-step sequencers and four rhythm generators: a CLAP plug-in for the Akai MPC Sample. It is made to run in hdslaveOS, the hdslave fork of Kerem Kiliç's Melodee. Its CLAP id is `com.hdslave.necronomicon`, and it builds to `build/Necronomicon.clap`.

## Read the workspace guide first

On the author's machine, this repository sits in one folder beside the other hdslave projects. That folder's `../AGENTS.md` and `../Workflow/` hold the shared workflow:
- building in the Linux VM;
- what hdslaveOS does to plug-ins;
- screen pages;
- reviews;
- publishing, the hub repository and staging for the SD card.

Read `../AGENTS.md`, then `../Workflow/plugins.md` and `../Workflow/host-facts.md`, before you change anything. The rules below hold either way.

## Build and test

- `./build.sh` builds the plug-in in a Linux arm64 container (image `melodee-builder`, Colima VM `melodee`). It runs `make all test`: the host tests in `tests/host.cpp` and the sound's fingerprint. Pass make targets to run others, for example `./build.sh sanitize` (ASan and UBSan over the host tests).
- `tools/bench.sh` counts the instructions of a 128-frame block with callgrind. A block is about 4.8 M cycles on one of the MPC's Cortex-A55 cores.
- Check the build's own exit code: `./build.sh | grep …` hides a failure.
- **SP-16 edition** (`0.3.3-sp16.8`, the same engine built with `NECRONOMICON_SP16`): `NECRONOMICON_IMAGE=sp16-toolchain:gcc11-egl ./build.sh -j2 sp16-test sp16-preview`, then `tools/package-sp16.sh`. Its code (`src/sp16*.h`, `src/ui/sp16_*.h`, the `#ifdef NECRONOMICON_SP16` blocks in `src/necronomicon.cpp`) stays behind the define, so `build/Necronomicon.clap` stays byte-identical (a fix both editions share changes it, with a new version, as 0.3.2's inactive flush did); `tests/fingerprint-sp16.txt` holds its sound, `tests/sp16.cpp` its page, `make sp16-sanitize` its ASan/UBSan run, `tools/bench-sp16.sh` its cost; README "Build for SP-16". The SP-16 bank follows the six shared keys. Keep its names, load keys, divisions and routes in sync with `tests/sp16_bank.h`. The nine previous load keys remain available through `findPreset` but stay outside discovery.

## Rules

- **Fixed for saved projects.** Parameter ids, preset keys and choice orders never change once released, because saved projects and presets refer to them.
  - Add new ones at the end.
  - Ranges stay as they are too: the host stores bindings normalized to the range.
- **The sound is held to the bit** by `tests/fingerprint.txt`.
  - A refactor or speed-up must leave every hash unchanged. With `-ffp-contract=fast`, even reshaping a loop can change the last bit, so check after every edit.
  - Only a change meant to change the sound runs `make fingerprint-update`, and its commit says which hashes moved and why.
- **Real-time and determinism.** The output is the same at every block size. No allocation, locks or file I/O on the audio thread.
- **Notes** must survive how hdslaveOS sends them:
  - every MIDI event of a block arrives at frame 0;
  - a re-pressed key arrives as on, on, off;
  - CC 120 and 123 arrive at 0 on every channel when the host silences.
- **Commits** are made as `hdslave <111106843+hdslave@users.noreply.github.com>`, with Conventional Commits. Never push, publish or stage for the card without the owner's word.
- **Other agents' work.** Others may be working here. Check `git status` and `git worktree list`, and never edit, commit or reset files you did not change.
- **Names and art.** No trademarked names in the plug-in's names, presets, UI text or art. Art is original; fonts are OFL, with their licences in `licenses/`.
- **Read the README** before you change the sound. It lists the sources, the inferred values and the deliberate deviations. Keep it current: version, costs, and "not yet run on the MPC" until it has been.

## This plug-in

- `tests/unit.cpp` checks the engine directly:
  - the rhythm counting, against brute force;
  - the scales;
  - the phase lock of the subs;
  - an FFT aliasing check below −45 dB for every output.
- Subharmonics count oscillator cycles. A new divisor takes effect at the next wrap of the oscillator.
- When Seq Oct changes, the step text is rescanned on the main thread through `request_callback`.
- **Drum map and banks (0.3.0).** `padMapJson` in `src/necronomicon.cpp` (kept by `padsJson()`) is Melodee's drum-map JSON: hdslaveOS plays the pads as Drums, A01-A16 = 36-51 whatever the octave, and − / + move the bank (B 52-67, C 68-83, D 84-99). While Run is on, every key is read by `padOf()` in `src/params.h`: slot (key-36) mod 16, bank floor((key-36)/16) held to -2..+3, 12 semitones a bank, so any key is its slot's step pad plus its bank's octaves (`Engine::shownShift[]`, ending with the shown step). Run off: every key plays its own pitch, to the bit as in 0.2.5 (52 plays 52); keep it so (the user's decision, 2026-11-27). `testPadMap` and the bank checks in `testStepPads` hold it.
- **Pads.** While Run is Run (playing or stopped), every note is a step pad (above): slots 0-3 Seq 1, 4-7 Seq 2, 8-15 the same again. `Engine::shown[]` shows the step until that sequencer's next clock step, Reset, Next or a Play or jump (a pad arriving in Play's own block holds until the next clock), without moving `step[]`, and starts both EGs as Trigger does. Pads never join the held-key list. Every note with Run off transposes (by its own key) and gates. `testStepPads` in `tests/host.cpp` holds it. CC 120 and a wildcard choke are `Engine::panic()` (silence at once, Hold drone included; while playing in EG: On the next sequencer step sounds again — the clocks are deliberately not gated on `silenced`); CC 123 only ends held notes. A keyed choke is `Engine::choke()`: a note off for that key, then `panic()` once no key is held (identical in hdslaveOS, which sends CC 120 after its chokes).
- **MPC parameter count 58 (58 % 3 = 1), accepted.** Fine Tune sits alone on the last Edit row. The verified "append two parameters" remedy (V6) was overruled by the master plan (M-23: document, never pad): the count lands on a multiple of three only when real parameters are appended, with per-sequencer lengths the candidate pair. Never renumber or add filler to fix the row.
- **SP-16 accents (0.3.3-sp16.5).** The SP-16 edition appends Accent Shape and Accent Depth at ids 58 and 59. Reserve these ids. AMP K5/K6 control them. States predating this pair load with depth zero. Keep the clock deterministic, the six original presets unchanged and manual triggers independent of the accent pattern.
- **SP-16 timing (0.3.3-sp16.6).** Swing and Humanize append ids 60 and 61. Both SEQ pages share the same clock on K5/K6. Preserve the straight defaults (50%, 0 ms) for earlier states. Derive wheel positions, seeks and hits from the same tick times.
- **SP-16 note releases (0.3.3-sp16.2).** The MPC latch behaviour above is specific to MPC. Follow sp16plugins 4.3–4.5 on SP-16. A released pad gives its row back to the sequencer. A keyboard release lets the note decay at its pitch and restores the patch pitch for the next attack. EG Hold returns to the patch on release. Use note id, channel and key for targeted releases. The two Stop events release all notes or silence the whole voice. Keep both editions covered by `testStepPads`, `testLoadDropsTransposition`, `testLoadUnderHeldNote` and the SP-16 panel tests.
- **Pitch settle on load while active is deferred (V9).** A state or preset loaded over a sounding voice eases the pitch over the 8-frame ticks (about 1 ms) instead of snapping, and lands at the next clock, note or pad. Deferred with the fleet's settle-on-load intent decision (M-18: the ease may be anti-zipper); do not snap it as a drive-by fix. The transposition a released Run-off note left goes with the load (`Engine::loaded`, 0.3.3), eased the same way; a note still held keeps its pitch, and the transposition of one held through a load goes once it is let go and has rung out (`Engine::letGo`, `dropOutlived`).

## Release packaging

Every release ZIP includes the full repository `LICENSE.txt` beside the third-party notices, outside signed plug-in bundles. Preserve both when packaging the plug-in for another project.
