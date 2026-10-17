/*
    Simple Ratchet -- splits each MIDI note into a run of repeats.
    Copyright (C) 2026 Willard Jansen

    This program is free software: you can redistribute it and/or modify it under the
    terms of the GNU Affero General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later version.

    This program is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
    PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.

    You should have received a copy of the GNU Affero General Public License along with
    this program. If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cstdint>

//==============================================================================
/** The ratchet core: turns each incoming note into N repeats spread over its span.

    A note's span is its length when the host says what that is (Cubase sends it
    with every note it plays from a part), otherwise the fallback span. Repeat i of N
    starts at

        start + span * (i / N) ^ p,    p = 2 ^ (-1.5 * curve)

    so curve 0 is an even split, positive curves bunch the repeats toward the end
    (an accelerando) and negative curves toward the start. Each repeat sounds for
    `gate` of the gap to the next one.

    Brake is a record stop. Those onsets are positions on the "record", and the
    record plays at full speed until the last `brake` fraction of the note, then
    decelerates at a constant rate to a standstill at the note's end. Repeats keep
    their spacing on the record, so in time they spread out harder and harder as it
    stops. With a bend range set, pitch bend follows the speed (12 * log2 (speed)
    semitones) on the newest note's channel; it is re-centred just before the next
    note-on, so the stopped pitch carries into the release.

    Repeats, curve, gate and brake can be overridden per note (VST3 Note Expression).
    Everything is evaluated lazily from the note's current values, so an override that
    arrives after the note-on still shapes every repeat that has not finished yet.

    Audio-thread only. Allocates nothing.
*/
class RatchetEngine
{
public:
    static constexpr int maxRepeats = 32;
    static constexpr int maxVoices = 64;

    struct Settings
    {
        int repeats = 4;
        float curve = 0.0f;                 // -1 .. 1
        float gate = 0.5f;                  // 0.05 .. 1
        double fallbackSpanSamples = 0.0;   // used when the host gives no note length
        bool fitToNoteLength = true;        // false: always use the fallback span
        float brake = 0.0f;                 // 0 .. 1, the fraction of the note spent stopping
        int bendRangeSemitones = 0;         // the synth's bend range; 0 = no pitch drop
    };

    /** Per-note override slots, matching the note expression types. */
    enum class Override { repeats = 0, curve, gate, brake };
    static constexpr int numOverrides = 4;

    /** Where in the span repeat `index` of `count` starts, 0..1, before braking.
        index == count is 1. */
    static double onsetFraction (int index, int count, float curve) noexcept;

    /** Maps a position on the record (0..1) to when, as a fraction of the note, the
        braking record reaches it. Identity when brake is 0; 1 maps to 1. */
    static double brakeTime (double position, float brake) noexcept;

    /** The record's speed (1 = full) at `time` (0..1 of the note). */
    static double brakeSpeed (double time, float brake) noexcept;

    /** Where repeat `index` of `count` starts with curve and brake applied, 0..1. */
    static double repeatStart (int index, int count, float curve, float brake) noexcept
    {
        return brakeTime (onsetFraction (index, count, curve), brake);
    }

    /** The 14-bit pitch-bend value for a record at `speed`, for a synth whose bend
        range is `rangeSemitones`. */
    static int bendForSpeed (double speed, int rangeSemitones) noexcept;

    //==============================================================================
    void setSettings (const Settings& s) noexcept  { settings = s; }
    const Settings& getSettings() const noexcept   { return settings; }

    /** Starts a block of `numSamples`. Events must then be fed in time order. */
    void beginBlock (int numSamples) noexcept;

    /** `lengthSamples` <= 0 means the host did not say how long the note is.
        `noteId` is the host's note ID, or -1. */
    void noteOn (int offset, int channel, int pitch, float velocity, int noteId,
                 int lengthSamples, juce::MidiBuffer& out);

    void noteOff (int offset, int channel, int pitch, int noteId, juce::MidiBuffer& out);

    /** Sets a per-note override, matched by note ID. An override for a note ID that has
        not arrived yet is held until the end of the block, in case the host sent it
        just ahead of its note-on. */
    void setOverride (int offset, int noteId, Override which, float value, juce::MidiBuffer& out);

    /** Renders whatever is left of the block. */
    void endBlock (juce::MidiBuffer& out);

    /** Ends every sounding repeat at `offset` and forgets all notes. */
    void allNotesOff (int offset, juce::MidiBuffer& out);

    /** Forgets everything without emitting anything. */
    void reset() noexcept;

    //==============================================================================
    /** For the editor's diagnostics: what the last note-on carried. */
    struct LastNote
    {
        bool any = false;
        bool hadLength = false;
        bool hadNoteId = false;
        int repeats = 0;
        float curve = 0.0f;
        float gate = 0.0f;
        float brake = 0.0f;
    };

    LastNote getLastNote() const noexcept  { return lastNote; }

private:
    static constexpr float noOverride = -1000.0f;

    struct Voice
    {
        bool active = false;
        int channel = 1;
        int pitch = 0;
        int noteId = -1;
        juce::uint8 velocity = 100;
        std::int64_t start = 0;
        std::int64_t span = 1;
        std::array<float, numOverrides> overrides { noOverride, noOverride, noOverride, noOverride };

        int nextRepeat = 0;     // the next repeat to start
        int soundingRepeat = -1; // the repeat whose note is on, or -1
        std::int64_t serial = 0; // for voice stealing
    };

    struct PendingOverride
    {
        int noteId = -1;
        Override which = Override::repeats;
        float value = 0.0f;
    };

    int repeatsFor (const Voice&) const noexcept;
    float curveFor (const Voice&) const noexcept;
    float gateFor (const Voice&) const noexcept;
    float brakeFor (const Voice&) const noexcept;
    std::int64_t onsetTime (const Voice&, int index) const noexcept;
    std::int64_t endTime (const Voice&, int index) const noexcept;

    void renderTo (int offset, juce::MidiBuffer& out);
    void renderBend (std::int64_t until, juce::MidiBuffer& out);
    void centreBend (std::int64_t at, juce::MidiBuffer& out);
    void renderVoice (Voice&, std::int64_t until, juce::MidiBuffer& out);
    void stopVoice (Voice&, std::int64_t at, juce::MidiBuffer& out);
    void emit (const juce::MidiMessage&, std::int64_t at, juce::MidiBuffer& out);
    Voice* findVoice (int channel, int pitch, int noteId) noexcept;
    Voice* findVoiceById (int noteId) noexcept;
    Voice& allocateVoice (std::int64_t at, juce::MidiBuffer& out);

    Settings settings;
    std::array<Voice, maxVoices> voices;
    std::array<PendingOverride, 32> pending;
    int numPending = 0;

    std::int64_t blockStart = 0;   // absolute sample of the current block's first sample
    int blockLength = 0;
    std::int64_t renderedUntil = 0; // absolute; everything before this has been emitted
    std::int64_t nextSerial = 0;

    // Pitch bend for the brake. bendSent is the last value emitted; 8192 is centre.
    static constexpr int bendCentre = 8192;
    static constexpr std::int64_t bendInterval = 64;   // samples between bend updates
    int bendSent = bendCentre;
    int bendChannel = 1;

    LastNote lastNote;
};
