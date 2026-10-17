# JUCE patch

`juce-vst3-raw-input-events.patch` adds one virtual to `juce::VST3ClientExtensions`:

```cpp
virtual void processInputEvents (Steinberg::Vst::IEventList&) {}
```

The VST3 wrapper calls it from `process()`, after its own MIDI conversion and before
`processBlock()`, on the audio thread. Without it a JUCE plugin cannot see VST3 note
expression events or the note-on `length` and `noteId` fields. JUCE's conversion drops all
of them.

It is written against JUCE **9.0.1**. `CMakeLists.txt` applies it (idempotently) to the
local `JUCE/` checkout or to the fetched copy. If JUCE is upgraded, regenerate it:

```bash
cd JUCE && git diff > ../patches/juce-vst3-raw-input-events.patch
```

and bump `RATCHET_JUCE_TAG`. If JUCE ever ships its own way to read raw VST3 events,
drop the patch.
