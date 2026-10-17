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

/*
    Headless harness: drives the engine directly, and the processor through both of its
    input paths -- the raw VST3 event list (what Cubase gives the patched wrapper) and
    plain MIDI (every other host). Run the RatchetTest target; exit code 0 == pass.
*/

#include "../Source/PluginProcessor.h"
#include "../Source/NoteExpressions.h"
#include "../Source/RatchetEngine.h"
#include "../Source/Vst3Includes.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <functional>
#include <iostream>
#include <map>
#include <vector>

//==============================================================================
namespace
{

constexpr double testSampleRate = 48000.0;
constexpr int blockSize = 512;

int failures = 0;

void check (bool condition, const juce::String& what)
{
    std::cout << (condition ? "  [ok]   " : "  [FAIL] ") << what << std::endl;

    if (! condition)
        ++failures;
}

struct Out
{
    long long sample = 0;
    bool isOn = false;
    int note = 0;
    int velocity = 0;
};

std::vector<Out> collect (const juce::MidiBuffer& buffer, long long blockStart)
{
    std::vector<Out> result;

    for (const auto meta : buffer)
    {
        const auto m = meta.getMessage();

        if (m.isNoteOnOrOff())
            result.push_back ({ blockStart + meta.samplePosition, m.isNoteOn(), m.getNoteNumber(), m.getVelocity() });
    }

    return result;
}

std::vector<long long> onTimes (const std::vector<Out>& events, int note = -1)
{
    std::vector<long long> t;

    for (const auto& e : events)
        if (e.isOn && (note < 0 || e.note == note))
            t.push_back (e.sample);

    return t;
}

std::vector<long long> offTimes (const std::vector<Out>& events, int note = -1)
{
    std::vector<long long> t;

    for (const auto& e : events)
        if (! e.isOn && (note < 0 || e.note == note))
            t.push_back (e.sample);

    return t;
}

/** Every note-on is followed by its note-off before the next on of that pitch, and
    nothing is left hanging. */
bool balanced (const std::vector<Out>& events)
{
    std::map<int, int> depth;

    for (const auto& e : events)
    {
        auto& d = depth[e.note];
        d += e.isOn ? 1 : -1;

        if (d < 0 || d > 1)
            return false;
    }

    for (const auto& [note, d] : depth)
        if (d != 0)
            return false;

    return true;
}

//==============================================================================
/** Runs the engine over [0, totalSamples) in fixed blocks, firing each scheduled
    action at its absolute sample. */
struct EngineRun
{
    struct Action
    {
        long long at;
        std::function<void (RatchetEngine&, int offset, juce::MidiBuffer&)> fn;
    };

    std::vector<Action> actions;
    std::vector<std::pair<long long, int>> bends;      // (sample, value)
    std::vector<std::pair<long long, int>> sequence;   // bends and note-ons (-1), in emitted order

    void at (long long sample, std::function<void (RatchetEngine&, int, juce::MidiBuffer&)> fn)
    {
        actions.push_back ({ sample, std::move (fn) });
    }

