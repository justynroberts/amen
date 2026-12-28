#include "PluginEditor.h"

#include "BinaryData.h"
#include "Presets.h"

namespace ui
{

juce::Font font (float height, float tracking)
{
    static const juce::Typeface::Ptr face = juce::Typeface::createSystemTypefaceFor (BinaryData::FragmentMonoRegular_ttf,
                                                                                    (size_t) BinaryData::FragmentMonoRegular_ttfSize);
    return juce::Font (juce::FontOptions (face).withHeight (height).withKerningFactor (tracking));
}

std::unique_ptr<juce::Drawable> icon (const char* data, int size, juce::Colour colour)
{
    auto d = juce::Drawable::createFromImageData (data, (size_t) size);
    if (d != nullptr) d->replaceColour (juce::Colours::black, colour);
    return d;
}

static const float kLabel = 11.0f, kBody = 13.0f, kTrack = 0.09f;

static void focusRing (juce::Graphics& g, const juce::Component& c, const Theme& t)
{
    if (c.hasKeyboardFocus (false) && c.isShowing())
    {
        g.setColour (t.accent);
        g.drawRect (c.getLocalBounds(), 1);
    }
}

//==============================================================================
Fader::Fader (const Theme& t, const juce::String& label) : theme (t), caption (label.toUpperCase())
{
    setSliderStyle (LinearBar);
    setTextBoxStyle (NoTextBox, false, 0, 0);
    setTitle (label);
    setWantsKeyboardFocus (true);
}

void Fader::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    auto track = r.removeFromBottom (2);
    r.removeFromBottom (3);

    g.setFont (font (kLabel, kTrack));
    g.setColour (theme.dim);
    g.drawText (caption, r, juce::Justification::centredLeft);
    g.setFont (font (kBody));
    g.setColour (theme.text);
    g.drawText (getTextFromValue (getValue()), r, juce::Justification::centredRight);

    g.setColour (theme.line);
    g.fillRect (track);
    g.setColour (theme.text);
    g.fillRect (track.withWidth (juce::roundToInt (track.getWidth() * valueToProportionOfLength (getValue()))));
    focusRing (g, *this, theme);
}

//==============================================================================
Chooser::Chooser (const Theme& t, const juce::String& label, const juce::StringArray& items)
    : juce::Button (label), theme (t), caption (label.toUpperCase()), choices (items)
{
    setTitle (label);
}

void Chooser::setIndex (int i)
{
    i = juce::jlimit (0, choices.size() - 1, i);
    if (i != index) { index = i; repaint(); }
    setDescription (choices[index]);
}

void Chooser::paintButton (juce::Graphics& g, bool over, bool)
{
    auto r = getLocalBounds();
    auto rule = r.removeFromBottom (1);
    r.removeFromBottom (4);

    g.setFont (font (kLabel, kTrack));
    g.setColour (theme.dim);
    g.drawText (caption, r, juce::Justification::centredLeft);

    auto caret = r.removeFromRight (10).toFloat();
    juce::Path p;
    p.addTriangle (caret.getX() + 2.0f, caret.getCentreY() - 2.0f, caret.getRight(), caret.getCentreY() - 2.0f,
                   caret.getX() + 6.0f, caret.getCentreY() + 3.0f);
    g.setColour (over ? theme.text : theme.dim);
    g.fillPath (p);

    g.setFont (font (kBody));
    g.setColour (theme.text);
    g.drawText (choices[index], r.withTrimmedRight (4), juce::Justification::centredRight);

    g.setColour (over ? theme.dim : theme.line);
    g.fillRect (rule);
    focusRing (g, *this, theme);
}

void Chooser::clicked()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    for (int i = 0; i < choices.size(); ++i)
        menu.addItem (i + 1, choices[i], true, i == index);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()),
                        [safe = juce::Component::SafePointer<Chooser> (this)] (int result)
                        {
                            if (safe == nullptr || result <= 0) return;
                            safe->setIndex (result - 1);
                            if (safe->onPick) safe->onPick (result - 1);
                        });
}

void Chooser::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const int next = juce::jlimit (0, choices.size() - 1, index + (wheel.deltaY > 0 ? -1 : 1));
    if (next == index || wheel.deltaY == 0.0f) return;
    setIndex (next);
    if (onPick) onPick (next);
}

//==============================================================================
Btn::Btn (const Theme& t, const juce::String& caption, const char* iconData, int iconSize)
    : juce::Button (caption), theme (t), label (caption), svg (iconData), svgSize (iconSize)
{
}

