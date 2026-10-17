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

#include "RatchetEngine.h"

#include <cmath>

//==============================================================================
double RatchetEngine::onsetFraction (int index, int count, float curve) noexcept
{
    if (count <= 0 || index <= 0)
        return 0.0;

    if (index >= count)
        return 1.0;

    const auto exponent = std::pow (2.0, -1.5 * (double) juce::jlimit (-1.0f, 1.0f, curve));
    return std::pow ((double) index / (double) count, exponent);
}

double RatchetEngine::brakeTime (double position, float brake) noexcept
{
    const auto b = (double) juce::jlimit (0.0f, 1.0f, brake);
    position = juce::jlimit (0.0, 1.0, position);

    if (b < 1.0e-4)
        return position;

    // Full speed for (1 - b) of the note, then constant deceleration to zero over b.
    // The record covers 1 - b/2 in all; position is a fraction of that.
    const auto distance = position * (1.0 - 0.5 * b);
    const auto cruise = 1.0 - b;

    if (distance <= cruise)
        return distance;

    // s = tau - tau^2 / (2b), solved for tau.
    const auto s = distance - cruise;
    const auto tau = b * (1.0 - std::sqrt (juce::jmax (0.0, 1.0 - 2.0 * s / b)));
    return cruise + tau;
}

double RatchetEngine::brakeSpeed (double time, float brake) noexcept
{
    const auto b = (double) juce::jlimit (0.0f, 1.0f, brake);

    if (b < 1.0e-4 || time <= 1.0 - b)
        return 1.0;

    return juce::jlimit (0.0, 1.0, 1.0 - (time - (1.0 - b)) / b);
}

int RatchetEngine::bendForSpeed (double speed, int rangeSemitones) noexcept
{
    if (rangeSemitones <= 0 || speed >= 1.0)
        return bendCentre;

    const auto semitones = juce::jmax ((double) -rangeSemitones, 12.0 * std::log2 (juce::jmax (speed, 1.0e-6)));
    return juce::jlimit (0, 16383, (int) std::lround (bendCentre + semitones / rangeSemitones * bendCentre));
}

//==============================================================================
int RatchetEngine::repeatsFor (const Voice& v) const noexcept
{
    const auto o = v.overrides[(size_t) Override::repeats];
    const auto n = o != noOverride ? (int) o : settings.repeats;
    return juce::jlimit (1, maxRepeats, n);
}

float RatchetEngine::curveFor (const Voice& v) const noexcept
{
    const auto o = v.overrides[(size_t) Override::curve];
    return juce::jlimit (-1.0f, 1.0f, o != noOverride ? o : settings.curve);
}

float RatchetEngine::gateFor (const Voice& v) const noexcept
{
    const auto o = v.overrides[(size_t) Override::gate];
    return juce::jlimit (0.05f, 1.0f, o != noOverride ? o : settings.gate);
}

float RatchetEngine::brakeFor (const Voice& v) const noexcept
{
    const auto o = v.overrides[(size_t) Override::brake];
    return juce::jlimit (0.0f, 1.0f, o != noOverride ? o : settings.brake);
}

std::int64_t RatchetEngine::onsetTime (const Voice& v, int index) const noexcept
{
    const auto fraction = repeatStart (index, repeatsFor (v), curveFor (v), brakeFor (v));
    return v.start + (std::int64_t) std::llround ((double) v.span * fraction);
}

std::int64_t RatchetEngine::endTime (const Voice& v, int index) const noexcept
{
    const auto on = onsetTime (v, index);
    const auto next = onsetTime (v, index + 1);
    const auto gap = next - on;

    if (gap <= 0)
        return on;

    const auto gate = gateFor (v);

    // Full gate is legato: the off lands on the same sample as the next on, and is
    // emitted first.
    if (gate >= 0.999f)
        return next;

    const auto length = juce::jmax ((std::int64_t) 1, (std::int64_t) std::llround ((double) gap * gate));
    return juce::jmin (on + length, next);
}

//==============================================================================
void RatchetEngine::beginBlock (int numSamples) noexcept
{
    blockLength = juce::jmax (0, numSamples);
    renderedUntil = blockStart;
}

