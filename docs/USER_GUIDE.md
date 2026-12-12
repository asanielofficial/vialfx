# VialFX user guide

A tour of the interface with screenshots. For the complete feature list, see the [README](../README.md).

## The window

![The VOICE tab](images/voice-tab.png)

The four tabs at the top are **VOICE** (inputs, filters, modulators), **EFFECTS** (the effects rack),
**MATRIX** (the modulation table) and **ADVANCED** (global settings). The centre shows the preset name with
previous and next arrows, undo and redo, Save, and a menu button. The right side (envelopes, LFOs, random LFOs,
MIDI sources, voice settings) and the macros on the left are visible on every tab.

On the VOICE tab, the **INPUT** panel is the track's audio and **SIDECHAIN** is the second input (off until you
switch it on). Each has level and pan, a live spectrum display, two knobs with mode menus (the left one is the
spectral mode, the right one the distortion warp), and a destination menu under the display that sends the
lane to Filter 1, Filter 2, both, the effects rack, or straight to the output. Below them are the two filters.

## Spectral modes and warps

![The spectral mode menu](images/spectral-modes.png)

Click the left mode menu under an input to pick a spectral mode: Formant Scale, Harmonic and Inharmonic
Stretch, Smear, Random Amplitudes, Low Pass, High Pass, Phase Disperse, Shepard Tone, Spectral Time Skew,
Spectral Gate, Spectral Filter, Spectral Phaser, Spectral Flanger, Vocode and Spectral Table. The knob above the
menu sets the amount, and it can be modulated. A pencil icon appears on modes with a drawable curve. Spectral
modes add latency (the FFT size), which is reported to your host. The right menu holds the distortion warps
(Sync, Formant, Quantize, Bend, Squeeze, Pulse, Distort Table, and FM and RM on the main input).

## The effects rack

![The effects tab](images/effects-rack.png)

The EFFECTS tab lists the chain in the left panel and shows each effect in full on the right. Drag rows to
reorder them, click one to scroll to it, use the dot at the top left of an effect to switch it on or off, and
right-click an effect for Duplicate, Minimize or Remove.

![The Add Effect menu](images/add-effect-menu.png)

**ADD EFFECT** offers seventeen effect types and Parallel Split. You can add up to 32 copies of each type.

### Parallel Split and FX Bins

![Parallel Split](images/parallel-split.png)

A Parallel Split runs any number of paths side by side. Pick a path with the numbered buttons, add one with the
**+** button, and drag effects into the path from the list on the left. Each path has level, pan, mute and solo,
and the split has an overall mix. To group effects instead, select two or more rows and choose the bin option from
the button or the right-click menu; bins and splits can nest inside each other.

## The Resonator

![The Resonator and its settings panel](images/resonator-settings.png)

The Resonator rings the incoming audio at the notes you play, so it needs MIDI notes sent to the plug-in (set
**Key Track** to MIDI). Choose a style (Comb, Modal, String or Formant), the number of voices, and shape the
ring with Tune, Fine, Resonance, Damping, Stretch, Color and Mix. The Slide and Pressure knobs choose how much
MPE slide (CC74) and pressure act.

The cogwheel at the top right of the display opens the **Resonator settings** panel below the effect:

- **Tuning:** 12-TET, or the scale file you loaded from the preset menu (**Load Tuning File**) for microtonal tuning.
- **MPE:** switches MPE handling for this Resonator on (per-note pitch bend, slide and pressure) with its **Bend range**.
- **Slide target / Pressure target:** what those gestures control.
- **A4 pitch** and **Glide:** the tuning reference and how fast notes slide to the next pitch.

Every copy of the Resonator has its own settings and follows the same incoming MIDI.

## Ultracomb

![Ultracomb](images/ultracomb.png)

Ultracomb stacks a flanger, a phaser and a frequency shifter in series, so the comb of notches they make keeps
sliding across the spectrum without an LFO. The display shows the frequency response and animates (slowed down)
when **Speed** is not zero.

- **Flanging** and **Chaos** (0 to 2.5 s): the delay of the wet path and of the dry path. Short values (about
  1 to 20 ms) give the comb; the difference between the two detunes it.
- **Phasing:** the phaser. Raising it lowers the all-pass centre frequency and widens it (nine notches); at 0 it
  does nothing.
- **Speed** (-30 to +30 Hz): shifts the wet path's frequency. This is what moves the notches; at 0 the pattern stands still.
- **Multiplier** (1 to 8): how many times the chain runs in series. A fraction blends the last stage in.
- **Strength:** the dry/wet mix.
- **Low Cut** and **High Cut:** only the band between them is processed; the bass and the air pass through unchanged.

The default settings leave the sound unchanged. Try Flanging around 1 to 5 ms with a Speed of +2 to +10 Hz and a
Multiplier of 3 or more. High Multiplier values with long delays use more memory and CPU.

## Modulation

Drag a modulation source (an LFO, envelope, random, macro or MIDI source) from its tab or name onto any knob.
A ring on the knob shows the amount; drag it to change it.

![The modulation matrix](images/modulation-matrix.png)

The **MATRIX** tab lists every connection: the source, bipolar and stereo switches, a remap curve, the amount
and the destination. You can also add connections here with the source and destination menus, which are
searchable: open a menu and start typing.

To expose a parameter to your host, right-click it and choose **Host Automation Slot**. VialFX offers 64
slots plus bypass.

## Presets, tuning and skins

![The menu next to the preset name](images/preset-menu.png)

The menu button next to the preset name has Browse Presets, Save Preset, Open External Preset, Export Preset, Import and
Export Bank, Initialize Preset and Load Tuning File. Presets are `.vialfx` files.

## Advanced

![The ADVANCED tab](images/advanced-tab.png)

- **Oversampling:** 1x to 8x; 2x is recommended.
- **FFT size:** 256 to 32768. Larger sizes resolve finer detail but add latency, shown under the buttons.
- **Voice, tuning and MPE:** note priority, voice override, the tuning file, a global MPE switch, tune and transpose.
- **Display and skin:** frequency units, and the skin selector.

---

*These images are captured automatically from the real plug-in, see [screenshots/README.md](screenshots/README.md).*
