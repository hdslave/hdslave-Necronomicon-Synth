# hdslave Necronomicon for DriftOS

Necronomicon is a polyrhythmic subharmonic synthesizer. Two oscillators each have two subharmonics, divided down
from 1/1 to 1/16. A 4-pole filter and two envelopes shape them. Two 4-step sequencers play them, and four rhythm
generators, counting the host's clock, move the sequencers.

![A ripple on R1 and a bright upper jewel show the pulse to Seq 1](rhythm.png)

In 0.3.3-sp16.8, nine After Hours sounds use the Detail voicing. Bell Foundry, 5 Underpass and
3x4 Kiln keep their original tone. Select the sound from **FACTORY** to hear the new balance.
The six original factory patches and existing projects keep their sound.
This revision still needs a hands-on check on the SP-16.

## Start playing

1. If Necronomicon is already in **Plugins**, go to step 2. To install the standalone download,
   unzip it and put both `Necronomicon.clap` and the `Necronomicon` folder in `Plugins/` at the root
   of your DriftOS stick. All 18 factory presets are built in.
2. In DriftOS, open **TRACK MENU** on an unused track. Set **TRACK TYPE** to **PLUGIN**, choose
   **SELECT PLUGIN → hdslave Necronomicon**, then tap **OPEN UI**. Use the host's preset controls to change presets.
3. Press **PLAY**. The rhythm generators count the host's tempo, so the pattern follows the song and stops with it.
4. Stopped, press the selector to hear the patch: it is **Trigger**, both envelopes at once.

## After Hours

Open **PRESETS** and choose a sound from **FACTORY**. Try 135 BPM with a straight kick on another
track. Let the transport run for several bars to hear the accents move. The patch follows your
project tempo. For a gentler top end, tap **FILTER** and lower **Cutoff**.

### Make the hits move

Play **5 Underpass** and open **AMP**. Lower **K6 · Accent Depth** to zero, then bring it
back up. The quieter steps now rise a little more slowly and the filter sweeps less.
Try **K5 · Accent Shape** while the pattern plays.

| Shape | Emphasis |
|---|---|
| Roll | Lead with the first hit and ease back on the second |
| Push | Bring the second hit forward |
| Lift | Build toward the fourth hit |
| Echo | Follow each stronger hit with a quiet answer |

Each row follows its own four steps. When both fire together the stronger accent wins.
A second pattern shifts the emphasis over 64 clock ticks (four bars at 1/16 in 4/4).
Reset starts the phrase again. Accents work on sequencer
hits with **EG On**. Trigger, pad and keyboard attacks use their usual level.

### Loosen the timing

On **5 Underpass**, tap **SEQ**. Turn **K5 · Swing** down to **50%** and **K6 · Humanize**
to **0 ms** for a straight roll. Bring Swing back to **54%**. Listen to how every second
sixteenth sits a little later. Bring Humanize back to **1.9 ms** for small pushes and pulls
between hits. Both knobs affect **both rows** on either SEQ page.

- **Swing** delays every other clock tick. When a pattern uses only even ticks, you will hear
  the effect of Humanize alone.
- **Humanize** moves hits slightly early or late. At the factory 1/16 clock in 4/4, each bar
  starts on time and the timing repeats every four bars. The wheels follow the hits.

Saved projects keep their timing. To hear the new settings, save any edits first and load
the sound from **FACTORY** again. Projects from before 0.3.3-sp16.5 also start at zero Accent Depth.

### Find a part for your track

Start with one of these over a straight kick. For more space between the notes, open **AMP**
and turn down **VCA Decay**. To hear what the two rows contribute, turn down one oscillator
and both of its subs on **MIX**.

| Bass and chords | What to listen for |
|---|---|
| Undertow | A low offbeat bass leaves the kick clear. The inverted filter envelope opens back up as the note fades. |
| Dub Chapel | The /3 and /4 subs on each oscillator form a pair of fourths. Together they play Gm7, E♭maj7, Cm7 and F6/9. |
| Bell Foundry | A slow bass under a rising G, B♭, D, G chime. Seq 2 changes the first sub’s divisor while its oscillator stays on D. |
| Cross Current | All four wheels turn. Seq 1 takes /3 and /8. Seq 2 takes /2 and /4. XOR drops a row’s hits wherever its wheels coincide. |