void Btn::setIcon (const char* data, int size)
{
    svg = data;
    svgSize = size;
    repaint();
}

void Btn::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = getToggleState();

    if (on)
    {
        g.setColour (theme.text);
        g.fillRoundedRectangle (r, 2.0f);
    }
    else
    {
        if ((over || down) && isEnabled())
        {
            g.setColour (theme.shift);
            g.fillRoundedRectangle (r, 2.0f);
        }
        if (! frameless)
        {
            g.setColour (down ? theme.dim : theme.line);
            g.drawRoundedRectangle (r, 2.0f, 1.0f);
        }
    }

    const auto colour = on ? theme.bg : (isEnabled() ? theme.text : theme.dim.withAlpha (0.55f));
    auto content = getLocalBounds().reduced (6, 0);

    if (svg != nullptr)
    {
        const auto f = font (kLabel, kTrack);
        const float textW = label.isEmpty() ? 0.0f : juce::GlyphArrangement::getStringWidth (f, label) + 16.0f;
        auto block = content.withSizeKeepingCentre (juce::jmin (content.getWidth(), 14 + (int) textW), 14);
        if (auto d = icon (svg, svgSize, colour))
            d->drawWithin (g, block.removeFromLeft (14).toFloat(), juce::RectanglePlacement::centred, 1.0f);
        if (label.isNotEmpty())
        {
            g.setFont (f);
            g.setColour (colour);
            g.drawText (label, block.withTrimmedLeft (6).withHeight (16).translated (0, -1), juce::Justification::centredLeft);
        }
    }
    else
    {
        g.setFont (font (kLabel, kTrack));
        g.setColour (colour);
        g.drawText (label, getLocalBounds(), juce::Justification::centred);
    }

    if (hasKeyboardFocus (false))
    {
        g.setColour (theme.accent);
        g.drawRoundedRectangle (r, 2.0f, 1.0f);
    }
}

//==============================================================================
Toggle::Toggle (const Theme& t, const juce::String& label) : juce::Button (label), theme (t), caption (label.toUpperCase())
{
    setClickingTogglesState (true);
    setTitle (label);
}

void Toggle::paintButton (juce::Graphics& g, bool over, bool)
{
    auto r = getLocalBounds();
    auto rule = r.removeFromBottom (1);
    r.removeFromBottom (4);
    const bool on = getToggleState();

    g.setFont (font (kLabel, kTrack));
    g.setColour (theme.dim);
    g.drawText (caption, r, juce::Justification::centredLeft);

    auto box = r.removeFromRight (10).withSizeKeepingCentre (9, 9);
    g.setColour (on ? theme.text : theme.dim);
    if (on) g.fillRect (box); else g.drawRect (box, 1);

    g.setFont (font (kBody));
    g.setColour (on ? theme.text : theme.dim);
    g.drawText (on ? "on" : "off", r.withTrimmedRight (6), juce::Justification::centredRight);

    g.setColour (over ? theme.dim : theme.line);
    g.fillRect (rule);
    focusRing (g, *this, theme);
}

//==============================================================================
void WaveView::setLoop (std::shared_ptr<amen::Loop> l)
{
    loop = std::move (l);
    rebuildPeaks();
    refreshKinds();
    repaint();
}

void WaveView::refreshKinds()
{
    if (loop == nullptr) return;
    bool changed = false;
    for (int i = 0; i < loop->numSlices; ++i)
    {
        const auto k = loop->slices[(size_t) i].kind;
        if (kinds[(size_t) i] != k) { kinds[(size_t) i] = k; changed = true; }
    }
    if (changed) repaint();
}

void WaveView::rebuildPeaks()
{
    peaks.clear();
    const int w = getWidth();
    if (loop == nullptr || loop->length() <= 0 || w <= 0) return;
    peaks.resize ((size_t) w);
    const int len = loop->length();
    for (int x = 0; x < w; ++x)
    {
        const int a = (int) ((int64_t) x * len / w), b = juce::jmax (a + 1, (int) ((int64_t) (x + 1) * len / w));
        float lo = 0.0f, hi = 0.0f;
        for (int i = a; i < b; ++i)
        {
            const float v = 0.5f * (loop->L[(size_t) i] + loop->R[(size_t) i]);
            lo = juce::jmin (lo, v);
            hi = juce::jmax (hi, v);
        }
        peaks[(size_t) x] = { lo, hi };
    }
}