    std::vector<Out> run (RatchetEngine& engine, long long totalSamples, int block = blockSize)
    {
        std::stable_sort (actions.begin(), actions.end(), [] (auto& a, auto& b) { return a.at < b.at; });

        std::vector<Out> result;
        size_t next = 0;

        for (long long start = 0; start < totalSamples; start += block)
        {
            const auto n = (int) std::min ((long long) block, totalSamples - start);
            juce::MidiBuffer out;
            engine.beginBlock (n);

            while (next < actions.size() && actions[next].at < start + n)
            {
                actions[next].fn (engine, (int) (actions[next].at - start), out);
                ++next;
            }

            engine.endBlock (out);

            for (const auto meta : out)
            {
                const auto m = meta.getMessage();

                if (m.isPitchWheel())
                    bends.push_back ({ start + meta.samplePosition, m.getPitchWheelValue() });

                if (m.isPitchWheel() || m.isNoteOn())
                    sequence.push_back ({ start + meta.samplePosition, m.isNoteOn() ? -1 : m.getPitchWheelValue() });
            }

            for (auto& e : collect (out, start))
                result.push_back (e);
        }

        return result;
    }
};

RatchetEngine::Settings settings (int repeats, float curve, float gate, double span = 24000.0, bool fit = true,
                                  float brake = 0.0f, int bendRange = 0)
{
    RatchetEngine::Settings s;
    s.repeats = repeats;
    s.curve = curve;
    s.gate = gate;
    s.fallbackSpanSamples = span;
    s.fitToNoteLength = fit;
    s.brake = brake;
    s.bendRangeSemitones = bendRange;
    return s;
}

auto noteOn (int pitch, int length, int noteId = -1, float velocity = 0.8f)
{
    return [=] (RatchetEngine& e, int offset, juce::MidiBuffer& out)
    {
        e.noteOn (offset, 1, pitch, velocity, noteId, length, out);
    };
}

auto noteOff (int pitch, int noteId = -1)
{
    return [=] (RatchetEngine& e, int offset, juce::MidiBuffer& out)
    {
        e.noteOff (offset, 1, pitch, noteId, out);
    };
}

auto override (int noteId, RatchetEngine::Override which, float value)
{
    return [=] (RatchetEngine& e, int offset, juce::MidiBuffer& out)
    {
        e.setOverride (offset, noteId, which, value, out);
    };
}

//==============================================================================
void testOnsetCurve()
{
    std::cout << "onset curve" << std::endl;

    check (RatchetEngine::onsetFraction (0, 4, 0.0f) == 0.0, "first repeat starts at the note start");
    check (RatchetEngine::onsetFraction (4, 4, 0.7f) == 1.0, "the end of the last repeat is the note end");
    check (std::abs (RatchetEngine::onsetFraction (1, 4, 0.0f) - 0.25) < 1e-9
               && std::abs (RatchetEngine::onsetFraction (3, 4, 0.0f) - 0.75) < 1e-9,
           "curve 0 is an even split");

    auto gaps = [] (float curve)
    {
        std::vector<double> g;
        for (int i = 0; i < 11; ++i)
            g.push_back (RatchetEngine::onsetFraction (i + 1, 11, curve) - RatchetEngine::onsetFraction (i, 11, curve));
        return g;
    };

    const auto acc = gaps (0.8f);
    const auto dec = gaps (-0.8f);
    check (std::is_sorted (acc.rbegin(), acc.rend()) && acc.front() > acc.back(),
           "positive curve: repeats get closer together (accelerando)");
    check (std::is_sorted (dec.begin(), dec.end()) && dec.front() < dec.back(),
           "negative curve: repeats spread apart (ritardando)");
}

void testEvenSplitFitsNoteLength()
{
    std::cout << "even split across the note's own length" << std::endl;

    RatchetEngine engine;
    engine.setSettings (settings (4, 0.0f, 0.5f));

    EngineRun r;
    r.at (1000, noteOn (60, 48000));
    r.at (49000, noteOff (60));
    const auto events = r.run (engine, 60000);

    check (onTimes (events) == std::vector<long long> { 1000, 13000, 25000, 37000 }, "4 ons spread over the 48000-sample note");
    check (offTimes (events) == std::vector<long long> { 7000, 19000, 31000, 43000 }, "each off at half the gap (gate 50%)");
    check (balanced (events), "balanced, nothing hanging");
    check (! events.empty() && events.front().velocity == juce::roundToInt (0.8f * 127.0f), "repeats keep the played velocity");
}

void testFullGateIsLegato()
{
    std::cout << "gate 100% is legato" << std::endl;

    RatchetEngine engine;
    engine.setSettings (settings (3, 0.0f, 1.0f));

    EngineRun r;
    r.at (0, noteOn (62, 3000));
    r.at (3000, noteOff (62));
    const auto events = r.run (engine, 6000);

    bool offFirst = events.size() == 6
                    && ! events[1].isOn && events[1].sample == 1000
                    && events[2].isOn && events[2].sample == 1000;
    check (offFirst, "off and the next on share a sample, off first");
    check (balanced (events), "balanced");
}

void testOverrideAfterNoteOn()
{
    std::cout << "note expression arriving with or after the note-on" << std::endl;

    RatchetEngine engine;
    engine.setSettings (settings (4, 0.0f, 0.5f));

    EngineRun r;
    r.at (100, noteOn (60, 8000, 7));
    r.at (100, override (7, RatchetEngine::Override::repeats, 8.0f));   // as Cubase sends it
    r.at (8100, noteOff (60, 7));
    const auto events = r.run (engine, 10000);

    check (onTimes (events).size() == 8, "Repeats expression on the same sample as the note-on gives 8 repeats");
    check (balanced (events), "balanced");

    RatchetEngine engine2;
    engine2.setSettings (settings (4, 0.0f, 0.5f));
    EngineRun r2;
    r2.at (100, override (9, RatchetEngine::Override::repeats, 2.0f));   // ahead of its note
    r2.at (100, noteOn (60, 8000, 9));
    r2.at (8100, noteOff (60, 9));
    const auto events2 = r2.run (engine2, 10000);

    check (onTimes (events2) == std::vector<long long> { 100, 4100 }, "an override sent just before its note-on still applies");

    RatchetEngine engine3;
    engine3.setSettings (settings (4, 0.0f, 0.5f));
    EngineRun r3;
    r3.at (0, noteOn (60, 8000, 3));
    r3.at (0, noteOn (64, 8000, 4));
    r3.at (0, override (4, RatchetEngine::Override::repeats, 1.0f));
    r3.at (8000, noteOff (60, 3));
    r3.at (8000, noteOff (64, 4));
    const auto events3 = r3.run (engine3, 9000);

    check (onTimes (events3, 60).size() == 4 && onTimes (events3, 64).size() == 1,
           "overrides go to their own note only (matched by note ID)");
}

void testCountRaisedMidNoteDoesNotBurst()
{
    std::cout << "raising the count mid-note" << std::endl;

    RatchetEngine engine;
    engine.setSettings (settings (2, 0.0f, 0.5f));

    EngineRun r;
    r.at (0, noteOn (60, 16000, 1));
    r.at (9000, override (1, RatchetEngine::Override::repeats, 8.0f));
    r.at (16000, noteOff (60, 1));
    const auto events = r.run (engine, 17000);

    const auto ons = onTimes (events);
    bool noBurst = true;
    for (size_t i = 1; i < ons.size(); ++i)
        noBurst &= ons[i] - ons[i - 1] >= 1000;

    check (noBurst, "past repeats are skipped, not fired late in a burst");
    check (balanced (events), "balanced");
}

void testEarlyNoteOffCuts()
{
    std::cout << "note-off before the repeats finish" << std::endl;

    RatchetEngine engine;
    engine.setSettings (settings (4, 0.0f, 0.9f, 48000.0));

    EngineRun r;
    r.at (0, noteOn (60, 0));          // live: no length, uses the 48000 span
    r.at (14000, noteOff (60));
    const auto events = r.run (engine, 60000);

    check (onTimes (events) == std::vector<long long> { 0, 12000 }, "only the repeats that started play");
    check (! offTimes (events).empty() && offTimes (events).back() == 14000, "the sounding repeat ends at the note-off");
    check (balanced (events), "balanced");
}

void testFallbackSpan()
{
    std::cout << "span when the host gives no length, or Fit is off" << std::endl;

    RatchetEngine engine;
    engine.setSettings (settings (4, 0.0f, 0.5f, 4000.0));

    EngineRun r;
    r.at (0, noteOn (60, 0));
    r.at (20000, noteOff (60));
    const auto events = r.run (engine, 21000);
    check (onTimes (events) == std::vector<long long> { 0, 1000, 2000, 3000 }, "no length: repeats spread over Span");
    check (balanced (events), "balanced, even though the key is held past the span");

    RatchetEngine engine2;
    engine2.setSettings (settings (4, 0.0f, 0.5f, 4000.0, false));
    EngineRun r2;
    r2.at (0, noteOn (60, 40000));
    r2.at (40000, noteOff (60));
    const auto events2 = r2.run (engine2, 41000);
    check (onTimes (events2) == std::vector<long long> { 0, 1000, 2000, 3000 }, "Fit off: Span wins over the note length");
}

void testBlockSizeIndependence()
{
    std::cout << "block size does not change the output" << std::endl;

    auto render = [] (int block)
    {
        RatchetEngine engine;
        engine.setSettings (settings (11, 0.6f, 0.7f));
        EngineRun r;
        r.at (333, noteOn (60, 30001));
        r.at (5000, noteOn (67, 20000));
        r.at (25000, noteOff (67));
        r.at (30334, noteOff (60));
        return r.run (engine, 40000, block);
    };

    const auto a = render (64);
    const auto b = render (1024);
    const auto c = render (377);

    auto same = [] (const std::vector<Out>& x, const std::vector<Out>& y)
    {
        if (x.size() != y.size())
            return false;

        for (size_t i = 0; i < x.size(); ++i)
            if (x[i].sample != y[i].sample || x[i].isOn != y[i].isOn || x[i].note != y[i].note)
                return false;

        return true;
    };

    // Events on one sample can come out in a different order across pitches; sort
    // by (sample, note, off-before-on) before comparing.
    auto norm = [] (std::vector<Out> v)
    {
        std::stable_sort (v.begin(), v.end(), [] (auto& p, auto& q)
        {
            return std::tie (p.sample, p.note, p.isOn) < std::tie (q.sample, q.note, q.isOn);
        });
        return v;
    };

    check (same (norm (a), norm (b)) && same (norm (a), norm (c)), "64, 377 and 1024-sample blocks agree");
    check (onTimes (a, 60).size() == 11 && balanced (a), "11 repeats, balanced");
}

void testExtremeCurveManyRepeats()
{
    std::cout << "extreme settings" << std::endl;

    RatchetEngine engine;
    engine.setSettings (settings (32, 1.0f, 1.0f));

    EngineRun r;
    r.at (0, noteOn (60, 600));   // 32 repeats into 600 samples, steep curve
    r.at (600, noteOff (60));
    const auto events = r.run (engine, 2000);

    check (balanced (events), "32 repeats on a tiny note with a steep curve stay balanced");

    bool ordered = true;
    for (size_t i = 1; i < events.size(); ++i)
        ordered &= events[i].sample >= events[i - 1].sample;
    check (ordered, "and in time order");
}

//==============================================================================
void testBrakeTiming()
{
    std::cout << "brake: record-stop timing" << std::endl;

    bool identity = true;
    for (int i = 0; i <= 10; ++i)
        identity &= std::abs (RatchetEngine::brakeTime (i / 10.0, 0.0f) - i / 10.0) < 1e-12;
    check (identity, "brake 0 changes nothing");

    check (std::abs (RatchetEngine::brakeTime (1.0, 0.6f) - 1.0) < 1e-9 && RatchetEngine::brakeTime (0.0, 0.6f) == 0.0,
           "the record still starts at the note start and stops at the note end");

    // Constant deceleration: speed falls in a straight line from 1 to 0 over the brake.
    check (RatchetEngine::brakeSpeed (0.4, 0.5f) == 1.0
               && std::abs (RatchetEngine::brakeSpeed (0.75, 0.5f) - 0.5) < 1e-9
               && RatchetEngine::brakeSpeed (1.0, 0.5f) == 0.0,
           "speed is full until the brake, then falls linearly to a stop");

    std::vector<double> gaps;
    for (int i = 0; i < 16; ++i)
        gaps.push_back (RatchetEngine::repeatStart (i + 1, 16, 0.0f, 1.0f) - RatchetEngine::repeatStart (i, 16, 0.0f, 1.0f));
    check (std::is_sorted (gaps.begin(), gaps.end()) && gaps.back() > 4.0 * gaps.front(),
           "full brake: every gap is longer than the one before, ending long");

    check (std::abs (RatchetEngine::repeatStart (2, 8, 0.0f, 0.5f) - 2.0 / 8.0 * 0.75) < 1e-9,
           "before the brake, repeats keep their even spacing");

    check (RatchetEngine::bendForSpeed (1.0, 24) == 8192 && RatchetEngine::bendForSpeed (0.5, 12) == 0
               && RatchetEngine::bendForSpeed (0.5, 24) == 4096 && RatchetEngine::bendForSpeed (0.0, 48) == 0,
           "pitch follows speed: half speed is an octave down, clamped to the bend range");
}

void testBrakeEngine()
{
    std::cout << "brake: engine" << std::endl;

    RatchetEngine engine;
    engine.setSettings (settings (8, 0.0f, 0.5f, 24000.0, true, 0.5f));

    EngineRun r;
    r.at (0, noteOn (60, 48000));
    r.at (48000, noteOff (60));
    const auto events = r.run (engine, 50000);
    const auto ons = onTimes (events);

    std::vector<long long> gaps;
    for (size_t i = 1; i < ons.size(); ++i)
        gaps.push_back (ons[i] - ons[i - 1]);
    gaps.push_back (48000 - ons.back());

    check (ons.size() == 8 && ons.front() == 0, "all 8 repeats still play");
    check (gaps.size() == 8 && gaps[0] == gaps[1] && gaps[1] == gaps[2], "even while cruising");
    check (std::is_sorted (gaps.begin(), gaps.end()) && gaps.back() > 2 * gaps.front(), "spreading out as it stops");
    check (balanced (events) && r.bends.empty(), "balanced, and no pitch bend without a range");

    RatchetEngine engine2;
    engine2.setSettings (settings (8, 0.0f, 0.5f));
    EngineRun r2;
    r2.at (0, noteOn (60, 48000, 5));
    r2.at (0, override (5, RatchetEngine::Override::brake, 1.0f));
    r2.at (48000, noteOff (60, 5));
    const auto events2 = r2.run (engine2, 50000);
    const auto ons2 = onTimes (events2);
    check (ons2.size() == 8 && ons2[1] - ons2[0] < ons2[7] - ons2[6], "Brake works as a per-note override");
}

void testBrakePitchDrop()
{
    std::cout << "brake: pitch drop" << std::endl;

    auto render = [] (int block)
    {
        RatchetEngine engine;
        engine.setSettings (settings (6, 0.0f, 0.8f, 24000.0, true, 0.5f, 24));
        EngineRun r;
        r.at (0, noteOn (60, 48000));
        r.at (48000, noteOff (60));
        r.at (60000, noteOn (62, 4000));   // the next note, after the stop
        r.at (64000, noteOff (62));
        r.run (engine, 70000, block);
        return r;
    };

    auto r = render (512);
    const auto& bends = r.bends;

    bool noneEarly = true, falling = true;
    for (size_t i = 0; i < bends.size(); ++i)
    {
        if (bends[i].first < 60000)
        {
            noneEarly &= bends[i].first >= 24000;
            falling &= i == 0 || bends[i].second <= bends[i - 1].second;
        }
    }

    check (! bends.empty() && noneEarly, "no bend while the record cruises");
    check (falling, "the pitch only falls while braking");

    const auto lastBeforeNext = std::find_if (bends.rbegin(), bends.rend(), [] (auto& b) { return b.first < 60000; });
    check (lastBeforeNext != bends.rend() && lastBeforeNext->second == 0, "it reaches the bottom of the range as it stops");

    // The re-centre has to land before the next note's first repeat, on the same sample.
    bool recentredFirst = false;
    for (size_t i = 0; i + 1 < r.sequence.size(); ++i)
        if (r.sequence[i].first == 60000 && r.sequence[i].second == 8192
            && r.sequence[i + 1].first == 60000 && r.sequence[i + 1].second == -1)
            recentredFirst = true;
    check (recentredFirst, "bend re-centres just before the next note, so the stop carries into the release");

    const auto r2 = render (97);
    check (r2.bends == bends, "pitch bend does not depend on block size");
}

//==============================================================================
/** A minimal host-side event list, as Cubase would hand the patched wrapper. */
class FakeEventList final : public Steinberg::Vst::IEventList
{
public:
    std::vector<Steinberg::Vst::Event> events;

