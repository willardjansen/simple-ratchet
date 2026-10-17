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

#include <juce_core/juce_core.h>

#include <cstdint>
#include <optional>

namespace Steinberg
{
    using TUID = char[16];
}

//==============================================================================
/** The per-note controls this plugin offers through VST3 Note Expression.

    The host stores and sends normalised 0..1 values; these functions are the single
    place that maps them to repeats, curve and gate. Keep this header free of VST3 SDK
    includes so the processor header stays clean.
*/
namespace NoteExpressions
{
    // Steinberg::Vst::kCustomStart is 100000. Changing these orphans every note
    // expression users have drawn, so never renumber.
    enum TypeId : std::uint32_t
    {
        repeats = 100000,
        curve   = 100001,
        gate    = 100002,
        brake   = 100003
    };

    constexpr int numTypes = 4;

    bool isOurs (std::uint32_t typeId) noexcept;

    int    repeatsFromNormalised (double) noexcept;
    double normalisedFromRepeats (int) noexcept;
    float  curveFromNormalised (double) noexcept;
    double normalisedFromCurve (float) noexcept;
    float  gateFromNormalised (double) noexcept;
    double normalisedFromGate (float) noexcept;
    float  brakeFromNormalised (double) noexcept;
    double normalisedFromBrake (float) noexcept;

    juce::String toDisplayString (std::uint32_t typeId, double normalised);
    std::optional<double> fromDisplayString (std::uint32_t typeId, const juce::String&);

    /** For VST3ClientExtensions::queryIEditController: hands out the
        INoteExpressionController when asked for it. */
    std::int32_t queryEditController (const Steinberg::TUID iid, void** obj);
}