void RatchetEngine::endBlock (juce::MidiBuffer& out)
{
    renderTo (blockLength, out);
    blockStart += blockLength;
    renderedUntil = blockStart;
    numPending = 0;

    // Refresh the diagnostics from the newest voice, so an override that arrived after
    // its note-on is reflected.
    const Voice* newest = nullptr;

    for (auto& v : voices)
        if (v.active && (newest == nullptr || v.serial > newest->serial))
            newest = &v;

    if (newest != nullptr && newest->serial == nextSerial - 1)
    {
        lastNote.repeats = repeatsFor (*newest);
        lastNote.curve = curveFor (*newest);
        lastNote.gate = gateFor (*newest);
        lastNote.brake = brakeFor (*newest);
    }
}

void RatchetEngine::noteOn (int offset, int channel, int pitch, float velocity, int noteId,
                            int lengthSamples, juce::MidiBuffer& out)
{
    renderTo (offset, out);

    const auto now = blockStart + offset;

    // Re-centre the bend left by a braked note before anything new sounds.
    centreBend (now, out);

    auto& v = allocateVoice (now, out);

    v = Voice{};
    v.active = true;
    v.channel = juce::jlimit (1, 16, channel);
    v.pitch = juce::jlimit (0, 127, pitch);
    v.noteId = noteId;
    v.velocity = (juce::uint8) juce::jlimit (1, 127, (int) std::lround (velocity * 127.0f));
    v.start = now;
    v.serial = nextSerial++;

    const auto hasLength = lengthSamples > 0;
    const auto span = (settings.fitToNoteLength && hasLength) ? (double) lengthSamples
                                                              : settings.fallbackSpanSamples;
    v.span = juce::jmax ((std::int64_t) 1, (std::int64_t) std::llround (span));

    if (noteId >= 0)
    {
        for (int i = 0; i < numPending;)
        {
            if (pending[(size_t) i].noteId == noteId)
            {
                v.overrides[(size_t) pending[(size_t) i].which] = pending[(size_t) i].value;
                pending[(size_t) i] = pending[(size_t) --numPending];
            }
            else
            {
                ++i;
            }
        }
    }

    lastNote.any = true;
    lastNote.hadLength = hasLength;
    lastNote.hadNoteId = noteId >= 0;
    lastNote.repeats = repeatsFor (v);
    lastNote.curve = curveFor (v);
    lastNote.gate = gateFor (v);
    lastNote.brake = brakeFor (v);
}

void RatchetEngine::noteOff (int offset, int channel, int pitch, int noteId, juce::MidiBuffer& out)
{
    renderTo (offset, out);

    if (auto* v = findVoice (channel, pitch, noteId))
        stopVoice (*v, blockStart + offset, out);
}

void RatchetEngine::setOverride (int offset, int noteId, Override which, float value,
                                 juce::MidiBuffer& out)
{
    renderTo (offset, out);

    if (auto* v = findVoiceById (noteId))
    {
        v->overrides[(size_t) which] = value;
        return;
    }

    if (noteId >= 0 && numPending < (int) pending.size())
        pending[(size_t) numPending++] = { noteId, which, value };
}

void RatchetEngine::allNotesOff (int offset, juce::MidiBuffer& out)
{
    renderTo (offset, out);

    for (auto& v : voices)
        if (v.active)
            stopVoice (v, blockStart + offset, out);

    numPending = 0;
    centreBend (blockStart + offset, out);
}

void RatchetEngine::reset() noexcept
{
    for (auto& v : voices)
        v.active = false;

    numPending = 0;
    bendSent = bendCentre;
}

//==============================================================================
void RatchetEngine::renderTo (int offset, juce::MidiBuffer& out)
{
    const auto until = blockStart + juce::jlimit (0, blockLength, offset);

    if (until <= renderedUntil)
        return;

    renderBend (until, out);

    for (auto& v : voices)
        if (v.active)
            renderVoice (v, until, out);

    renderedUntil = until;
}

