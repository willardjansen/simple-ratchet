# Working in this repo

A JUCE 9 VST3 that ratchets MIDI notes, with per-note control through VST3 Note
Expression. Read `README.md` first. It covers the model, Cubase routing, open questions
and the traps already hit.

## Build and test

```powershell
.\build.ps1          # configure if needed, build Release, run tests, install
```

CMake is **not on PATH**. Use `C:\Program Files\CMake\bin\cmake.exe` if invoking it
directly. Generator `Visual Studio 17 2022 -A x64`.

**Run `RatchetTest.exe` after every change to the engine or processor.** A clean compile
is not evidence the ratchet works.

Installing fails while a host has the plugin open. Ask for the host to be closed rather
than retrying. Cubase caches plugin GUIs and categories: remove and re-add (or rescan)
after changes.

## Conventions

- JUCE house style: `juce::` qualified, no `using namespace`, Allman braces, space before
  the argument paren, 4 spaces.
- Keep `juce_recommended_warning_flags` clean.
- Audio-thread code allocates nothing. The editor reads processor state through atomics
  only.
- VST3 SDK headers go through `Source/Vst3Includes.h`, from `.cpp` files only. Use only
  interface headers. Never reference an SDK `iid` symbol (see README).
- Tests set every parameter they depend on explicitly.

## Invariants: do not "simplify" these away

- **The engine is lazy.** Repeat onsets and ends are computed from the voice's *current*
  values at the moment they are due, never cached at note-on. Cubase can send a note's
  expression value on the same sample as the note-on (or later), and caching breaks that.
  The tests in `testOverrideAfterNoteOn` pin it.
- **The bend is re-centred at the next note-on, not at note end**, so the stopped pitch
  rings through the synth's release. Resetting at note-off makes the tail jump back up.
- **In the raw-event path, notes come only from the raw list.** JUCE has already copied
  the same notes into the MidiBuffer. Taking notes from both doubles every note.
- Note expression type IDs (`100000`–`100003`) are stored in users' Cubase projects.
  Never renumber them. Changing a value mapping in `NoteExpressions.cpp` changes how
  every drawn value plays back. Call that out.
- `AudioParameterChoice` lists (Span, Pitch drop) must not change order. Add items only at the end, or
  rename the parameter ID.
- Ships as `IS_SYNTH` with a silent bus. Do not set `IS_MIDI_EFFECT`: VST3 has no MIDI
  effect category, and the plugin would load as an audio effect that never receives
  notes.
- The JUCE checkout must match `RATCHET_JUCE_TAG` or the patch will not apply.
