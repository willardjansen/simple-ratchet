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

#include "RatchetEngine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

//==============================================================================
/** Splits every incoming note into a run of repeats (a ratchet), like Bitwig's
    Repeats operator.

    In Cubase each note's repeats, curve and gate can be set per note in the Key
    Editor's Note Expression lanes. The plugin reads those, and the length Cubase sends
    with each note, from the raw VST3 event list through a small JUCE patch
    (processInputEvents). Everywhere else it falls back to the global knobs and the
    Span setting.

    Everything that isn't a note message is passed straight through.
*/
class SimpleRatchetAudioProcessor final : public juce::AudioProcessor,
                                          private juce::VST3ClientExtensions
{
public:
    static juce::StringArray getSpanNames();
    static double quarterNotesForSpan (int spanIndex) noexcept;
    static juce::StringArray getPitchDropNames();
    static int semitonesForPitchDrop (int index) noexcept;

    //==============================================================================
    SimpleRatchetAudioProcessor();
    ~SimpleRatchetAudioProcessor() override = default;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    bool isBusesLayoutSupported (const BusesLayout&) const override;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                            { return true; }

    const juce::String getName() const override                { return JucePlugin_Name; }

    bool acceptsMidi() const override                          { return true; }
    bool producesMidi() const override                         { return true; }

    // VST3 has no MIDI-effect plug-in category, so this ships as an Instrument that
    // emits MIDI and outputs silence — the only shape hosts reliably route notes into.
    bool isMidiEffect() const override                         { return false; }
    double getTailLengthSeconds() const override               { return 0.0; }

    int getNumPrograms() override                              { return 1; }
    int getCurrentProgram() override                           { return 0; }
    void setCurrentProgram (int) override                      {}
    const juce::String getProgramName (int) override           { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::VST3ClientExtensions* getVST3ClientExtensions() override  { return this; }

    //==============================================================================
    /** What the host has actually been sending, for the editor. These answer "is
        Cubase giving me note lengths / note expression?" without a debugger. */
    struct Diagnostics
    {
        bool rawEventsSeen = false;     // the patched VST3 hook has fired
        bool anyNote = false;
        bool lastHadLength = false;
        bool lastHadNoteId = false;
        int lastRepeats = 0;
        float lastCurve = 0.0f;
        float lastGate = 0.0f;
        float lastBrake = 0.0f;
        int expressionEventsSeen = 0;
    };

    Diagnostics getDiagnostics() const noexcept;

    //==============================================================================
    juce::AudioProcessorValueTreeState apvts;

private:
    //==============================================================================
    // VST3ClientExtensions
    std::int32_t queryIEditController (const Steinberg::TUID, void** obj) override;
    void processInputEvents (Steinberg::Vst::IEventList&) override;

    //==============================================================================
    struct InputEvent
    {
        enum class Type { noteOn, noteOff, expression };

        Type type = Type::noteOn;
        int offset = 0;
        int channel = 1;
        int pitch = 0;
        float velocity = 0.0f;
        int noteId = -1;
        int length = 0;
        std::uint32_t expressionType = 0;
        double expressionValue = 0.0;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    RatchetEngine::Settings currentSettings();
    void handleInputEvent (const InputEvent&, juce::MidiBuffer& out);
    void publishDiagnostics();

    //==============================================================================
    std::atomic<float>* repeatsParam = nullptr;
    std::atomic<float>* curveParam   = nullptr;
    std::atomic<float>* gateParam    = nullptr;
    std::atomic<float>* spanParam    = nullptr;
    std::atomic<float>* fitParam     = nullptr;
    std::atomic<float>* brakeParam   = nullptr;
    std::atomic<float>* pitchDropParam = nullptr;

    RatchetEngine engine;
    juce::MidiBuffer outBuffer;

    // Filled by processInputEvents, consumed by the processBlock that follows it on
    // the same thread. Overflow is dropped rather than allocated.
    std::array<InputEvent, 1024> rawEvents;
    int numRawEvents = 0;
    bool rawEventsThisBlock = false;

    std::atomic<bool> rawEventsSeen { false };
    std::atomic<int> expressionEventsSeen { 0 };
    std::atomic<bool> diagAnyNote { false }, diagHadLength { false }, diagHadNoteId { false };
    std::atomic<int> diagRepeats { 0 };
    std::atomic<float> diagCurve { 0.0f }, diagGate { 0.0f }, diagBrake { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SimpleRatchetAudioProcessor)
};