void WaveView::paint (juce::Graphics& g)
{
    auto area = getLocalBounds();
    auto strip = area.removeFromBottom (kindStrip);
    g.setColour (theme.shift);
    g.fillRect (area);

    if (loop == nullptr || loop->numSlices <= 0)
    {
        g.setFont (font (kBody));
        g.setColour (theme.dim);
        g.drawText ("Drop a break here", area, juce::Justification::centred);
        return;
    }

    const float len = (float) loop->length(), w = (float) getWidth();
    const auto xOf = [&] (int sample) { return (float) sample / len * w; };

    if (juce::isPositiveAndBelow (playing, loop->numSlices))
    {
        const auto& s = loop->slices[(size_t) playing];
        const juce::Rectangle<float> r (xOf (s.start), 0.0f, xOf (s.end) - xOf (s.start), (float) area.getHeight());
        g.setColour (theme.text.withAlpha (0.08f));
        g.fillRect (r);
        g.setColour (theme.accent);
        g.fillRect (r.withHeight (2.0f));
    }

    const float mid = area.getCentreY(), half = area.getHeight() * 0.46f;
    g.setColour (theme.text.withAlpha (0.82f));
    for (int x = 0; x < (int) peaks.size(); ++x)
    {
        const float top = mid - peaks[(size_t) x].second * half, bottom = mid - peaks[(size_t) x].first * half;
        g.fillRect ((float) x, top, 1.0f, juce::jmax (1.0f, bottom - top));
    }

    static const char* letters[] = { "K", "S", "H", "g" };
    g.setFont (font (kLabel));
    for (int i = 0; i < loop->numSlices; ++i)
    {
        const auto& s = loop->slices[(size_t) i];
        const float x0 = xOf (s.start), x1 = xOf (s.end);
        if (i > 0)
        {
            g.setColour (theme.bg);
            g.fillRect (x0, 0.0f, 1.0f, (float) area.getHeight());
        }
        const auto k = s.kind;
        const bool strong = k == amen::Kind::Kick || k == amen::Kind::Snare;
        g.setColour (strong ? theme.text : theme.dim);
        if (x1 - x0 >= 9.0f)
            g.drawText (letters[(int) k], juce::Rectangle<float> (x0, (float) strip.getY() + 2.0f, x1 - x0, (float) strip.getHeight() - 2.0f),
                        juce::Justification::centred);
        else if (strong)
            g.fillRect (x0 + 1.0f, (float) strip.getY() + 6.0f, juce::jmax (1.0f, x1 - x0 - 2.0f), k == amen::Kind::Kick ? 8.0f : 4.0f);
    }
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    if (loop == nullptr || loop->numSlices <= 0 || e.y < getHeight() - kindStrip) return;
    const int sample = (int) ((float) e.x / (float) getWidth() * (float) loop->length());
    for (int i = 0; i < loop->numSlices; ++i)
    {
        const auto& s = loop->slices[(size_t) i];
        if (sample >= s.start && sample < s.end)
        {
            const auto next = (amen::Kind) (((int) s.kind + 1) % 4);
            proc.setSliceKind (i, next);
            return;
        }
    }
}

//==============================================================================
juce::Rectangle<float> GridView::cell (int step) const
{
    const int rows = juce::jmax (1, pattern.numSteps / 16);
    const float gap = 8.0f;
    const float cw = ((float) getWidth() - 3.0f * gap) / 16.0f;
    const float rh = juce::jmin (68.0f, (float) getHeight() / (float) rows);
    const int col = step % 16, row = step / 16;
    return juce::Rectangle<float> ((float) col * cw + (float) (col / 4) * gap, (float) row * rh, cw, rh).reduced (1.0f);
}

int GridView::stepAt (juce::Point<float> p) const
{
    for (int i = 0; i < pattern.numSteps; ++i)
        if (cell (i).expanded (1.0f).contains (p)) return i;
    return -1;
}

void GridView::select (int step)
{
    step = juce::jlimit (0, juce::jmax (0, pattern.numSteps - 1), step);
    if (step == selected) return;
    selected = step;
    repaint();
    if (onSelect) onSelect();
}