    Steinberg::tresult PLUGIN_API queryInterface (const Steinberg::TUID, void** obj) override
    {
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }

    Steinberg::uint32 PLUGIN_API addRef() override   { return 1; }
    Steinberg::uint32 PLUGIN_API release() override  { return 1; }

    Steinberg::int32 PLUGIN_API getEventCount() override  { return (Steinberg::int32) events.size(); }

    Steinberg::tresult PLUGIN_API getEvent (Steinberg::int32 index, Steinberg::Vst::Event& e) override
    {
        if (index < 0 || index >= (Steinberg::int32) events.size())
            return Steinberg::kInvalidArgument;

        e = events[(size_t) index];
        return Steinberg::kResultOk;
    }

    Steinberg::tresult PLUGIN_API addEvent (Steinberg::Vst::Event& e) override
    {
        events.push_back (e);
        return Steinberg::kResultOk;
    }

    void noteOn (int offset, int pitch, int noteId, int length)
    {
        Steinberg::Vst::Event e {};
        e.type = Steinberg::Vst::Event::kNoteOnEvent;
        e.sampleOffset = offset;
        e.noteOn.channel = 0;
        e.noteOn.pitch = (Steinberg::int16) pitch;
        e.noteOn.velocity = 0.5f;
        e.noteOn.noteId = noteId;
        e.noteOn.length = length;
        events.push_back (e);
    }

