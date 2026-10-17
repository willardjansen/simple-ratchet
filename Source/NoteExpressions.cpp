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

#include "NoteExpressions.h"
#include "RatchetEngine.h"
#include "Vst3Includes.h"

#include <cmath>
#include <cstring>

namespace NoteExpressions
{

//==============================================================================
bool isOurs (std::uint32_t typeId) noexcept
{
    return typeId == repeats || typeId == curve || typeId == gate || typeId == brake;
}

int repeatsFromNormalised (double v) noexcept
{
    return 1 + (int) std::lround (juce::jlimit (0.0, 1.0, v) * (RatchetEngine::maxRepeats - 1));
}

double normalisedFromRepeats (int n) noexcept
{
    return (juce::jlimit (1, RatchetEngine::maxRepeats, n) - 1) / (double) (RatchetEngine::maxRepeats - 1);
}

float curveFromNormalised (double v) noexcept   { return (float) (juce::jlimit (0.0, 1.0, v) * 2.0 - 1.0); }
double normalisedFromCurve (float c) noexcept   { return (juce::jlimit (-1.0f, 1.0f, c) + 1.0) * 0.5; }
float gateFromNormalised (double v) noexcept    { return (float) (0.05 + 0.95 * juce::jlimit (0.0, 1.0, v)); }
double normalisedFromGate (float g) noexcept    { return (juce::jlimit (0.05f, 1.0f, g) - 0.05) / 0.95; }
float brakeFromNormalised (double v) noexcept   { return (float) juce::jlimit (0.0, 1.0, v); }
double normalisedFromBrake (float b) noexcept   { return juce::jlimit (0.0f, 1.0f, b); }

juce::String toDisplayString (std::uint32_t typeId, double v)
{
    switch (typeId)
    {
        case repeats: return juce::String (repeatsFromNormalised (v)) + "x";
        case curve:
        {
            const auto c = curveFromNormalised (v);
            return (c > 0.005f ? "+" : "") + juce::String (c, 2);
        }
        case gate:    return juce::String (juce::roundToInt (gateFromNormalised (v) * 100.0f)) + "%";
        case brake:
        {
            const auto b = juce::roundToInt (brakeFromNormalised (v) * 100.0f);
            return b == 0 ? juce::String ("off") : juce::String (b) + "%";
        }
        default:      return {};
    }
}

std::optional<double> fromDisplayString (std::uint32_t typeId, const juce::String& text)
{
    const auto t = text.trim().trimCharactersAtEnd ("x%").trim();

    if (typeId == brake && t.equalsIgnoreCase ("off"))
        return 0.0;

    if (! t.containsAnyOf ("0123456789"))
        return std::nullopt;

    switch (typeId)
    {
        case repeats: return normalisedFromRepeats (t.getIntValue());
        case curve:   return normalisedFromCurve (t.getFloatValue());
        case gate:    return normalisedFromGate (t.getFloatValue() / 100.0f);
        case brake:   return normalisedFromBrake (t.getFloatValue() / 100.0f);
        default:      return std::nullopt;
    }
}

//==============================================================================
namespace
{

void copyToString128 (const juce::String& source, Steinberg::Vst::String128 dest)
{
    int i = 0;

    for (auto c : source)
    {
        if (i >= 127)
            break;

        dest[i++] = (Steinberg::Vst::TChar) c;
    }

    dest[i] = 0;
}

juce::String fromTChars (const Steinberg::Vst::TChar* s)
{
    juce::String result;

    for (int i = 0; s != nullptr && s[i] != 0 && i < 128; ++i)
        result += (juce::juce_wchar) s[i];

    return result;
}

struct TypeDescription
{
    TypeId id;
    const char* title;
    const char* shortTitle;
    double defaultValue;
    int stepCount;
    bool bipolar;
};

// Defaults match the global parameters' defaults, so drawing a fresh expression on a
// note starts from what the note already sounds like.
const TypeDescription descriptions[numTypes] = {
    { repeats, "Ratchet Repeats", "Reps",  (4 - 1) / (double) (RatchetEngine::maxRepeats - 1), RatchetEngine::maxRepeats - 1, false },
    { curve,   "Ratchet Curve",   "Curve", 0.5,                                                  0,                             true  },
    { gate,    "Ratchet Gate",    "Gate",  (0.5 - 0.05) / 0.95,                                  0,                             false },
    { brake,   "Ratchet Brake",   "Brake", 0.0,                                                  0,                             false },
};

/*  Hands Cubase the list of note expression types. Stateless, so one static instance
    serves every plugin instance and reference counting can be a no-op.
*/
class Controller final : public Steinberg::Vst::INoteExpressionController
{
public:
    Steinberg::tresult PLUGIN_API queryInterface (const Steinberg::TUID targetIid, void** obj) override
    {
        return queryEditController (targetIid, obj);
    }