Try **Bell Foundry → SEQ → ROUTE**. Turn **Seq 2 > Sub 1** off to hold the chime on
one pitch. Turn it back on and the steps choose /6, /5, /4 and /3. The main oscillator
stays fixed while its sub plays the tune.

| Five-step techno | What to listen for |
|---|---|
| 5 Underpass | A low roll with a lift just before the gap. |
| 5 Switchback | The bass holds G. A divided upper voice jumps to D and comes back through B♭. |
| 5 Low Toms | A hollow drum accent on the second hit and an octave drop on the third. |
| 5 Eclipse | The top line takes two passes to come back. Listen across the gap. |

On **5 Underpass**, **5 Switchback** and **5 Low Toms**, /1 and /5 feed both rows
through XOR. Their shared tick cancels, then the next four ticks play in order.
**5 Eclipse** keeps that bass pattern and gives Seq 2 its own /2 and /10 wheels.
The two rows still leave every fifth tick clear.

| Polyrhythm | What to listen for |
|---|---|
| 3x4 Kiln | A three-tick bass against a pulse on the beat. |
| 3x5 Vault | A low pedal and a changing upper pulse meet every 15 ticks. |
| 7x2 Relay | A seven-tick bass under quick pulses in just intonation. Sub 1 sweeps the width of the second oscillator’s pulse. |
| 4x9 Wake | A slow swell above a low pulse. Every ninth tick, Seq 2 moves two subharmonics together. |

The two numbers count sixteenths between steps on the first and second rows. A shared
hit opens the envelopes once. On **4x9 Wake**, turn off one of the two **Seq 2 > Sub**
assignments to hold that voice while the other keeps moving.

Saved sounds still recall their parameters. The previous nine factory sounds remain
loadable by their original keys for hosts that saved a reference to them.

## Play with pads or keys

- **Run on** makes the pads pick steps. Notes 36–39 play steps 1–4 of Seq 1. Notes 40–43 do
  the same for Seq 2. Notes 44–51 repeat those eight pads. Each bank of 16 notes shifts its
  steps by an octave, up to three octaves up or two down. Release the pad and its row returns
  to the pattern. The row also takes over at its next step. The other row keeps its place.
- **Run off** makes the pads a keyboard. The last key you hold sets the pitch. Release it and
  the previous held key takes over. A note can ring out at its played pitch. Once all keys
  are up, the next trigger or sequencer step plays at the patch’s original pitch.
- **Playing an older pattern?** Hold a key for as long as you want its transpose to last.
  On SP-16, lifting the key ends the change. EG Hold sustains the sound at the patch pitch.

## Follow one rhythm

1. **Play Polyrhythm Bass.** Tap both filled jewels under R3 to disconnect it. R1 now drives
   the turquoise **SEQ 1** row and R2 drives the copper **SEQ 2** row.
2. **Watch R1.** The /3 means a leg passes twelve every three clock ticks. When the leg
   triggers Seq 1, a ripple sweeps from top to bottom, picking up the colours of the legs
   and the glass. The upper jewel flashes turquoise on the beat, even if the last ripple is
   still fading. The bright diamond on Seq 1 shows the playing step.
3. **Connect another row.** Tap the lower jewel under R1 to send it to Seq 2 as well. A filled
   jewel means connected. A hollow jewel means off. A disconnected wheel keeps turning and
   changes colour during playback.
4. **Change a note.** Drag any of the four diamonds on Seq 1 up or down. Its pitch appears
   in the nameplate. The **SEQ** tab shows three buttons above each row. Tap **OSC**, **SUB 1**
   or **SUB 2** to choose which voices follow the notes.
5. **Shape the sound.** Tap **VCO** to see the oscillators. Tap a waveform to cycle shapes.
   Drag a frequency or ratio to tune it. Drag the bar underneath to change its level.

## Six encoders, six touch strips

Read the knob names and values on the DriftOS strip below the panel. The six strips above those
names work by touch in the same order. Turn a knob or drag a strip and the nameplate briefly shows
the knob number, its value and what it changes. K1 is on the left, K6 on the right.

