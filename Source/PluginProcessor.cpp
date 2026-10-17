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

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "NoteExpressions.h"
#include "Vst3Includes.h"

//==============================================================================
juce::StringArray SimpleRatchetAudioProcessor::getSpanNames()
{
    return { "1/32", "1/16", "1/8", "1/4", "1/2", "1/1", "2/1" };
}

double SimpleRatchetAudioProcessor::quarterNotesForSpan (int spanIndex) noexcept
{
    static constexpr double quarters[] = { 0.125, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0 };
    return quarters[juce::jlimit (0, (int) std::size (quarters) - 1, spanIndex)];
}

juce::StringArray SimpleRatchetAudioProcessor::getPitchDropNames()
{
    const juce::String pm (juce::CharPointer_UTF8 ("\xc2\xb1"));   // ±
    return { "Off", pm + "2", pm + "12", pm + "24", pm + "48" };
}

int SimpleRatchetAudioProcessor::semitonesForPitchDrop (int index) noexcept
{
    static constexpr int semitones[] = { 0, 2, 12, 24, 48 };
    return semitones[juce::jlimit (0, (int) std::size (semitones) - 1, index)];
}

juce::AudioProcessorValueTreeState::ParameterLayout SimpleRatchetAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { "repeats", 1 }, "Repeats", 1, RatchetEngine::maxRepeats, 4));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "curve", 1 }, "Curve",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "gate", 1 }, "Gate",
        juce::NormalisableRange<float> (5.0f, 100.0f, 0.1f), 50.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "span", 1 }, "Span", getSpanNames(), 3));   // 1/4

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "fit", 1 }, "Fit to note length", true));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "brake", 1 }, "Brake",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f));

    // Must match the synth's pitch-bend range, or the drop is the wrong size.
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "pitchdrop", 1 }, "Pitch drop", getPitchDropNames(), 0));

    return layout;
}

//==============================================================================
SimpleRatchetAudioProcessor::SimpleRatchetAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    repeatsParam = apvts.getRawParameterValue ("repeats");
    curveParam   = apvts.getRawParameterValue ("curve");
    gateParam    = apvts.getRawParameterValue ("gate");
    spanParam    = apvts.getRawParameterValue ("span");
    fitParam     = apvts.getRawParameterValue ("fit");
    brakeParam   = apvts.getRawParameterValue ("brake");
    pitchDropParam = apvts.getRawParameterValue ("pitchdrop");
}

bool SimpleRatchetAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void SimpleRatchetAudioProcessor::prepareToPlay (double, int)
{
    outBuffer.ensureSize (8192);
    engine.reset();
}

void SimpleRatchetAudioProcessor::reset()
{
    engine.reset();
}

//==============================================================================
std::int32_t SimpleRatchetAudioProcessor::queryIEditController (const Steinberg::TUID iid, void** obj)
{
    return NoteExpressions::queryEditController (iid, obj);
}

void SimpleRatchetAudioProcessor::processInputEvents (Steinberg::Vst::IEventList& list)
{
    rawEventsThisBlock = true;
    rawEventsSeen.store (true);
    numRawEvents = 0;

    const auto count = list.getEventCount();

    for (Steinberg::int32 i = 0; i < count && numRawEvents < (int) rawEvents.size(); ++i)
    {
        Steinberg::Vst::Event e {};

        if (list.getEvent (i, e) != Steinberg::kResultOk)
            continue;

        InputEvent in;
        in.offset = (int) e.sampleOffset;

        switch (e.type)
        {
            case Steinberg::Vst::Event::kNoteOnEvent:
                in.type = e.noteOn.velocity > 0.0f ? InputEvent::Type::noteOn : InputEvent::Type::noteOff;
                in.channel = e.noteOn.channel + 1;
                in.pitch = e.noteOn.pitch;
                in.velocity = e.noteOn.velocity;
                in.noteId = e.noteOn.noteId;
                in.length = e.noteOn.length;
                break;

            case Steinberg::Vst::Event::kNoteOffEvent:
                in.type = InputEvent::Type::noteOff;
                in.channel = e.noteOff.channel + 1;
                in.pitch = e.noteOff.pitch;
                in.noteId = e.noteOff.noteId;
                break;

            case Steinberg::Vst::Event::kNoteExpressionValueEvent:
                if (! NoteExpressions::isOurs (e.noteExpressionValue.typeId))
                    continue;

                in.type = InputEvent::Type::expression;
                in.noteId = e.noteExpressionValue.noteId;
                in.expressionType = e.noteExpressionValue.typeId;
                in.expressionValue = e.noteExpressionValue.value;
                break;

            default:
                continue;   // everything else arrives through JUCE's MidiBuffer
        }

        rawEvents[(size_t) numRawEvents++] = in;
    }
}

//==============================================================================
RatchetEngine::Settings SimpleRatchetAudioProcessor::currentSettings()
{
    double bpm = 120.0;

    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
            if (const auto b = pos->getBpm(); b.hasValue() && *b > 0.0)
                bpm = *b;

    RatchetEngine::Settings s;
    s.repeats = (int) repeatsParam->load();
    s.curve = curveParam->load();
    s.gate = gateParam->load() / 100.0f;
    s.fitToNoteLength = fitParam->load() > 0.5f;
    s.fallbackSpanSamples = quarterNotesForSpan ((int) spanParam->load()) * 60.0 / bpm * getSampleRate();
    s.brake = brakeParam->load() / 100.0f;
    s.bendRangeSemitones = semitonesForPitchDrop ((int) pitchDropParam->load());
    return s;
}

