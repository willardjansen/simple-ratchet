## Simple Ratchet 0.1.1

The first macOS build. The plugin itself is unchanged from 0.1.0, so on Windows there is no
need to update.

- **macOS download**, VST3, universal (Apple Silicon and Intel), for macOS 11 or later.
  It is not notarised, so you need to clear the quarantine flag once: see `INSTALL.md`.

## Simple Ratchet 0.1.0

The first release: a VST3 that splits each MIDI note into a run of repeats, in the spirit
of Bitwig's Repeats operator, with a record-stop brake for build-ups into a drop.

- **Repeats, Curve, Gate.** Turn one note into 1–32 repeats that can speed up, slow down,
  or stay even.
- **Brake.** The end of the note slows to a standstill like a hand on a record, with an
  optional pitch-bend dive that follows the record's speed.
- **Per-note control in Cubase.** Ratchet Repeats, Curve, Gate and Brake appear as Note
  Expression types in the Key Editor, and the repeats fill each note's own length.

**Windows and macOS** (universal). The macOS build has not been
tested in a DAW yet. **Tested in Cubase on Windows.** Ableton Live should work with the knobs
(no per-note control there) but is untested. See `INSTALL.md` in the download for setup.