Tap **RHYTHM → R1-R2**. The two lilac plates show which wheels the six knobs control.
K1 sets R1’s speed. K2 and K3 connect
it to Seq 1 and Seq 2. K4, K5 and K6 do the same for R2. Tap **SEQ → SEQ 1** to put the four
steps on the first four knobs. K5 and K6 set Swing and Humanize.
Use **VCO → TUNE** for the scale (K4) and sequencer octave range (K5).

![Four step pitches on the first four strips of Seq 1](seq.png)

**Run** and **Trigger** stay on every page. Tap **RHYTHM → CLOCK** for clock division, rhythm
logic, Reset and Next. With **OR**, any number of simultaneous pulses advances the row once.
With **XOR**, exactly one wheel must pulse on that row. If two land together, that row stays
on the same step and its jewels stay dark. A wheel can still ripple if it triggers the other row.

![The CLOCK bank with Reset, Next and Trigger](clock.png)

## Touch and the selector

- Drag **up or right** to raise a value and **down or left** to lower it. Your first movement chooses the axis.
  The control keeps your finger until you lift it, even when you slide across another control.
- Continuous values span 128 pixels. Divisors and choices move one step per 12 pixels. Tap a choice to cycle it.
- **Reset**, **Next** and **Trigger** act when you lift your finger.
- Touch a wheel, step or oscillator to select the matching bank. Each tab remembers its last bank.
  Tap a bank again to restore its six assignments. MIX, FILTER and AMP each have one bank,
  so tap the tab itself.
- **Turn** the selector to move through the twelve banks. **Press** it to trigger both envelopes.

![Dragging VCO 1 frequency on the first touch strip](drag.png)

## Encoder pages

| Tab | Page | K1 | K2 | K3 | K4 | K5 | K6 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| RHYTHM | R1-R2 | Rhythm 1 | Rhythm 1 > Seq 1 | Rhythm 1 > Seq 2 | Rhythm 2 | Rhythm 2 > Seq 1 | Rhythm 2 > Seq 2 |
| RHYTHM | R3-R4 | Rhythm 3 | Rhythm 3 > Seq 1 | Rhythm 3 > Seq 2 | Rhythm 4 | Rhythm 4 > Seq 1 | Rhythm 4 > Seq 2 |
| RHYTHM | CLOCK | Clock Div | Rhythm Logic | Run | Reset | Next | Trigger |
| SEQ | SEQ 1 | Seq 1 Step 1 | Step 2 | Step 3 | Step 4 | Swing | Humanize |
| SEQ | SEQ 2 | Seq 2 Step 1 | Step 2 | Step 3 | Step 4 | Swing | Humanize |
| SEQ | ROUTE | Seq 1 > Osc 1 | Seq 1 > Sub 1 | Seq 1 > Sub 2 | Seq 2 > Osc 2 | Seq 2 > Sub 1 | Seq 2 > Sub 2 |
| VCO | VCO 1 | VCO 1 Freq | VCO 1 Sub 1 | VCO 1 Sub 2 | VCO 1 Level | VCO 1 Sub 1 Level | VCO 1 Sub 2 Level |
| VCO | VCO 2 | VCO 2 Freq | VCO 2 Sub 1 | VCO 2 Sub 2 | VCO 2 Level | VCO 2 Sub 1 Level | VCO 2 Sub 2 Level |
| VCO | TUNE | VCO 1 Wave | VCO 2 Wave | Fine Tune | Quantize | Seq Oct | Volume |
| MIX | MIX | VCO 1 Level | VCO 1 Sub 1 Level | VCO 1 Sub 2 Level | VCO 2 Level | VCO 2 Sub 1 Level | VCO 2 Sub 2 Level |
| FILTER | FILTER | Cutoff | Resonance | VCF EG Amt | VCF Attack | VCF Decay | EG |
| AMP | AMP | VCA Attack | VCA Decay | Volume | EG | Accent Shape | Accent Depth |

Every parameter is on at least one page. A few are on two, so each tab has what it needs.

On **FILTER** and **AMP**, the attack and decay strips sketch the rise and fall of the envelope.

![The FILTER page](filter.png)

## Good to know

- Edits on the page reach the host as parameter changes, one gesture per drag, so the host can record them and
  saves them with the project.
- Reset, Next and Trigger are buttons: they act once and spring back. A saved project keeps them at rest.
- The page draws only what changed, and asks for a new picture only when one is needed.