void GridView::paint (juce::Graphics& g)
{
    const int numSlices = loop != nullptr ? loop->numSlices : 0;
    g.setFont (font (kLabel));

    for (int i = 0; i < pattern.numSteps; ++i)
    {
        const auto& st = pattern.steps[(size_t) i];
        const auto r = cell (i);

        if (st.slice == amen::kTie)
        {
            g.setColour (theme.line);
            g.fillRect (r.withSizeKeepingCentre (3.0f, 3.0f));
        }
        else if (st.slice == amen::kCut || st.slice >= numSlices)
        {
            g.setColour (theme.dim);
            g.fillRect (r.withSizeKeepingCentre (10.0f, 1.0f));
        }
        else
        {
            const auto kind = loop->slices[(size_t) st.slice].kind;
            static const float fills[] = { 0.92f, 0.64f, 0.17f, 0.07f };
            g.setColour (theme.text.withAlpha (fills[(int) kind]));
            g.fillRect (r);

            const bool strong = kind == amen::Kind::Kick || kind == amen::Kind::Snare;
            g.setColour (strong ? theme.bg : (kind == amen::Kind::Hat ? theme.text : theme.dim));

            juce::String mark;
            if (st.repeats > 1) mark << "x" << (int) st.repeats;
            if (st.reverse)     mark << (mark.isEmpty() ? "" : " ") << "<<";
            if (st.pitch != 0.0f && mark.length() < 3)
                mark << (mark.isEmpty() ? "" : " ") << (st.pitch > 0 ? "+" : "") << juce::roundToInt (st.pitch);

            const auto inner = r.reduced (4.0f, 2.0f);
            if (r.getHeight() >= 30.0f)
            {
                g.drawText (juce::String (st.slice + 1).paddedLeft ('0', 2), inner.withHeight (14.0f), juce::Justification::centredLeft);
                g.drawText (mark, inner.withTop (inner.getBottom() - 14.0f), juce::Justification::centredLeft);
            }
            else
            {
                g.drawText (mark.isEmpty() ? juce::String (st.slice + 1).paddedLeft ('0', 2) : mark.substring (0, 5), inner, juce::Justification::centredLeft);
            }
        }

        if (st.locked)
        {
            g.setColour (theme.accent);
            g.fillRect (r.getRight() - 5.0f, r.getY() + 1.0f, 4.0f, 4.0f);
        }
        if (i == playing)
        {
            g.setColour (theme.accent);
            g.fillRect (r.withTop (r.getBottom() - 2.0f));
        }
        if (i == selected)
        {
            g.setColour (hasKeyboardFocus (false) ? theme.accent : theme.text);
            g.drawRect (r.expanded (1.0f), 1.0f);
        }
    }
}

void GridView::mouseDown (const juce::MouseEvent& e)
{
    const int step = stepAt (e.position);
    if (step < 0) return;
    grabKeyboardFocus();
    select (step);
    if (e.mods.isPopupMenu()) proc.unlockStep (step);
}

bool GridView::keyPressed (const juce::KeyPress& key)
{
    int next = selected;
    if (key == juce::KeyPress::leftKey)        next -= 1;
    else if (key == juce::KeyPress::rightKey)  next += 1;
    else if (key == juce::KeyPress::upKey)     next -= 16;
    else if (key == juce::KeyPress::downKey)   next += 16;
    else return false;
    if (next >= 0 && next < pattern.numSteps) select (next);
    return true;
}

//==============================================================================
void DragOut::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    if (isMouseOver())
    {
        g.setColour (theme.shift);
        g.fillRoundedRectangle (r, 2.0f);
    }
    g.setColour (theme.line);
    g.drawRoundedRectangle (r, 2.0f, 1.0f);

    auto content = getLocalBounds().reduced (8, 0);
    if (auto d = icon (BinaryData::drag_hand_gesture_svg, BinaryData::drag_hand_gesture_svgSize, theme.text))
        d->drawWithin (g, content.removeFromLeft (14).withSizeKeepingCentre (14, 14).toFloat(), juce::RectanglePlacement::centred, 1.0f);
    content.removeFromLeft (8);
    g.setFont (font (kLabel, kTrack));
    g.setColour (theme.text);
    g.drawText ("DRAG AUDIO OUT", content, juce::Justification::centredLeft);
    g.setColour (theme.dim);
    g.drawText (detail, content, juce::Justification::centredRight);
}

void DragOut::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6) return;
    dragging = true;
    const auto file = proc.renderPhraseToFile();
    if (file.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

//==============================================================================
void MenuLook::apply (const Theme& t)
{
    theme = t;
    setColour (juce::PopupMenu::backgroundColourId, t.shift);
    setColour (juce::PopupMenu::textColourId, t.text);
    setColour (juce::PopupMenu::headerTextColourId, t.dim);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, t.text);
    setColour (juce::PopupMenu::highlightedTextColourId, t.bg);
}

