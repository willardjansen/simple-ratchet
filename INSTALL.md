# Simple Ratchet: installing and routing

Splits each MIDI note into a run of repeats, with a curve, a gate, and a record-stop
brake. In Cubase you can set all of it per note.

---

## Install

### Windows

Unzip and put `Simple Ratchet.vst3` in:

```
C:\Program Files\Common Files\VST3\
```

Then rescan plugins in your DAW.

### macOS

The build is universal (Apple Silicon and Intel) and needs macOS 11 or later. It has not
been tested in a DAW on macOS yet. Unzip and put `Simple Ratchet.vst3` in:

```
/Library/Audio/Plug-Ins/VST3/
```

To install for your user only, use the same folders under `~/Library/Audio/Plug-Ins/`.

The build is not signed with a Developer ID or notarised, so macOS blocks a downloaded
copy and your DAW may report it as broken. Clear the quarantine flag once, in Terminal:

```
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/Simple Ratchet.vst3"
```

Then rescan plugins in your DAW.

---

## It's an instrument that emits MIDI, so route it that way

VST3 has no category for plugins that only make MIDI, so Simple Ratchet ships as an
*Instrument*. It outputs silence and sends MIDI. You'll find it under instruments, and it
needs two tracks.

### Cubase / Nuendo (tested in Cubase)

1. Create an instrument track with **Simple Ratchet** on it. Draw or record your part on
   this track.
2. On the synth's track, set **MIDI input** to **Simple Ratchet**.
3. Turn monitoring on for the synth's track.

### Ableton Live (untested)

1. Create a MIDI track with **Simple Ratchet** on it.
2. Create a second MIDI track with your synth. Set its **MIDI From** to the Simple
   Ratchet track, and in the dropdown underneath pick **Simple Ratchet**.
3. Arm the second track, with **Monitor** set to `In` or `Auto`.

Live can't send note lengths or Note Expression, so every note uses the knobs and fills
the **Span** setting.

---

## Controls

| Control | What it does |
| --- | --- |
| **Repeats** | How many notes each note becomes (1–32). |
| **Curve** | 0 splits evenly. Turn it right ("speed up") to bunch the repeats toward the end, or left ("slow down") to bunch them toward the start. |
| **Gate** | How long each repeat sounds, as a share of the gap to the next one. 100% is legato. |
| **Brake** | Record stop. This much of the end of each note slows to a standstill, like a hand on the platter. Great into a drop. |
| **Brake pitch drop** | While braking, sends pitch bend that dives with the record's speed. **Set this to your synth's pitch-bend range.** Use ±24 or ±48 on the synth for a real tape-stop dive. |
| **Span** | How long a note counts as when the host doesn't say (live playing, Ableton). |
| **Fit to note length** | Repeats fill each drawn note's own length (Cubase). Turn it off to always use Span. |

## Per-note control in Cubase

Open the part in the Key Editor and show the **Note Expression** lane. You'll find
**Ratchet Repeats**, **Ratchet Curve**, **Ratchet Gate** and **Ratchet Brake**. Give a
note its own value and only that note changes. Every other note follows the knobs. For
example, set Brake on just the last note before a breakdown.

If something doesn't respond, the bottom of the plugin window shows what Cubase is
sending: note lengths, and how many Note Expression values have arrived.

---

Free and open source under the GNU AGPLv3. Source:
https://github.com/willardjansen/simple-ratchet