    void noteOff (int offset, int pitch, int noteId)
    {
        Steinberg::Vst::Event e {};
        e.type = Steinberg::Vst::Event::kNoteOffEvent;
        e.sampleOffset = offset;
        e.noteOff.channel = 0;
        e.noteOff.pitch = (Steinberg::int16) pitch;
        e.noteOff.noteId = noteId;
        events.push_back (e);
    }

    void expression (int offset, int noteId, std::uint32_t type, double value)
    {
        Steinberg::Vst::Event e {};
        e.type = Steinberg::Vst::Event::kNoteExpressionValueEvent;
        e.sampleOffset = offset;
        e.noteExpressionValue.typeId = type;
        e.noteExpressionValue.noteId = noteId;
        e.noteExpressionValue.value = value;
        events.push_back (e);
    }
};

struct TestPlayHead final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (120.0);
        info.setIsPlaying (true);
        return info;
    }
};

void setParam (juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    auto* p = state.getParameter (id);
    p->setValueNotifyingHost (p->convertTo0to1 (value));
}

void prepare (SimpleRatchetAudioProcessor& p, TestPlayHead& head)
{
    p.setPlayHead (&head);
    p.setRateAndBufferSizeDetails (testSampleRate, blockSize);
    p.prepareToPlay (testSampleRate, blockSize);

    setParam (p.apvts, "repeats", 4.0f);
    setParam (p.apvts, "curve", 0.0f);
    setParam (p.apvts, "gate", 50.0f);
    setParam (p.apvts, "span", 3.0f);   // 1/4 = 24000 samples at 120 bpm
    setParam (p.apvts, "fit", 1.0f);
}