void MenuLook::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (theme.shift);
    g.setColour (theme.line);
    g.drawRect (0, 0, width, height, 1);
}

} // namespace ui

//==============================================================================
namespace
{
const int kWidth = 960, kHeight = 576;
const int kLeftX = 20, kLeftW = 214, kRightX = 272, kRightW = 668;
const int kBarChoices[] = { 0, 1, 2, 4, 8 };
const int kGridChoices[] = { 8, 16, 32 };

juce::StringArray styleNames()
{
    juce::StringArray names;
    for (int i = 0; i < (int) amen::Style::Count; ++i) names.add (amen::styleDef ((amen::Style) i).name);
    return names;
}

juce::RangedAudioParameter& param (AmenProcessor& p, const char* id) { return *p.apvts.getParameter (id); }
}

AmenEditor::AmenEditor (AmenProcessor& p)
    : AudioProcessorEditor (&p), proc (p), theme (ui::Theme::get (p.darkTheme)),
      style (theme, "Style", styleNames()),
      phrase (theme, "Phrase", { "1 bar", "2 bars", "4 bars", "8 bars" }),
      bars (theme, "Loop bars", { "auto", "1", "2", "4", "8" }),
      grid (theme, "Slice grid", { "1/8", "1/16", "1/32" }),
      chaos (theme, "Chaos"), rolls (theme, "Rolls"), reverse (theme, "Reverse"), seed (theme, "Seed"),
      pitch (theme, "Pitch"), gate (theme, "Gate"), gain (theme, "Gain"),
      evolve (theme, "Evolve"), snap (theme, "Slice at hits"),
      dice (theme, "", BinaryData::dice_three_svg, BinaryData::dice_three_svgSize),
      load (theme, "LOAD", BinaryData::folder_svg, BinaryData::folder_svgSize),
      preview (theme, "PREVIEW", BinaryData::play_svg, BinaryData::play_svgSize),
      themeBtn (theme, ""),
      presetPrev (theme, "<"), presetName (theme, ""), presetNext (theme, ">"),
      clearLocks (theme, "CLEAR LOCKS", BinaryData::lock_svg, BinaryData::lock_svgSize),
      sliceDown (theme, "-"), sliceUp (theme, "+"), rev (theme, "REV"), repeats (theme, "RPT x1"),
      pitchDown (theme, "-"), pitchUp (theme, "+"), stepGate (theme, "GATE 100"),
      tie (theme, "TIE"), cut (theme, "CUT"), unlock (theme, "UNLOCK"),
      wave (theme, p), gridView (theme, p), dragOut (theme, p),
      chaosAtt (param (p, "chaos"), chaos), rollsAtt (param (p, "rolls"), rolls), reverseAtt (param (p, "reverse"), reverse),
      seedAtt (param (p, "seed"), seed), pitchAtt (param (p, "pitch"), pitch), gateAtt (param (p, "gate"), gate),
      gainAtt (param (p, "gain"), gain), evolveAtt (param (p, "evolve"), evolve),
      styleAtt (param (p, "style"), [this] (float v) { style.setIndex (juce::roundToInt (v)); }),
      phraseAtt (param (p, "phrase"), [this] (float v) { phrase.setIndex (juce::roundToInt (v)); })
{
    setLookAndFeel (&look);

    for (auto* c : std::initializer_list<juce::Component*> {
             &style, &phrase, &bars, &grid, &chaos, &rolls, &reverse, &seed, &pitch, &gate, &gain, &evolve, &snap,
             &dice, &load, &preview, &themeBtn, &presetPrev, &presetName, &presetNext, &clearLocks,
             &sliceDown, &sliceUp, &rev, &repeats, &pitchDown, &pitchUp, &stepGate, &tie, &cut, &unlock,
             &wave, &gridView, &dragOut })
        addAndMakeVisible (c);

    styleAtt.sendInitialUpdate();
    phraseAtt.sendInitialUpdate();
    style.onPick = [this] (int i) { styleAtt.setValueAsCompleteGesture ((float) i); };
    phrase.onPick = [this] (int i) { phraseAtt.setValueAsCompleteGesture ((float) i); };

    for (int i = 0; i < 5; ++i) if (kBarChoices[i] == proc.loopBarsSetting()) bars.setIndex (i);
    for (int i = 0; i < 3; ++i) if (kGridChoices[i] == proc.loopGridSetting()) grid.setIndex (i);
    snap.setToggleState (proc.loopSnapSetting(), juce::dontSendNotification);
    bars.onPick = [this] (int) { pushLoopSettings(); };
    grid.onPick = [this] (int) { pushLoopSettings(); };
    snap.onClick = [this] { pushLoopSettings(); };

    dice.setTitle ("New variation");
    dice.setTooltip ("New variation: picks a fresh seed");
    dice.onClick = [this]
    {
        auto& s = param (proc, "seed");
        s.beginChangeGesture();
        s.setValueNotifyingHost (juce::Random::getSystemRandom().nextFloat());
        s.endChangeGesture();
    };

    load.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a loop", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (f.existsAsFile()) proc.loadFile (f);
                              });
    };

    preview.setClickingTogglesState (true);
    preview.setTooltip ("Free-run when the host transport is stopped. The built-in break only plays in Preview");
    preview.onClick = [this] { proc.preview = preview.getToggleState(); };

    themeBtn.frameless = true;
    themeBtn.setTitle ("Light or dark");
    themeBtn.onClick = [this] { proc.darkTheme = ! proc.darkTheme; applyTheme(); };

    presetPrev.setTitle ("Previous preset");
    presetNext.setTitle ("Next preset");
    presetName.setTitle ("Preset");
    presetPrev.onClick = [this] { stepPreset (-1); };
    presetNext.onClick = [this] { stepPreset (1); };
    presetName.onClick = [this] { showPresetMenu(); };

    clearLocks.onClick = [this] { proc.unlockAll(); };
    clearLocks.setTooltip ("Hand every edited step back to the generator");

    sliceDown.setTitle ("Previous slice");  sliceUp.setTitle ("Next slice");
    pitchDown.setTitle ("Pitch down");      pitchUp.setTitle ("Pitch up");
    sliceDown.onClick = [this] { editSelected ([] (amen::Step& s) { s.slice = (int16_t) juce::jmax (0, (int) s.slice - 1); }); };
    sliceUp.onClick = [this]
    {
        const int n = shownLoop != nullptr ? shownLoop->numSlices : 1;
        editSelected ([n] (amen::Step& s) { s.slice = (int16_t) juce::jlimit (0, n - 1, s.slice < 0 ? 0 : s.slice + 1); });
    };
    rev.onClick = [this] { editSelected ([] (amen::Step& s) { s.reverse = ! s.reverse; }); };
    repeats.onClick = [this]
    {
        editSelected ([] (amen::Step& s)
        {
            static const uint8_t cycle[] = { 1, 2, 3, 4, 6, 8 };
            int at = 0;
            for (int i = 0; i < 6; ++i) if (cycle[i] == s.repeats) at = i;
            s.repeats = cycle[(at + 1) % 6];
        });
    };
    pitchDown.onClick = [this] { editSelected ([] (amen::Step& s) { s.pitch = juce::jmax (-24.0f, s.pitch - 1.0f); }); };
    pitchUp.onClick = [this] { editSelected ([] (amen::Step& s) { s.pitch = juce::jmin (24.0f, s.pitch + 1.0f); }); };
    stepGate.onClick = [this]
    {
        editSelected ([] (amen::Step& s) { s.gate = s.gate > 0.8f ? 0.75f : (s.gate > 0.6f ? 0.5f : (s.gate > 0.3f ? 0.25f : 1.0f)); });
    };
    tie.onClick = [this] { editSelected ([] (amen::Step& s) { s = amen::Step(); s.slice = (int16_t) amen::kTie; }); };
    cut.onClick = [this] { editSelected ([] (amen::Step& s) { s = amen::Step(); s.slice = (int16_t) amen::kCut; }); };
    unlock.onClick = [this] { proc.unlockStep (gridView.getSelected()); };

    gridView.onSelect = [this] { refreshInspector(); };

    applyTheme();
    setSize (kWidth, kHeight);
    timerCallback();
    startTimerHz (30);
}

