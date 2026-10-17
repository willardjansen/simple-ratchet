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

#include "PluginEditor.h"

namespace
{
    const juce::Colour background { 0xff1e2226 };
    const juce::Colour panel      { 0xff2a3036 };
    const juce::Colour noteFill   { 0xff5aa86e };
    const juce::Colour noteEdge   { 0xffd8f0dd };
    const juce::Colour speedLine  { 0xffe8b04a };
    const juce::Colour textDim    { 0xff9aa4ad };
}

//==============================================================================
void RatchetPreview::setShape (const Shape& s)
{
    if (s == shape)
        return;

    shape = s;
    repaint();
}

void RatchetPreview::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (1.0f);

    g.setColour (panel);
    g.fillRoundedRectangle (area, 4.0f);

    // The original note, outlined; the repeats are drawn inside it.
    auto note = area.reduced (8.0f, area.getHeight() * 0.25f);
    g.setColour (noteFill.withAlpha (0.15f));
    g.fillRect (note);

    const auto n = shape.repeats;

    for (int i = 0; i < n; ++i)
    {
        const auto a = RatchetEngine::repeatStart (i, n, shape.curve, shape.brake);
        const auto b = RatchetEngine::repeatStart (i + 1, n, shape.curve, shape.brake);
        const auto x0 = note.getX() + (float) a * note.getWidth();
        const auto x1 = note.getX() + (float) b * note.getWidth();
        const auto w = juce::jmax (1.0f, (x1 - x0) * shape.gate);

        g.setColour (noteFill);
        g.fillRect (x0, note.getY(), w, note.getHeight());

        // The divider, as in Bitwig's clip view.
        g.setColour (background.withAlpha (0.6f));
        g.drawVerticalLine (juce::roundToInt (x0), note.getY(), note.getBottom());
    }

    g.setColour (noteEdge);
    g.drawRect (note, 1.0f);

    // The record's speed: flat at the top while cruising, falling to the bottom as it
    // stops. This is also the shape of the pitch drop.
    if (shape.brake > 0.0f)
    {
        const auto lane = area.reduced (8.0f, 4.0f);
        juce::Path speed;

        for (int px = 0; px <= (int) lane.getWidth(); ++px)
        {
            const auto t = px / lane.getWidth();
            const auto y = lane.getBottom() - (float) RatchetEngine::brakeSpeed (t, shape.brake) * lane.getHeight();

            if (px == 0)
                speed.startNewSubPath (lane.getX(), y);
            else
                speed.lineTo (lane.getX() + (float) px, y);
        }

        g.setColour (speedLine.withAlpha (0.85f));
        g.strokePath (speed, juce::PathStrokeType (1.5f));
    }
}

//==============================================================================
SimpleRatchetAudioProcessorEditor::SimpleRatchetAudioProcessorEditor (SimpleRatchetAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setUpKnob (repeatsKnob, repeatsLabel, "Repeats");
    setUpKnob (curveKnob, curveLabel, "Curve");
    setUpKnob (gateKnob, gateLabel, "Gate");
    setUpKnob (brakeKnob, brakeLabel, "Brake");

    gateKnob.setTextValueSuffix ("%");
    brakeKnob.setTextValueSuffix ("%");
    brakeKnob.setTooltip ("Record stop: the last part of each note slows to a standstill. "
                          "The value is how much of the note the stop takes.");

    setUpCaption (curveSlowLabel, "slow down", juce::Justification::centredLeft);
    setUpCaption (curveFastLabel, "speed up", juce::Justification::centredRight);

    setUpCaption (spanLabel, "Span", juce::Justification::centredLeft);
    spanLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    spanBox.addItemList (SimpleRatchetAudioProcessor::getSpanNames(), 1);
    spanBox.setTooltip ("How long a note counts as when the host does not say (live playing, "
                        "Ableton), or always when Fit to note length is off.");
    addAndMakeVisible (spanBox);

    fitButton.setTooltip ("Spread the repeats over each note's own length when the host sends it "
                          "(Cubase does, for notes played from a part).");
    addAndMakeVisible (fitButton);

    setUpCaption (pitchDropLabel, "Brake pitch drop", juce::Justification::centredLeft);
    pitchDropLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    pitchDropBox.addItemList (SimpleRatchetAudioProcessor::getPitchDropNames(), 1);
    pitchDropBox.setTooltip ("Sends pitch bend that falls with the record's speed while braking. "
                             "Set this to your synth's pitch-bend range.");
    addAndMakeVisible (pitchDropBox);

    addAndMakeVisible (preview);

    setUpCaption (previewCaption, {}, juce::Justification::centredLeft);
    setUpCaption (hostStatus, {}, juce::Justification::topLeft);
    hostStatus.setMinimumHorizontalScale (1.0f);

    repeatsAttachment   = std::make_unique<SliderAttachment> (processor.apvts, "repeats", repeatsKnob);
    curveAttachment     = std::make_unique<SliderAttachment> (processor.apvts, "curve", curveKnob);
    gateAttachment      = std::make_unique<SliderAttachment> (processor.apvts, "gate", gateKnob);
    brakeAttachment     = std::make_unique<SliderAttachment> (processor.apvts, "brake", brakeKnob);
    spanAttachment      = std::make_unique<ComboAttachment> (processor.apvts, "span", spanBox);
    pitchDropAttachment = std::make_unique<ComboAttachment> (processor.apvts, "pitchdrop", pitchDropBox);
    fitAttachment       = std::make_unique<ButtonAttachment> (processor.apvts, "fit", fitButton);

    setSize (700, 390);
    timerCallback();
    startTimerHz (20);
}

