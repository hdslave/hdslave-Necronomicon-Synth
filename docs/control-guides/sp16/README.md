# hdslave Necronomicon for DriftOS

Necronomicon is a polyrhythmic subharmonic synthesizer. Two oscillators each have two subharmonics, divided down
from 1/1 to 1/16. A 4-pole filter and two envelopes shape them. Two 4-step sequencers play them, and four rhythm
generators, counting the host's clock, move the sequencers.

![The page while a pattern plays: rhythm wheels, sequencers, oscillators and the encoder cards](rhythm.png)

Version 0.3.3-sp16.1. It has the same sound, parameters, presets and saved state as Necronomicon's other editions.
It has not yet been run on the unit.

## Start playing

1. Unzip the download on your computer. On the USB stick you start DriftOS from, open the `Plugins` folder (make it at
   the root of the stick if there is none) and drag `Necronomicon.clap` and the `Necronomicon` folder into it. If the
   computer asks, replace the older copies of these two. This guide and the licences are in `Necronomicon/docs/`. The
   six presets are built in.
2. In DriftOS, open **TRACK MENU** on an unused track. Set **TRACK TYPE** to **PLUGIN**, choose
   **SELECT PLUGIN → hdslave Necronomicon**, then tap **OPEN UI**. Use the host's preset controls to change presets.
3. Press **PLAY**. The rhythm generators count the host's tempo, so the pattern follows the song and stops with it.
4. Stopped, press the selector to hear the patch: it is **Trigger**, both envelopes at once.

Notes from the pads, MIDI or the host's sequencer play it too. While **Run** is on, a note picks a sequencer step:
keys 36–39 are Seq 1's steps, 40–43 Seq 2's, 44–51 the same again, and each 16 keys up or down moves the step by an
octave. While **Run** is off, every key plays at its own pitch and opens the envelopes.

## The page

- **Top.** The name, then the clock: its division, the rhythm logic (OR or XOR) and RUN or STOP. At the right, six
  tabs: **RHYTHM**, **SEQ**, **VCO**, **MIX**, **FILTER** and **AMP**. The marks under a tab are its pages; the lit
  one is open.
- **Rhythm wheels R1–R4.** Each wheel's dots go round once per cycle of its divisor, and the dot that just played
  flares. **S1** and **S2** below show which sequencers it moves. A wheel that moves nothing slowly shifts colour.
- **SEQ 1 and SEQ 2.** Four steps each, in semitones, with a bar from the middle. The step playing is amber.
  **OSC**, **S1** and **S2** show where the sequencer plays: its oscillator, the first sub, the second sub.
- **VCO 1 and VCO 2.** The wave at the top right of each. Below it the oscillator's pitch and each sub's divisor,
  with the frequency it gives, a sketch of the wave, and the three levels as bars.
- **Bottom right.** The open page's bank chips, then six cards **K1–K6**, laid out as the encoders: K1–K3 on top,
  K4–K6 below.

![The CLOCK page: clock division, logic, Run, and Reset, Next and Trigger](clock.png)

## Touch and the selector

- Drag **up or right** to raise a value, **down or left** to lower it. The first movement past a few pixels picks
  the direction. The control keeps your finger until you lift it, even if you slide over another. Lift to keep the
  value.
- A smooth value runs its whole range in 128 pixels. A whole number, a divisor or a choice moves one step each
  12 pixels. Tap a choice (a wave, a route, On or Off) to step through it.
- **Reset**, **Next** and **Trigger** act when you lift your finger.
- Touch anything outside the cards to open its page: a wheel opens its rhythm page, a sequencer's name its SEQ page,
  a VCO's name its VCO page. You can drag a wheel's divisor, its S1 and S2, a step, a wave, a pitch, a divisor or a
  level directly.
- Tap a tab for its first page, or the page you last used in it. Tap a bank chip for that page.
- **Turn** the selector to move through all twelve pages in order. **Press** it for Trigger.

![Dragging VCO 1's frequency on its card](drag.png)

## Encoder pages

| Tab | Page | K1 | K2 | K3 | K4 | K5 | K6 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| RHYTHM | R1-R2 | Rhythm 1 | Rhythm 1 > Seq 1 | Rhythm 1 > Seq 2 | Rhythm 2 | Rhythm 2 > Seq 1 | Rhythm 2 > Seq 2 |
| RHYTHM | R3-R4 | Rhythm 3 | Rhythm 3 > Seq 1 | Rhythm 3 > Seq 2 | Rhythm 4 | Rhythm 4 > Seq 1 | Rhythm 4 > Seq 2 |
| RHYTHM | CLOCK | Clock Div | Rhythm Logic | Run | Reset | Next | Trigger |
| SEQ | SEQ 1 | Seq 1 Step 1 | Step 2 | Step 3 | Step 4 | Seq Oct | Quantize |
| SEQ | SEQ 2 | Seq 2 Step 1 | Step 2 | Step 3 | Step 4 | Seq Oct | Quantize |
| SEQ | ROUTE | Seq 1 > Osc 1 | Seq 1 > Sub 1 | Seq 1 > Sub 2 | Seq 2 > Osc 2 | Seq 2 > Sub 1 | Seq 2 > Sub 2 |
| VCO | VCO 1 | VCO 1 Freq | VCO 1 Sub 1 | VCO 1 Sub 2 | VCO 1 Level | VCO 1 Sub 1 Level | VCO 1 Sub 2 Level |
| VCO | VCO 2 | VCO 2 Freq | VCO 2 Sub 1 | VCO 2 Sub 2 | VCO 2 Level | VCO 2 Sub 1 Level | VCO 2 Sub 2 Level |
| VCO | TUNE | VCO 1 Wave | VCO 2 Wave | Fine Tune | Quantize | Seq Oct | Volume |
| MIX | MIX | VCO 1 Level | VCO 1 Sub 1 Level | VCO 1 Sub 2 Level | VCO 2 Level | VCO 2 Sub 1 Level | VCO 2 Sub 2 Level |
| FILTER | FILTER | Cutoff | Resonance | VCF EG Amt | VCF Attack | VCF Decay | EG |
| AMP | AMP | VCA Attack | VCA Decay | Volume | EG | Cutoff | Resonance |

Every parameter is on at least one page. A few are on two, so each tab has what it needs.

![The FILTER page](filter.png)

## Good to know

- Edits on the page reach the host as parameter changes, one gesture per drag, so the host can record them and
  saves them with the project.
- Reset, Next and Trigger are buttons: they act once and spring back. A saved project keeps them at rest.
- The page draws only what changed, and asks for a new picture only when one is needed.