AmenEditor::~AmenEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void AmenEditor::applyTheme()
{
    theme = ui::Theme::get (proc.darkTheme);
    look.apply (theme);
    themeBtn.setIcon (proc.darkTheme ? BinaryData::sun_light_svg : BinaryData::half_moon_svg,
                      proc.darkTheme ? BinaryData::sun_light_svgSize : BinaryData::half_moon_svgSize);
    repaint();
}

void AmenEditor::pushLoopSettings()
{
    proc.setLoopSettings (kBarChoices[juce::jlimit (0, 4, bars.getIndex())], kGridChoices[juce::jlimit (0, 2, grid.getIndex())], snap.getToggleState());
}

void AmenEditor::stepPreset (int delta)
{
    proc.applyPreset ((proc.presetIndex() + delta + kNumPresets) % kNumPresets);
}

void AmenEditor::showPresetMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&look);
    for (int n = 0; n < (int) amen::Style::Count; ++n)
    {
        const int s = (n + (int) amen::Style::Original) % (int) amen::Style::Count;   // the gentlest ones first
        juce::PopupMenu sub;
        for (int i = 0; i < kNumPresets; ++i)
            if ((int) kPresets[i].style == s)
                sub.addItem (i + 1, kPresets[i].name, true, i == proc.presetIndex());
        menu.addSubMenu (amen::styleDef ((amen::Style) s).name, sub);
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetName),
                        [safe = juce::Component::SafePointer<AmenEditor> (this)] (int result)
                        {
                            if (safe != nullptr && result > 0) safe->proc.applyPreset (result - 1);
                        });
}