// The brake's pitch drop over [renderedUntil, until), following the newest note. Runs
// before the voices render, so it sees the notes as they were at the segment start.
void RatchetEngine::renderBend (std::int64_t until, juce::MidiBuffer& out)
{
    const auto range = settings.bendRangeSemitones;

    if (range <= 0)
    {
        centreBend (renderedUntil, out);   // switched off mid-brake
        return;
    }

    const Voice* owner = nullptr;

    for (auto& v : voices)
        if (v.active && (owner == nullptr || v.serial > owner->serial))
            owner = &v;

    if (owner == nullptr)
        return;

    const auto brake = brakeFor (*owner);

    if (brake <= 0.0f)
        return;

    if (bendSent != bendCentre && bendChannel != owner->channel)
        centreBend (renderedUntil, out);

    // On a fixed grid of absolute samples, so block size cannot change the output.
    auto t = ((renderedUntil + bendInterval - 1) / bendInterval) * bendInterval;

    for (; t < until; t += bendInterval)
    {
        const auto time = (double) (t - owner->start) / (double) owner->span;

        if (time < 0.0)
            continue;

        const auto value = bendForSpeed (brakeSpeed (juce::jmin (time, 1.0), brake), range);

        if (value != bendSent)
        {
            emit (juce::MidiMessage::pitchWheel (owner->channel, value), t, out);
            bendSent = value;
            bendChannel = owner->channel;
        }
    }
}

void RatchetEngine::centreBend (std::int64_t at, juce::MidiBuffer& out)
{
    if (bendSent == bendCentre)
        return;

    emit (juce::MidiMessage::pitchWheel (bendChannel, bendCentre), at, out);
    bendSent = bendCentre;
}

// Emits everything this voice does in [renderedUntil, until).
void RatchetEngine::renderVoice (Voice& v, std::int64_t until, juce::MidiBuffer& out)
{
    const auto from = renderedUntil;

    while (v.active)
    {
        if (v.soundingRepeat >= 0)
        {
            // An override can pull the end into the past; it then ends right away.
            const auto end = juce::jmax (from, endTime (v, v.soundingRepeat));

            if (end >= until)
                return;

            emit (juce::MidiMessage::noteOff (v.channel, v.pitch), end, out);
            v.soundingRepeat = -1;
            continue;
        }

        if (v.nextRepeat >= repeatsFor (v))
        {
            v.active = false;
            return;
        }

        const auto on = onsetTime (v, v.nextRepeat);

        // A repeat whose start has already passed (the count went up mid-note) is
        // skipped rather than fired late in a burst.
        if (on < from)
        {
            ++v.nextRepeat;
            continue;
        }

        if (on >= until)
            return;

        const auto index = v.nextRepeat++;

        // Strong curves with many repeats can round two onsets onto one sample; that
        // repeat has no length, so it is dropped.
        if (endTime (v, index) <= on)
            continue;

        emit (juce::MidiMessage::noteOn (v.channel, v.pitch, v.velocity), on, out);
        v.soundingRepeat = index;
    }
}

void RatchetEngine::stopVoice (Voice& v, std::int64_t at, juce::MidiBuffer& out)
{
    if (v.soundingRepeat >= 0)
        emit (juce::MidiMessage::noteOff (v.channel, v.pitch), at, out);

    v.soundingRepeat = -1;
    v.active = false;
}

void RatchetEngine::emit (const juce::MidiMessage& m, std::int64_t at, juce::MidiBuffer& out)
{
    jassert (at >= blockStart && at <= blockStart + blockLength);
    out.addEvent (m, (int) juce::jlimit ((std::int64_t) 0, (std::int64_t) juce::jmax (0, blockLength - 1),
                                         at - blockStart));
}

RatchetEngine::Voice* RatchetEngine::findVoice (int channel, int pitch, int noteId) noexcept
{
    if (noteId >= 0)
        if (auto* v = findVoiceById (noteId))
            return v;

    Voice* oldest = nullptr;

    for (auto& v : voices)
        if (v.active && v.channel == channel && v.pitch == pitch
            && (oldest == nullptr || v.serial < oldest->serial))
            oldest = &v;

    return oldest;
}

RatchetEngine::Voice* RatchetEngine::findVoiceById (int noteId) noexcept
{
    if (noteId < 0)
        return nullptr;

    for (auto& v : voices)
        if (v.active && v.noteId == noteId)
            return &v;

    return nullptr;
}

RatchetEngine::Voice& RatchetEngine::allocateVoice (std::int64_t at, juce::MidiBuffer& out)
{
    Voice* oldest = nullptr;

    for (auto& v : voices)
    {
        if (! v.active)
            return v;

        if (oldest == nullptr || v.serial < oldest->serial)
            oldest = &v;
    }

    stopVoice (*oldest, at, out);
    return *oldest;
}
