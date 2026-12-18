# Simple Ratchet

A VST3 that splits each MIDI note into a run of repeats, like Bitwig's **Repeats**
operator. You set how many repeats, how they bunch up (the curve) and how long each one
sounds (the gate). In **Cubase** you can set all three **per note** in the Key Editor's
Note Expression lanes.

JUCE 9, AGPLv3. Status: built and passing its headless tests. Tested in Cubase
on macOS, and in Cubase, Bitwig and Ableton Live on Windows.

## Controls

| Control | Range | What it does |
| --- | --- | --- |
| Repeats | 1–32 | How many notes each note becomes. |
| Curve | −1 … +1 | 0 splits evenly. Positive values bunch the repeats toward the end (accelerando, as in Bitwig's 1/11 picture), negative toward the start. |
| Gate | 5–100 % | How much of the gap to the next repeat each repeat sounds for. 100 % is legato. |
| Span | 1/32 … 2/1 | How long a note counts as when the host does not say. |
| Fit to note length | on/off | On: repeats fill each note's own length when the host sends it. Off: always use Span. |
| Brake | 0–100 % | Record stop. The last part of each note (this much of it) slows down to a standstill, like a hand on the platter. Repeats spread out harder and harder as it stops. |
| Brake pitch drop | Off, ±2, ±12, ±24, ±48 | While braking, send pitch bend that falls with the record's speed (half speed = an octave down). **Set this to the synth's bend range.** ±24 or ±48 gives a real tape-stop dive. ±2 just dips. |

The maths: repeat *i* of *N* starts at `start + span · (i/N)^p`, where `p = 2^(−1.5 · curve)`.
With Brake on, those onsets are positions on a "record" that plays at full speed until
the brake, then decelerates at a constant rate to zero at the note end, so repeats keep
their spacing on the record and stretch out in time. The pitch bend is
`12 · log2(speed)` semitones, sent on the newest note's channel. It is re-centred just
before the next note, so the stopped pitch carries into the synth's release. Pitch bend
applies to the whole channel, so a braking note bends anything else sounding on it too.

Each repeat keeps the velocity of the note it came from. Everything that is not a note
(CC, pitch bend, aftertouch) passes straight through.

## Per-note control in Cubase (Note Expression)

The plugin offers four Note Expression types: **Ratchet Repeats**, **Ratchet Curve**,
**Ratchet Gate** and **Ratchet Brake**. Brake on just the last note before a drop gives a
record stop there and nowhere else. Each is a one-shot value per note, read when the note starts. A note
with no value of its own uses the knobs.

1. Load Simple Ratchet on an **instrument track** and draw or record your part on that
   track.
2. On a second instrument track holding the synth, set **MIDI input** to *Simple Ratchet*.
   VST3 has no MIDI-effect category, so this is an instrument that outputs MIDI and
   silence, the same setup as Simple Arp.
3. Open the part in the Key Editor and show the **Note Expression** lane. The four
   Ratchet types should be listed under the plugin. Select a note and set a value.

**What has to be checked in Cubase first:** the editor's bottom panel shows what the
host is actually sending:

- `VST3 events: received`: the patched JUCE hook is running, so note lengths and Note
  Expression can be read. If it says *not received*, only the knobs and Span work.
- `Last note: length sent by host`: Cubase sent the note's length with the note-on, so
  the repeats fill the note you drew. If it says *no length*, the repeats spread over
  **Span** instead. The VST3 spec makes the length optional, so this is the first thing
  to check.
- `Note Expression values received: N`: rises each time a note carrying a Ratchet value
  plays. If the value never changes, Cubase is not sending them. If it changes but notes
  ignore it, the "no note ID" warning tells you why.

## Other hosts

Without Note Expression or note lengths (Ableton Live, Bitwig, Reaper's plain MIDI, the
standalone build) it still works: every note uses the knobs and fills **Span**. Releasing
the key early cuts the run short. Holding it past the span adds nothing more.

- **Ableton Live 12:** put Simple Ratchet on a MIDI track, put the synth on a second
  track, and set the synth track's *MIDI From* to Simple Ratchet's track and output.
  Per-note control is not available in Live.
- **Bitwig:** use its built-in Repeats operator instead.

## Architecture

| File | Role |
| --- | --- |
| `Source/RatchetEngine.*` | The ratchet core. Pure logic, sample-accurate, no allocation. Every repeat time comes from the note's current values when it is due, so a value that arrives after the note-on still applies. |
| `Source/NoteExpressions.*` | The three Note Expression types, their 0..1 value mapping and display strings, and the `INoteExpressionController` the edit controller hands to Cubase. |
| `Source/PluginProcessor.*` | Parameters; captures the raw VST3 event list (`processInputEvents`) and feeds the engine from it, or from JUCE's MidiBuffer when there is no raw list. |
| `Source/PluginEditor.*` | Knobs, a split-note preview, host diagnostics. |
| `patches/` | The JUCE patch. See `patches/README.md`. |
| `Tests/RatchetTest.cpp` | Headless harness: engine timing, overrides, block-size independence, both processor input paths with a fake VST3 event list, the note expression controller. |

## Build

```powershell
.\build.ps1          # configure if needed, build Release, run tests, install
```

The JUCE checkout in `JUCE/` must be tag **9.0.1**, because the patch is written against
it. CMake applies the patch itself, both to a local checkout and to the copy it fetches
when there is none. Applying is idempotent.

## Things that cost time (keep this current)

- JUCE drops `kNoteExpressionValueEvent` and the note-on `length` and `noteId` fields in
  `MidiEventList::toMidiMessage`. Its `VST3ClientExtensions` can add an interface to the
  edit controller (enough to *declare* note expression) but has no way to *receive* the
  events. Hence the patch.
- `INoteExpressionController::iid` is compared via `INLINE_UID`, not the SDK symbol: the
  plugin build does not compile the SDK file that defines it, so using it fails at link.

## Open questions

- Does Cubase fill `NoteOnEvent::length` for notes played from a part? It's an optional
  field, so the diagnostics line will tell.
- Does Cubase list one-shot (`kIsOneShot`) custom types as a single value per note, or
  as a curve that we only read the start of? Either works. It only changes how editing
  them looks.
- Does Cubase send the one-shot value on the same sample as the note-on? The engine
  handles it arriving just before, with, or after the note-on (all covered by tests).