void AmenEditor::editSelected (const std::function<void (amen::Step&)>& change)
{
    const int at = gridView.getSelected();
    auto pattern = gridView.getPattern();
    if (at < 0 || at >= pattern.numSteps) return;
    auto& step = pattern.steps[(size_t) at];
    change (step);
    step.locked = true;
    proc.editStep (at, step);
    gridView.setPattern (pattern);   // show it now; the engine's copy follows on the next block
    refreshInspector();
}

void AmenEditor::refreshInspector()
{
    const auto& pattern = gridView.getPattern();
    const int at = juce::jlimit (0, juce::jmax (0, pattern.numSteps - 1), gridView.getSelected());
    const auto& s = pattern.steps[(size_t) at];
    const bool hit = s.slice >= 0;

    stepText = "STEP " + juce::String (at / 16 + 1) + "." + juce::String (at % 16 + 1).paddedLeft ('0', 2);
    sliceText = hit ? "SLICE " + juce::String (s.slice + 1).paddedLeft ('0', 2) : (s.slice == amen::kCut ? "CUT" : "TIE");
    pitchText = "PITCH " + juce::String (s.pitch > 0 ? "+" : "") + juce::String (juce::roundToInt (s.pitch));

    rev.setToggleState (s.reverse, juce::dontSendNotification);
    repeats.setText ("RPT x" + juce::String ((int) s.repeats));
    stepGate.setText ("GATE " + juce::String (juce::roundToInt (s.gate * 100.0f)));
    tie.setToggleState (s.slice == amen::kTie, juce::dontSendNotification);
    cut.setToggleState (s.slice == amen::kCut, juce::dontSendNotification);
    for (auto* b : { &rev, &repeats, &pitchDown, &pitchUp, &stepGate }) b->setEnabled (hit);
    unlock.setEnabled (s.locked);
    repaint (kRightX, 496, kRightW, 26);
}

void AmenEditor::syncLoop()
{
    const auto loop = proc.loopForUi();
    if (loop == shownLoop) return;
    shownLoop = loop;
    wave.setLoop (loop);
    gridView.setLoop (loop);
    for (int i = 0; i < 5; ++i) if (kBarChoices[i] == proc.loopBarsSetting()) bars.setIndex (i);
    for (int i = 0; i < 3; ++i) if (kGridChoices[i] == proc.loopGridSetting()) grid.setIndex (i);
    snap.setToggleState (proc.loopSnapSetting(), juce::dontSendNotification);
}

void AmenEditor::timerCallback()
{
    syncLoop();

    const auto version = proc.patternVersion();
    if (version != shownVersion && (version & 1u) == 0)
    {
        amen::Pattern p;
        if (proc.patternSnapshot (p))
        {
            shownVersion = version;
            gridView.setPattern (p);
            refreshInspector();
        }
    }

    gridView.setPlayingStep (proc.playingStep());
    wave.setPlayingSlice (proc.playingSlice());
    wave.refreshKinds();
    preview.setToggleState (proc.preview.load(), juce::dontSendNotification);
    presetName.setText (juce::String (kPresets[juce::jlimit (0, kNumPresets - 1, proc.presetIndex())].name).toUpperCase());

    juce::String next;
    if (proc.loadProblem().isNotEmpty())
        next << "NOT LOADED: " << proc.loadProblem();
    else if (proc.missingFile().isNotEmpty())
        next << "MISSING " << proc.missingFile() << "  ";
    if (proc.loadProblem().isEmpty() && shownLoop != nullptr && shownLoop->numSlices > 0)
        next << proc.loopName() << "  " << juce::String (shownLoop->bpm(), 1) << " BPM  " << shownLoop->bars
             << (shownLoop->bars == 1 ? " BAR  " : " BARS  ") << shownLoop->numSlices << " SLICES";
    const auto detail = juce::String (gridView.getPattern().numSteps / 16) + " BARS AT " + juce::String (juce::roundToInt (proc.tempo()));
    if (detail != dragOut.detail) { dragOut.detail = detail; dragOut.repaint(); }
    if (next != status) { status = next; repaint (kRightX, 20, kRightW, 28); }
}