void testProcessorRawVst3Path()
{
    std::cout << "processor: raw VST3 events (Cubase path)" << std::endl;

    SimpleRatchetAudioProcessor p;
    TestPlayHead head;
    prepare (p, head);

    juce::AudioBuffer<float> audio (2, blockSize);
    std::vector<Out> events;
    bool ccPassed = false;

    for (int block = 0; block < 100; ++block)
    {
        juce::MidiBuffer midi;
        const long long start = (long long) block * blockSize;

        if (block == 0)
        {
            FakeEventList list;
            list.noteOn (10, 60, 42, 9600);
            list.expression (10, 42, NoteExpressions::repeats, NoteExpressions::normalisedFromRepeats (3));
            list.expression (10, 42, 0, 0.7);   // the host's own volume expression: ignored

            // What JUCE's own conversion puts in the MidiBuffer for the same block.
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 64), 10);
            midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, 99), 20);

            p.getVST3ClientExtensions()->processInputEvents (list);
        }
        else if (block == 18)   // sample 9216 + 394 = 9610
        {
            FakeEventList list;
            list.noteOff (394, 60, 42);
            midi.addEvent (juce::MidiMessage::noteOff (1, 60), 394);
            p.getVST3ClientExtensions()->processInputEvents (list);
        }

        p.processBlock (audio, midi);

        for (const auto meta : midi)
            if (meta.getMessage().isController() && meta.getMessage().getControllerValue() == 99)
                ccPassed = true;

        for (auto& e : collect (midi, start))
            events.push_back (e);
    }

    check (onTimes (events) == std::vector<long long> { 10, 3210, 6410 },
           "3 repeats (from Note Expression) across the 9600-sample length from the note-on");
    check (balanced (events), "balanced; JUCE's duplicate MIDI notes were not doubled up");
    check (ccPassed, "non-note MIDI passes straight through");

    const auto d = p.getDiagnostics();
    check (d.rawEventsSeen && d.lastHadLength && d.lastHadNoteId && d.expressionEventsSeen == 1,
           "diagnostics report length, note ID and one of our expression events");
}