void SimpleRatchetAudioProcessor::handleInputEvent (const InputEvent& e, juce::MidiBuffer& out)
{
    switch (e.type)
    {
        case InputEvent::Type::noteOn:
            engine.noteOn (e.offset, e.channel, e.pitch, e.velocity, e.noteId, e.length, out);
            break;

        case InputEvent::Type::noteOff:
            engine.noteOff (e.offset, e.channel, e.pitch, e.noteId, out);
            break;

        case InputEvent::Type::expression:
        {
            expressionEventsSeen.fetch_add (1);

            using O = RatchetEngine::Override;

            switch (e.expressionType)
            {
                case NoteExpressions::repeats:
                    engine.setOverride (e.offset, e.noteId, O::repeats,
                                        (float) NoteExpressions::repeatsFromNormalised (e.expressionValue), out);
                    break;
                case NoteExpressions::curve:
                    engine.setOverride (e.offset, e.noteId, O::curve,
                                        NoteExpressions::curveFromNormalised (e.expressionValue), out);
                    break;
                case NoteExpressions::gate:
                    engine.setOverride (e.offset, e.noteId, O::gate,
                                        NoteExpressions::gateFromNormalised (e.expressionValue), out);
                    break;
                case NoteExpressions::brake:
                    engine.setOverride (e.offset, e.noteId, O::brake,
                                        NoteExpressions::brakeFromNormalised (e.expressionValue), out);
                    break;
                default:
                    break;
            }
            break;
        }
    }
}

void SimpleRatchetAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const auto numSamples = buffer.getNumSamples();

    engine.setSettings (currentSettings());
    engine.beginBlock (numSamples);
    outBuffer.clear();

    if (rawEventsThisBlock)
    {
        // Notes come from the raw VST3 list, which carries lengths, note IDs and note
        // expression. JUCE's MidiBuffer still supplies everything else.
        //
        // The spec says the list arrives sorted by offset and the engine relies on it,
        // so make sure. Insertion sort: stable, allocation-free, and a no-op pass when
        // the host behaves.
        for (int i = 1; i < numRawEvents; ++i)
            for (int j = i; j > 0 && rawEvents[(size_t) j - 1].offset > rawEvents[(size_t) j].offset; --j)
                std::swap (rawEvents[(size_t) j - 1], rawEvents[(size_t) j]);

        for (int i = 0; i < numRawEvents; ++i)
            handleInputEvent (rawEvents[(size_t) i], outBuffer);

        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();

            if (! m.isNoteOnOrOff())
                outBuffer.addEvent (m, meta.samplePosition);
        }
    }
    else
    {
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            InputEvent e;
            e.offset = meta.samplePosition;
            e.channel = m.getChannel();
            e.pitch = m.getNoteNumber();

            if (m.isNoteOn())
            {
                e.type = InputEvent::Type::noteOn;
                e.velocity = m.getFloatVelocity();
                handleInputEvent (e, outBuffer);
            }
            else if (m.isNoteOff())
            {
                e.type = InputEvent::Type::noteOff;
                handleInputEvent (e, outBuffer);
            }
            else
            {
                if (m.isAllNotesOff() || m.isAllSoundOff())
                    engine.allNotesOff (meta.samplePosition, outBuffer);

                outBuffer.addEvent (m, meta.samplePosition);
            }
        }
    }

    engine.endBlock (outBuffer);
    midi.swapWith (outBuffer);

    rawEventsThisBlock = false;
    numRawEvents = 0;

    publishDiagnostics();
}

void SimpleRatchetAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // Bypassed: notes pass through untouched. End anything still ratcheting first so
    // nothing hangs.
    buffer.clear();
    outBuffer.clear();
    engine.beginBlock (buffer.getNumSamples());
    engine.allNotesOff (0, outBuffer);
    engine.endBlock (outBuffer);

    for (const auto meta : midi)
        outBuffer.addEvent (meta.getMessage(), meta.samplePosition);

    midi.swapWith (outBuffer);
    rawEventsThisBlock = false;
    numRawEvents = 0;
}

//==============================================================================
void SimpleRatchetAudioProcessor::publishDiagnostics()
{
    const auto last = engine.getLastNote();
    diagAnyNote.store (last.any);
    diagHadLength.store (last.hadLength);
    diagHadNoteId.store (last.hadNoteId);
    diagRepeats.store (last.repeats);
    diagCurve.store (last.curve);
    diagGate.store (last.gate);
    diagBrake.store (last.brake);
}

SimpleRatchetAudioProcessor::Diagnostics SimpleRatchetAudioProcessor::getDiagnostics() const noexcept
{
    Diagnostics d;
    d.rawEventsSeen = rawEventsSeen.load();
    d.anyNote = diagAnyNote.load();
    d.lastHadLength = diagHadLength.load();
    d.lastHadNoteId = diagHadNoteId.load();
    d.lastRepeats = diagRepeats.load();
    d.lastCurve = diagCurve.load();
    d.lastGate = diagGate.load();
    d.lastBrake = diagBrake.load();
    d.expressionEventsSeen = expressionEventsSeen.load();
    return d;
}

//==============================================================================
juce::AudioProcessorEditor* SimpleRatchetAudioProcessor::createEditor()
{
    return new SimpleRatchetAudioProcessorEditor (*this);
}

void SimpleRatchetAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SimpleRatchetAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SimpleRatchetAudioProcessor();
}