//==============================================================================
void AmenEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme.bg);

    g.setColour (theme.line);
    g.fillRect (253, 20, 1, getHeight() - 40);

    const auto mark = ui::font (20.0f, 0.06f);
    g.setFont (mark);
    g.setColour (theme.text);
    g.drawText ("AMEN", kLeftX, 18, 120, 28, juce::Justification::centredLeft);
    g.setColour (theme.accent);
    g.drawText ("!", kLeftX + juce::roundToInt (juce::GlyphArrangement::getStringWidth (mark, "AMEN")) + 1, 18, 20, 28, juce::Justification::centredLeft);

    g.setFont (ui::font (11.0f, 0.09f));
    g.setColour (theme.dim);
    g.drawText ("FINTONLABS", kLeftX + 110, 18, kLeftW - 110, 30, juce::Justification::centredRight);
    for (const auto& [text, y] : { std::pair<const char*, int> { "GENERATE", 62 }, { "PLAY", 300 }, { "LOOP", 418 } })
    {
        g.setColour (theme.text);
        g.drawText (text, kLeftX, y, kLeftW, 14, juce::Justification::centredLeft);
    }

    g.setColour (theme.dim);
    g.drawText (status, kRightX + 266, 20, kRightW - 266 - 36, 28, juce::Justification::centredRight, true);

    // inspector read-outs
    g.setColour (theme.dim);
    g.drawText (stepText, kRightX, 496, 80, 26, juce::Justification::centredLeft);
    g.setColour (theme.text);
    g.drawText (sliceText, kRightX + 80, 496, 70, 26, juce::Justification::centredLeft);
    g.drawText (pitchText, kRightX + 318, 496, 64, 26, juce::Justification::centredLeft);

    if (dropping)
    {
        g.setColour (theme.accent);
        g.drawRect (wave.getBounds().expanded (2), 1);
    }
}

void AmenEditor::resized()
{
    // left column
    int y = 80;
    const auto row = [&] (juce::Component& c, int trimRight = 0) { c.setBounds (kLeftX, y, kLeftW - trimRight, 24); y += 30; };
    row (style); row (chaos); row (rolls); row (reverse); row (phrase);
    dice.setBounds (kLeftX + kLeftW - 26, y - 1, 26, 24);
    row (seed, 34);
    row (evolve);
    y = 318;  row (pitch); row (gate); row (gain);
    y = 436;  row (bars); row (grid); row (snap);
    load.setBounds (kLeftX, 530, 103, 26);
    preview.setBounds (kLeftX + 111, 530, 103, 26);

    // right side
    presetPrev.setBounds (kRightX, 21, 26, 26);
    presetName.setBounds (kRightX + 30, 21, 196, 26);
    presetNext.setBounds (kRightX + 230, 21, 26, 26);
    themeBtn.setBounds (kRightX + kRightW - 28, 21, 28, 26);

    wave.setBounds (kRightX, 62, kRightW, 132);
    gridView.setBounds (kRightX, 210, kRightW, 272);

    int x = kRightX + 150;
    const auto put = [&] (juce::Component& c, int w, int gapAfter) { c.setBounds (x, 496, w, 26); x += w + gapAfter; };
    put (sliceDown, 22, 2); put (sliceUp, 22, 8);
    put (rev, 42, 6); put (repeats, 58, 8);
    x += 64;
    put (pitchDown, 22, 2); put (pitchUp, 22, 8);
    put (stepGate, 70, 8); put (tie, 38, 6); put (cut, 38, 6); put (unlock, 66, 0);

    dragOut.setBounds (kRightX, 530, 260, 26);
    clearLocks.setBounds (kRightX + 268, 530, 132, 26);
}

//==============================================================================
bool AmenEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg")) return true;
    return false;
}

void AmenEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropping = false;
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg") && proc.loadFile (juce::File (f)))
            break;
    repaint();
}
