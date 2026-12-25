#pragma once

#include "PluginProcessor.h"

namespace ui
{

struct Theme
{
    juce::Colour bg, shift, line, text, dim, accent;

    static Theme get (bool dark)
    {
        if (dark)
            return { juce::Colour (0xff0c0d0e), juce::Colour (0xff141517), juce::Colour (0xff2a2c30),
                     juce::Colour (0xffdcd9d0), juce::Colour (0xff85827a), juce::Colour (0xffff5a1f) };
        return { juce::Colour (0xffece9e1), juce::Colour (0xffe2ded3), juce::Colour (0xffc4bfb1),
                 juce::Colour (0xff17181a), juce::Colour (0xff615d54), juce::Colour (0xffc43d00) };
    }
};

juce::Font font (float height, float tracking = 0.0f);
std::unique_ptr<juce::Drawable> icon (const char* data, int size, juce::Colour colour);

//==============================================================================
// A value bar: label on the left, value on the right, a 2px track underneath.
class Fader : public juce::Slider
{
public:
    Fader (const Theme& t, const juce::String& label);
    void paint (juce::Graphics&) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override   { repaint(); }

private:
    const Theme& theme;
    juce::String caption;
};

// A labelled choice that opens a menu.
class Chooser : public juce::Button
{
public:
    Chooser (const Theme& t, const juce::String& label, const juce::StringArray& items);
    void setIndex (int i);
    int getIndex() const { return index; }
    std::function<void (int)> onPick;

    void paintButton (juce::Graphics&, bool over, bool down) override;
    void clicked() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    const Theme& theme;
    juce::String caption;
    juce::StringArray choices;
    int index = 0;
};

// Text button with an optional icon. Draws inverted when toggled on.
class Btn : public juce::Button
{
public:
    Btn (const Theme& t, const juce::String& text, const char* iconData = nullptr, int iconSize = 0);
    void setText (const juce::String& t) { if (label != t) { label = t; repaint(); } }
    void setIcon (const char* data, int size);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    bool frameless = false;

private:
    const Theme& theme;
    juce::String label;
    const char* svg = nullptr;
    int svgSize = 0;
};

// A labelled on/off row.
class Toggle : public juce::Button
{
public:
    Toggle (const Theme& t, const juce::String& label);
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    const Theme& theme;
    juce::String caption;
};

//==============================================================================
class WaveView : public juce::Component
{
public:
    WaveView (const Theme& t, AmenProcessor& p) : theme (t), proc (p) { setTitle ("Loop and slices"); }
    void setLoop (std::shared_ptr<amen::Loop>);
    void setPlayingSlice (int s) { if (s != playing) { playing = s; repaint(); } }
    void refreshKinds();
    void paint (juce::Graphics&) override;
    void resized() override { rebuildPeaks(); }
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int kindStrip = 20;

private:
    void rebuildPeaks();
    const Theme& theme;
    AmenProcessor& proc;
    std::shared_ptr<amen::Loop> loop;
    std::vector<std::pair<float, float>> peaks;
    std::array<amen::Kind, amen::kMaxSlices> kinds {};
    int playing = -1;
};

class GridView : public juce::Component
{
public:
    GridView (const Theme& t, AmenProcessor& p) : theme (t), proc (p)
    {
        setWantsKeyboardFocus (true);
        setTitle ("Pattern grid");
        setDescription ("Sixteen steps per bar. Arrow keys move the selection.");
    }
    void setLoop (std::shared_ptr<amen::Loop> l) { loop = std::move (l); repaint(); }
    void setPattern (const amen::Pattern& p) { pattern = p; if (selected >= pattern.numSteps) select (pattern.numSteps - 1); repaint(); }
    void setPlayingStep (int s) { if (s != playing) { playing = s; repaint(); } }
    const amen::Pattern& getPattern() const { return pattern; }
    int getSelected() const { return selected; }
    void select (int step);
    std::function<void()> onSelect;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override   { repaint(); }

private:
    juce::Rectangle<float> cell (int step) const;
    int stepAt (juce::Point<float>) const;
    const Theme& theme;
    AmenProcessor& proc;
    std::shared_ptr<amen::Loop> loop;
    amen::Pattern pattern;
    int playing = -1, selected = 0;
};

// Drag from here into the DAW to get the current phrase as audio.
class DragOut : public juce::Component
{
public:
    DragOut (const Theme& t, AmenProcessor& p) : theme (t), proc (p)
    {
        setTitle ("Drag audio out");
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { dragging = false; }
    void mouseDrag (const juce::MouseEvent&) override;
    juce::String detail;

private:
    const Theme& theme;
    AmenProcessor& proc;
    bool dragging = false;
};

struct MenuLook : juce::LookAndFeel_V4
{
    void apply (const Theme&);
    juce::Font getPopupMenuFont() override { return font (13.0f); }
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    Theme theme = Theme::get (true);
};

} // namespace ui

//==============================================================================
class AmenEditor : public juce::AudioProcessorEditor,
                   public juce::FileDragAndDropTarget,
                   private juce::Timer
{
public:
    explicit AmenEditor (AmenProcessor&);
    ~AmenEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropping = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override            { dropping = false; repaint(); }

private:
    void timerCallback() override;
    void applyTheme();
    void syncLoop();
    void refreshInspector();
    void editSelected (const std::function<void (amen::Step&)>&);
    void showPresetMenu();
    void stepPreset (int delta);
    void pushLoopSettings();

    AmenProcessor& proc;
    ui::Theme theme;
    ui::MenuLook look;
    juce::TooltipWindow tooltips { this, 700 };

    ui::Chooser style, phrase, bars, grid;
    ui::Fader chaos, rolls, reverse, seed, pitch, gate, gain;
    ui::Toggle evolve, snap;
    ui::Btn dice, load, preview, themeBtn, presetPrev, presetName, presetNext, clearLocks;
    ui::Btn sliceDown, sliceUp, rev, repeats, pitchDown, pitchUp, stepGate, tie, cut, unlock;
    ui::WaveView wave;
    ui::GridView gridView;
    ui::DragOut dragOut;

    juce::SliderParameterAttachment chaosAtt, rollsAtt, reverseAtt, seedAtt, pitchAtt, gateAtt, gainAtt;
    juce::ButtonParameterAttachment evolveAtt;
    juce::ParameterAttachment styleAtt, phraseAtt;

    std::unique_ptr<juce::FileChooser> chooser;
    std::shared_ptr<amen::Loop> shownLoop;
    uint32_t shownVersion = 0xffffffffu;
    juce::String status, stepText, sliceText, pitchText;
    bool dropping = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmenEditor)
};