    Steinberg::uint32 PLUGIN_API addRef() override   { return 1; }
    Steinberg::uint32 PLUGIN_API release() override  { return 1; }

    Steinberg::int32 PLUGIN_API getNoteExpressionCount (Steinberg::int32 busIndex, Steinberg::int16) override
    {
        return busIndex == 0 ? numTypes : 0;
    }

    Steinberg::tresult PLUGIN_API getNoteExpressionInfo (Steinberg::int32 busIndex, Steinberg::int16,
                                                         Steinberg::int32 index,
                                                         Steinberg::Vst::NoteExpressionTypeInfo& info) override
    {
        if (busIndex != 0 || ! juce::isPositiveAndBelow (index, numTypes))
            return Steinberg::kInvalidArgument;

        const auto& d = descriptions[index];
        std::memset (&info, 0, sizeof (info));

        info.typeId = d.id;
        copyToString128 (d.title, info.title);
        copyToString128 (d.shortTitle, info.shortTitle);
        copyToString128 ({}, info.units);
        info.unitId = -1;
        info.valueDesc.defaultValue = d.defaultValue;
        info.valueDesc.minimum = 0.0;
        info.valueDesc.maximum = 1.0;
        info.valueDesc.stepCount = d.stepCount;
        info.associatedParameterId = Steinberg::Vst::kNoParamId;

        // One value per note, read at its start: these shape the whole note rather
        // than modulating it over time.
        using Flags = Steinberg::Vst::NoteExpressionTypeInfo;
        info.flags = Flags::kIsOneShot | Flags::kIsAbsolute | (d.bipolar ? Flags::kIsBipolar : 0);

        return Steinberg::kResultOk;
    }

    Steinberg::tresult PLUGIN_API getNoteExpressionStringByValue (Steinberg::int32, Steinberg::int16,
                                                                  Steinberg::Vst::NoteExpressionTypeID id,
                                                                  Steinberg::Vst::NoteExpressionValue value,
                                                                  Steinberg::Vst::String128 string) override
    {
        if (! isOurs (id))
            return Steinberg::kInvalidArgument;

        copyToString128 (toDisplayString (id, value), string);
        return Steinberg::kResultOk;
    }

    Steinberg::tresult PLUGIN_API getNoteExpressionValueByString (Steinberg::int32, Steinberg::int16,
                                                                  Steinberg::Vst::NoteExpressionTypeID id,
                                                                  const Steinberg::Vst::TChar* string,
                                                                  Steinberg::Vst::NoteExpressionValue& value) override
    {
        if (! isOurs (id))
            return Steinberg::kInvalidArgument;

        if (const auto v = fromDisplayString (id, fromTChars (string)))
        {
            value = *v;
            return Steinberg::kResultOk;
        }

        return Steinberg::kResultFalse;
    }
};

Controller controller;

} // namespace

//==============================================================================
std::int32_t queryEditController (const Steinberg::TUID iid, void** obj)
{
    // Spelled out rather than using INoteExpressionController::iid: the plugin build
    // does not compile the SDK translation unit that defines those symbols.
    static const Steinberg::TUID noteExpressionIid = INLINE_UID (0xB7F8F859, 0x41234872, 0x91169581, 0x4F3721A3);

    if (std::memcmp (iid, noteExpressionIid, sizeof (Steinberg::TUID)) == 0)
    {
        *obj = static_cast<Steinberg::Vst::INoteExpressionController*> (&controller);
        return Steinberg::kResultOk;
    }

    *obj = nullptr;
    return Steinberg::kNoInterface;
}

} // namespace NoteExpressions
