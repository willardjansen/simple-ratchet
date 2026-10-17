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

#include "PluginProcessor.h"

#include <juce_audio_utils/juce_audio_utils.h>

//==============================================================================
/** Draws one note split into its repeats, the way Bitwig draws it in the clip, with
    the record's speed traced over it when the brake is on. */
class RatchetPreview final : public juce::Component
{
public:
    struct Shape
    {
        int repeats = 4;
        float curve = 0.0f;
        float gate = 0.5f;
        float brake = 0.0f;

        bool operator== (const Shape& o) const noexcept
        {
            return repeats == o.repeats && curve == o.curve && gate == o.gate && brake == o.brake;
        }
    };

    void setShape (const Shape&);
    void paint (juce::Graphics&) override;

private:
    Shape shape;
};

//==============================================================================
class SimpleRatchetAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                                private juce::Timer
{
public:
    explicit SimpleRatchetAudioProcessorEditor (SimpleRatchetAudioProcessor&);
    ~SimpleRatchetAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void setUpKnob (juce::Slider&, juce::Label&, const juce::String& name);
    void setUpCaption (juce::Label&, const juce::String& text, juce::Justification);

    SimpleRatchetAudioProcessor& processor;

    juce::Slider repeatsKnob, curveKnob, gateKnob, brakeKnob;
    juce::Label repeatsLabel, curveLabel, gateLabel, brakeLabel;
    juce::Label curveSlowLabel, curveFastLabel;

    juce::Label spanLabel, pitchDropLabel;
    juce::ComboBox spanBox, pitchDropBox;
    juce::ToggleButton fitButton { "Fit to note length" };

    RatchetPreview preview;
    juce::Label previewCaption;
    juce::Label hostStatus;

    std::unique_ptr<SliderAttachment> repeatsAttachment, curveAttachment, gateAttachment, brakeAttachment;
    std::unique_ptr<ComboAttachment> spanAttachment, pitchDropAttachment;
    std::unique_ptr<ButtonAttachment> fitAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SimpleRatchetAudioProcessorEditor)
};