void testProcessorPlainMidiPath()
{
    std::cout << "processor: plain MIDI (other hosts)" << std::endl;

    SimpleRatchetAudioProcessor p;
    TestPlayHead head;
    prepare (p, head);

    juce::AudioBuffer<float> audio (2, blockSize);
    std::vector<Out> events;

    for (int block = 0; block < 200; ++block)
    {
        juce::MidiBuffer midi;

        if (block == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 0);
        if (block == 150)
            midi.addEvent (juce::MidiMessage::noteOff (1, 48), 0);

        p.processBlock (audio, midi);

        for (auto& e : collect (midi, (long long) block * blockSize))
            events.push_back (e);
    }

    check (onTimes (events) == std::vector<long long> { 0, 6000, 12000, 18000 }, "4 repeats over a 1/4 span at 120 bpm");
    check (balanced (events), "balanced");
    check (! p.getDiagnostics().rawEventsSeen, "diagnostics say no raw VST3 events");
}

void testNoteExpressionController()
{
    std::cout << "note expression controller" << std::endl;

    check (NoteExpressions::repeatsFromNormalised (NoteExpressions::normalisedFromRepeats (11)) == 11, "repeats round-trip");
    check (NoteExpressions::repeatsFromNormalised (0.0) == 1 && NoteExpressions::repeatsFromNormalised (1.0) == RatchetEngine::maxRepeats,
           "repeats cover 1..32");
    check (NoteExpressions::toDisplayString (NoteExpressions::repeats, NoteExpressions::normalisedFromRepeats (8)) == "8x", "display 8x");
    check (NoteExpressions::toDisplayString (NoteExpressions::gate, NoteExpressions::normalisedFromGate (0.75f)) == "75%", "display 75%");

    const auto parsed = NoteExpressions::fromDisplayString (NoteExpressions::curve, "+0.40");
    check (parsed && std::abs (NoteExpressions::curveFromNormalised (*parsed) - 0.4f) < 1e-4f, "parse +0.40");

    const Steinberg::TUID iid = INLINE_UID (0xB7F8F859, 0x41234872, 0x91169581, 0x4F3721A3);
    void* obj = nullptr;

    SimpleRatchetAudioProcessor p;
    auto* ext = p.getVST3ClientExtensions();
    const auto result = ext->queryIEditController (iid, &obj);
    check (result == Steinberg::kResultOk && obj != nullptr, "edit controller hands out INoteExpressionController");

    if (obj != nullptr)
    {
        auto* c = static_cast<Steinberg::Vst::INoteExpressionController*> (obj);
        Steinberg::Vst::NoteExpressionTypeInfo info {};
        check (c->getNoteExpressionCount (0, 0) == 4, "four expression types on bus 0");
        check (c->getNoteExpressionInfo (0, 0, 0, info) == Steinberg::kResultOk
                   && info.typeId == NoteExpressions::repeats
                   && info.valueDesc.stepCount == RatchetEngine::maxRepeats - 1
                   && (info.flags & Steinberg::Vst::NoteExpressionTypeInfo::kIsOneShot) != 0,
               "Repeats is discrete and one-shot");
    }

    const Steinberg::TUID other = INLINE_UID (1, 2, 3, 4);
    obj = reinterpret_cast<void*> (1);
    check (ext->queryIEditController (other, &obj) != Steinberg::kResultOk && obj == nullptr,
           "other interfaces are left to JUCE");
}

} // namespace

//==============================================================================
int main()
{
    juce::ScopedJuceInitialiser_GUI juce;

    testOnsetCurve();
    testEvenSplitFitsNoteLength();
    testFullGateIsLegato();
    testOverrideAfterNoteOn();
    testCountRaisedMidNoteDoesNotBurst();
    testEarlyNoteOffCuts();
    testFallbackSpan();
    testBlockSizeIndependence();
    testExtremeCurveManyRepeats();
    testProcessorRawVst3Path();
    testProcessorPlainMidiPath();
    testBrakeTiming();
    testBrakeEngine();
    testBrakePitchDrop();
    testNoteExpressionController();

    std::cout << std::endl << (failures == 0 ? "All tests passed." : juce::String (failures) + " test(s) FAILED.")
              << std::endl;

    return failures == 0 ? 0 : 1;
}