void SimpleRatchetAudioProcessorEditor::setUpKnob (juce::Slider& knob, juce::Label& label, const juce::String& name)
{
    knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    knob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 20);
    knob.setColour (juce::Slider::rotarySliderFillColourId, noteFill);
    addAndMakeVisible (knob);

    label.setText (name, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (label);
}

void SimpleRatchetAudioProcessorEditor::setUpCaption (juce::Label& label, const juce::String& text,
                                                      juce::Justification justification)
{
    label.setText (text, juce::dontSendNotification);
    label.setColour (juce::Label::textColourId, textDim);
    label.setJustificationType (justification);
    addAndMakeVisible (label);
}

void SimpleRatchetAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.drawText ("Simple Ratchet", 16, 10, 300, 24, juce::Justification::centredLeft);
}

void SimpleRatchetAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16);
    area.removeFromTop (30);

    auto controls = area.removeFromTop (150);
    auto right = controls.removeFromRight (170);
    const auto columnWidth = controls.getWidth() / 4;

    juce::Slider* knobs[] = { &repeatsKnob, &curveKnob, &gateKnob, &brakeKnob };
    juce::Label* labels[] = { &repeatsLabel, &curveLabel, &gateLabel, &brakeLabel };

    for (int i = 0; i < 4; ++i)
    {
        auto column = controls.removeFromLeft (columnWidth);
        labels[i]->setBounds (column.removeFromTop (20));
        auto hints = column.removeFromBottom (18);
        knobs[i]->setBounds (column);

        // Which way is which, on the knob that would otherwise just say "-0.40".
        if (knobs[i] == &curveKnob)
        {
            hints = hints.withSizeKeepingCentre (juce::jmin (columnWidth, 130), hints.getHeight());
            curveSlowLabel.setBounds (hints.removeFromLeft (hints.getWidth() / 2));
            curveFastLabel.setBounds (hints);
        }
    }

    right.removeFromLeft (8);
    spanLabel.setBounds (right.removeFromTop (20));
    spanBox.setBounds (right.removeFromTop (26));
    right.removeFromTop (4);
    fitButton.setBounds (right.removeFromTop (26));
    right.removeFromTop (12);
    pitchDropLabel.setBounds (right.removeFromTop (20));
    pitchDropBox.setBounds (right.removeFromTop (26));

    area.removeFromTop (10);
    previewCaption.setBounds (area.removeFromTop (20));
    preview.setBounds (area.removeFromTop (70));
    area.removeFromTop (8);
    hostStatus.setBounds (area);
}

void SimpleRatchetAudioProcessorEditor::timerCallback()
{
    const auto d = processor.getDiagnostics();

    // The preview follows the last note played when its values differ from the knobs,
    // so a note's own Note Expression values are visible; otherwise it shows the knobs.
    RatchetPreview::Shape knobs;
    knobs.repeats = (int) repeatsKnob.getValue();
    knobs.curve = (float) curveKnob.getValue();
    knobs.gate = (float) gateKnob.getValue() / 100.0f;
    knobs.brake = (float) brakeKnob.getValue() / 100.0f;

    auto shape = knobs;
    juce::String caption = "Knobs: every note without its own Note Expression values";

    if (d.anyNote && (d.lastRepeats != knobs.repeats || std::abs (d.lastCurve - knobs.curve) > 0.005f
                      || std::abs (d.lastGate - knobs.gate) > 0.005f || std::abs (d.lastBrake - knobs.brake) > 0.005f))
    {
        shape = { d.lastRepeats, d.lastCurve, d.lastGate, d.lastBrake };
        caption = "Last note played (its own Note Expression values)";
    }

    preview.setShape (shape);

    auto summary = caption + ":  " + juce::String (shape.repeats) + "x, curve " + juce::String (shape.curve, 2)
                   + ", gate " + juce::String (juce::roundToInt (shape.gate * 100.0f)) + "%";

    if (shape.brake > 0.0f)
        summary << ", brake " << juce::roundToInt (shape.brake * 100.0f) << "%";

    previewCaption.setText (summary, juce::dontSendNotification);

    // What the host is really sending. Each line rules something in or out when a
    // note does not do what was drawn.
    juce::StringArray lines;

    lines.add (d.rawEventsSeen ? "VST3 events: received (note lengths and Note Expression readable)"
                               : "VST3 events: not received - knobs and Span only");

    if (d.anyNote)
    {
        lines.add (d.lastHadLength ? "Last note: length sent by host, repeats fit the note"
                                   : "Last note: no length from host, repeats spread over Span");
        lines.add (juce::String ("Note Expression values received: ") + juce::String (d.expressionEventsSeen)
                   + (d.lastHadNoteId ? "" : "  (host sent no note ID, so they cannot be matched to notes)"));
    }
    else
    {
        lines.add ("No notes yet");
    }

    hostStatus.setText (lines.joinIntoString ("\n"), juce::dontSendNotification);
}
