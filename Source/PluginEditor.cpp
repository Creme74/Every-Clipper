// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
#include "PluginEditor.h"
#include "BinaryData.h"
#include <cstring>

using namespace ecui;

namespace
{
    // Places taken from design/layout.json (design px).
    constexpr float keySize = 26.0f, knobSkirt = 62.0f, ringRadius = 41.0f;
    constexpr int ringDots = 25, stripFrames = 32;
    const juce::Point<float> lampCentre { 706.0f, 27.0f };
    constexpr float lampD = 34.0f;
    constexpr float knobY = 207.0f, knobNameBaseline = 261.0f;
    const float knobX[] = { 257.0f, 373.0f, 489.0f, 605.0f };
    const juce::Point<float> deltaCentre { 653.0f, 27.0f }, unityCentre { 305.0f, 155.0f }, matchCentre { 653.0f, 155.0f };
    const juce::Rectangle<float> vuRect { 26, 52, 554, 66 }, modeRect { 640, 54, 114, 26 }, modeBRect { 640, 90, 114, 26 },
                                 screenRect { 40, 157, 132, 112 };
    const juce::Rectangle<float> clipRect { 684, 144, 70, 22 }, intRect { 684, 173, 70, 22 }, shortRect { 684, 202, 70, 22 },
                                 truePeakRect { 684, 231, 70, 22 };
    constexpr float titleX = 26.0f;
    constexpr float namesRight = 632.0f;          // MODE, MODE B, DELTA, MATCH: right edges line up
    constexpr float unityNameRight = 284.0f;

    juce::Rectangle<int> centred (juce::Point<float> c, float w, float h)
    {
        return juce::Rectangle<float> (w, h).withCentre (c).getSmallestIntegerContainer();
    }

    // Below -70 LUFS (silence: the momentary value falls to about -200) the window would overflow: "--.-".
    juce::String lufsText (float v) { return v < -70.0f ? juce::String ("--.-") : juce::String (v, 1); }

    // The manual inside this plugin's bundle (Contents/MacOS/<binary> -> Contents/Resources), else the copy the
    // installer puts in Application Support.
    juce::File manualFile()
    {
        const juce::String name ("Every Clipper Manual.pdf");
        const auto inBundle = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                                  .getParentDirectory().getSiblingFile ("Resources").getChildFile (name);
        if (inBundle.existsAsFile()) return inBundle;
        return juce::File ("/Library/Application Support/Every Clipper").getChildFile (name);
    }
}

// ---------------------------------------------------------------------------------------------------- assets
static Assets* currentAssets = nullptr;

Assets::Assets()
{
    panel = juce::ImageCache::getFromMemory (BinaryData::panel_3x_png, BinaryData::panel_3x_pngSize);
    knobStrip = juce::ImageCache::getFromMemory (BinaryData::knob_strip_png, BinaryData::knob_strip_pngSize)
                    .convertedToFormat (juce::Image::ARGB);
    // The shadow catcher leaves a faint square at the edge of each frame: fade the corners out.
    if (knobStrip.isValid())
    {
        const int w = knobStrip.getWidth(), frames = knobStrip.getHeight() / juce::jmax (1, w);
        std::vector<float> mask ((size_t) (w * w));
        for (int y = 0; y < w; ++y)
            for (int x = 0; x < w; ++x)
            {
                const float r = std::hypot ((float) x - 0.5f * (float) w + 0.5f, (float) y - 0.5f * (float) w + 0.5f) / (float) w;
                const float t = juce::jlimit (0.0f, 1.0f, (0.49f - r) / 0.09f);
                mask[(size_t) (y * w + x)] = t * t * (3.0f - 2.0f * t);
            }
        juce::Image::BitmapData bd (knobStrip, juce::Image::BitmapData::readWrite);
        for (int f = 0; f < frames; ++f)
            for (int y = 0; y < w; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const float m = mask[(size_t) (y * w + x)];
                    if (m >= 1.0f) continue;
                    auto* px = bd.getPixelPointer (x, f * w + y);         // premultiplied ARGB: scale all four
                    for (int k = 0; k < 4; ++k) px[k] = (juce::uint8) juce::roundToInt ((float) px[k] * m);
                }
    }
    lampOn = juce::ImageCache::getFromMemory (BinaryData::lamp_on_png, BinaryData::lamp_on_pngSize);
    lampOff = juce::ImageCache::getFromMemory (BinaryData::lamp_off_png, BinaryData::lamp_off_pngSize);
    semiBold = juce::Typeface::createSystemTypefaceFor (BinaryData::FiraSansSemiBold_ttf, BinaryData::FiraSansSemiBold_ttfSize);
    bold = juce::Typeface::createSystemTypefaceFor (BinaryData::FiraSansBold_ttf, BinaryData::FiraSansBold_ttfSize);
    mono = juce::Typeface::createSystemTypefaceFor (BinaryData::DejaVuSansMono_ttf, BinaryData::DejaVuSansMono_ttfSize);
    if (knobStrip.isValid())
    {
        const int w = knobStrip.getWidth();
        for (int f = 0; f < stripFrames; ++f) knobFrames.push_back (knobStrip.getClippedImage ({ 0, f * w, w, w }));
    }
    currentAssets = this;
}

Assets::~Assets() { if (currentAssets == this) currentAssets = nullptr; }

const Assets& Assets::get()
{
    jassert (currentAssets != nullptr);       // only while an editor is open
    return *currentAssets;
}

juce::Font Assets::label (float px, float tracking) const
{
    return juce::Font (juce::FontOptions (semiBold).withPointHeight (px).withKerningFactor (tracking / px));
}

juce::Font Assets::title() const
{
    return juce::Font (juce::FontOptions (bold).withPointHeight (17.0f).withKerningFactor (3.2f / 17.0f));
}

juce::Font Assets::screen (float px) const
{
    return juce::Font (juce::FontOptions (mono).withPointHeight (px));
}

void ecui::drawGlass (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (col::frame);
    g.fillRoundedRectangle (r, radius);
    const auto in = r.reduced (1.5f);
    g.setGradientFill (juce::ColourGradient (col::glassTop, in.getX(), in.getY(), col::glassBottom, in.getX(), in.getBottom(), false));
    g.fillRoundedRectangle (in, juce::jmax (0.5f, radius - 0.5f));
}

void ecui::drawGlowText (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, juce::Justification j,
                         const juce::Font& f, juce::Colour c)
{
    g.setFont (f);
    g.setColour (c.withAlpha (0.18f));
    for (auto d : { juce::Point<float> (-0.8f, 0.0f), { 0.8f, 0.0f }, { 0.0f, -0.8f }, { 0.0f, 0.8f } })
        g.drawText (t, r + d, j, false);
    g.setColour (c);
    g.drawText (t, r, j, false);
}

// ---------------------------------------------------------------------------------------------------- look and feel
LookAndFeel::LookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1b1c1a));
    setColour (juce::PopupMenu::textColourId, juce::Colour (0xffd8d8d2));
    setColour (juce::PopupMenu::headerTextColourId, col::phosphorDim);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, col::phosphorDim.withAlpha (0.35f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::Label::textColourId, col::ink);
    setColour (juce::Label::textWhenEditingColourId, col::ink);
    setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xffe8e7e1));
    setColour (juce::TextEditor::textColourId, col::ink);
    setColour (juce::TextEditor::highlightColourId, col::phosphorDim.withAlpha (0.35f));
    setColour (juce::TextEditor::outlineColourId, col::frame);
    setColour (juce::TextEditor::focusedOutlineColourId, col::phosphorDim);
    setColour (juce::CaretComponent::caretColourId, col::ink);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff1b1c1a));
    setColour (juce::TooltipWindow::textColourId, juce::Colour (0xffd8d8d2));
    setColour (juce::TooltipWindow::outlineColourId, col::frame);
}

// Knob: dot ring with the value lit, the Blender filmstrip frame for this angle, the pointer.
void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                    float start, float end, juce::Slider& s)
{
    const auto& a = Assets::get();
    const auto c = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).getCentre();
    const float angle = start + pos * (end - start);
    const float alpha = s.isEnabled() ? 1.0f : 0.45f;

    const int lit = juce::roundToInt (pos * (ringDots - 1));
    for (int i = 0; i < ringDots; ++i)
    {
        const float da = start + (end - start) * (float) i / (float) (ringDots - 1);
        const auto p = c.getPointOnCircumference (ringRadius, da);
        if (i == lit && s.isEnabled())
        {
            g.setColour (col::dotLit.withAlpha (0.25f));
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (p));
            g.setColour (col::dotLit);
            g.fillEllipse (juce::Rectangle<float> (4.6f, 4.6f).withCentre (p));
        }
        else
        {
            g.setColour (col::dot.withMultipliedAlpha (alpha));
            g.fillEllipse (juce::Rectangle<float> (3.4f, 3.4f).withCentre (p));
        }
    }

    // filmstrip: one 45 degree period (eight teeth), frame 0 = a tooth up; the light stays fixed
    if (! a.knobFrames.empty())
    {
        const float period = juce::MathConstants<float>::twoPi / 8.0f;
        float f = std::fmod (angle, period);
        if (f < 0) f += period;
        const int frame = juce::roundToInt (f / period * stripFrames) % stripFrames;
        const float size = knobSkirt * 5.0f / 3.2f;            // skirt = 3.2 of the 5.0 render units
        g.setOpacity (alpha);
        g.drawImage (a.knobFrames[(size_t) frame], juce::Rectangle<float> (size, size).withCentre (c));
        g.setOpacity (1.0f);
    }
    g.setColour (col::pointer.withMultipliedAlpha (alpha));
    g.drawLine ({ c.getPointOnCircumference (5.0f, angle), c.getPointOnCircumference (16.5f, angle) }, 2.0f);
    juce::ignoreUnused (s);
}

// ---------------------------------------------------------------------------------------------------- padlock
void LockIcon::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const bool on = getToggleState();
    const auto b = getLocalBounds().toFloat();
    const juce::Colour c = on ? col::ink : col::ink.withAlpha (highlighted ? 0.85f : 0.55f);
    const float cx = b.getCentreX(), bottom = b.getBottom() - 0.5f;
    const juce::Rectangle<float> body (cx - 3.5f, bottom - 5.0f, 7.0f, 5.0f);
    g.setColour (c);
    g.fillRoundedRectangle (body, 1.0f);
    juce::Path shackle;
    const float r = 2.2f, top = body.getY() - 4.5f + (on ? 0.0f : -1.2f);
    shackle.startNewSubPath (cx - r, body.getY());
    shackle.lineTo (cx - r, top + r);
    shackle.addCentredArc (cx, top + r, r, r, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi);
    shackle.lineTo (cx + r, on ? body.getY() : top + r + 1.0f);
    g.strokePath (shackle, juce::PathStrokeType (1.2f));
}

// ---------------------------------------------------------------------------------------------------- knob
Knob::Knob (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, const juce::String& n)
    : nameText (n), attachment (s, paramId, slider)
{
    slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    slider.setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
    slider.setPopupMenuEnabled (false);
    if (auto* p = s.getParameter (paramId))
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()), juce::ModifierKeys::altModifier);
    slider.onValueChange = [this] { refresh(); if (onChange) onChange(); };

    name.setJustificationType (juce::Justification::centred);
    name.setEditable (false, true, false);
    name.setTooltip ("Double-click to type a value");
    name.onEditorShow = [this] { if (auto* e = name.getCurrentTextEditor()) { e->setText (slider.getTextFromValue (slider.getValue()), false); e->selectAll(); } };
    name.onTextChange = [this]
    {
        slider.setValue (slider.getValueFromText (name.getText()), juce::sendNotificationSync);
        refresh();
    };
    refresh();
}

void Knob::place (juce::Point<float> centre, float nameBaseline)
{
    slider.setBounds (centred (centre, 98.0f, 98.0f));      // room for the knob's shadow
    name.setBounds (centred ({ centre.x, nameBaseline - 4.0f }, 110.0f, 16.0f));
    lock.setBounds (centred ({ centre.x, centre.y + 39.0f }, 12.0f, 11.0f));     // in the gap at the bottom of the dot ring
}

void Knob::refresh()
{
    if (name.isBeingEdited()) return;
    const bool showValue = active && (slider.isMouseOverOrDragging() || name.isMouseOver());
    const juce::String t = showValue ? slider.getTextFromValue (slider.getValue()) : nameText.toUpperCase();
    if (name.getText() != t) name.setText (t, juce::dontSendNotification);
}

void Knob::setActive (bool a)
{
    active = a;
    slider.setEnabled (a);
    name.setEnabled (a);
    name.setAlpha (a ? 1.0f : 0.45f);
    refresh();
}

void Knob::tick()
{
    refresh();
}

// ---------------------------------------------------------------------------------------------------- key, lamp, menu
void Key::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto b = getLocalBounds().toFloat();
    const float press = down ? 1.0f : 0.0f;
    // shadow, body, cap with a light top edge
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (b.translated (1.2f, 2.0f).reduced (0.5f), 3.0f);
    g.setColour (juce::Colour (0xff1a1917));
    g.fillRoundedRectangle (b, 3.0f);
    const auto cap = juce::Rectangle<float> (b.getX() + 2.0f, b.getY() + 2.0f + press, b.getWidth() - 4.0f, b.getHeight() - 5.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (highlighted ? 0xff47443f : 0xff3d3b37), cap.getX(), cap.getY(),
                                             juce::Colour (0xff1c1b19), cap.getX(), cap.getBottom(), false));
    g.fillRoundedRectangle (cap, 2.5f);
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.fillRoundedRectangle (cap.getX() + 2.0f, cap.getY() + 1.5f, cap.getWidth() - 4.0f, 4.0f, 1.5f);
    if (legend.isNotEmpty())                             // wide key: engraved legend, backlit amber when lit
    {
        const auto& a = Assets::get();
        const auto t = cap.withTrimmedBottom (1.0f);
        g.setFont (a.label (7.0f, 0.9f));
        if (lit)
        {
            g.setColour (col::amber.withAlpha (0.10f));
            g.fillRoundedRectangle (cap.reduced (1.0f), 2.0f);
            for (auto [d, al] : { std::pair { 1.0f, 0.22f }, std::pair { 0.5f, 0.35f } })
            {
                g.setColour (col::amber.withAlpha (al));
                for (auto o : { juce::Point<float> (-d, 0), { d, 0 }, { 0, -d }, { 0, d } })
                    g.drawText (legend, t.translated (o.x, o.y), juce::Justification::centred, false);
            }
            g.setColour (col::amber);
        }
        else
        {
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawText (legend, t.translated (0.0f, -0.6f), juce::Justification::centred, false);
            g.setColour (juce::Colour (0xff6e6a62));
        }
        g.drawText (legend, t, juce::Justification::centred, false);
        return;
    }
    // amber lamp lens
    const auto lc = juce::Point<float> (b.getCentreX(), b.getCentreY() + 2.0f + press);
    if (lit)
    {
        g.setColour (col::amber.withAlpha (0.3f));
        g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (lc));
    }
    g.setColour (lit ? col::amber : col::amberOff);
    g.fillEllipse (juce::Rectangle<float> (6.4f, 6.4f).withCentre (lc));
    g.setColour (juce::Colour (0xff0e0d0c));
    g.drawEllipse (juce::Rectangle<float> (7.6f, 7.6f).withCentre (lc), 0.9f);
}

void Lamp::paintButton (juce::Graphics& g, bool, bool)
{
    const auto& a = Assets::get();
    const bool on = ! getToggleState();                  // toggle state = bypass
    const auto c = getLocalBounds().toFloat().getCentre();
    if (on)                                              // soft red glow on the aluminium
    {
        const float r = lampD * 1.25f;
        juce::ColourGradient halo (juce::Colour (0xffff4a2a).withAlpha (0.20f), c.x, c.y,
                                   juce::Colour (0xffff4a2a).withAlpha (0.0f), c.x + r, c.y, true);
        halo.addColour (0.30, juce::Colour (0xffff4a2a).withAlpha (0.20f));
        halo.addColour (0.45, juce::Colour (0xffff4a2a).withAlpha (0.12f));
        halo.addColour (0.62, juce::Colour (0xffff4a2a).withAlpha (0.055f));
        halo.addColour (0.80, juce::Colour (0xffff4a2a).withAlpha (0.018f));
        g.setGradientFill (halo);
        g.fillEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre (c));
    }
    const float size = lampD * 3.4f / 2.6f;              // bezel = 2.6 of the 3.4 render units
    g.drawImage (on ? a.lampOn : a.lampOff, juce::Rectangle<float> (size, size).withCentre (c));
}

void MenuButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (col::ink.withAlpha (down ? 0.7f : (highlighted ? 0.85f : 1.0f)));
    for (int i = 0; i < 3; ++i)
        g.fillRoundedRectangle (b.getX() + 3.0f, b.getY() + 6.0f + 6.0f * (float) i, 20.0f, 2.6f, 1.3f);
    if (dot)                                            // update available
    {
        const juce::Rectangle<float> d (b.getRight() - 6.5f, b.getY() + 1.0f, 6.0f, 6.0f);
        g.setColour (col::amber.withAlpha (0.35f));
        g.fillEllipse (d.expanded (1.5f));
        g.setColour (col::amber);
        g.fillEllipse (d);
    }
}

// ---------------------------------------------------------------------------------------------------- VU
void VuMeter::setLevels (float peakL, float peakR, bool stereo)
{
    twoRows = stereo;
    const float pk[2] = { peakL, stereo ? peakR : peakL };
    for (int r = 0; r < 2; ++r)
    {
        auto& row = rows[r];
        const float db = juce::Decibels::gainToDecibels (pk[r], -100.0f);
        row.shown = db >= row.shown ? db : juce::jmax (db, row.shown - 0.7f);    // about 20 dB/s fall at 30 Hz
        if (db >= row.hold) { row.hold = db; row.holdFrames = 45; }               // 1.5 s peak hold
        else if (--row.holdFrames <= 0) row.hold = row.shown;
    }
    repaint();
}

void VuMeter::paint (juce::Graphics& g)
{
    const auto& a = Assets::get();
    const auto r = getLocalBounds().toFloat();
    g.setColour (col::frame);
    g.fillRoundedRectangle (r, 3.0f);
    const auto in = r.reduced (2.0f);
    g.setGradientFill (juce::ColourGradient (col::glassTop, in.getX(), in.getY(), col::glassBottom, in.getX(), in.getBottom(), false));
    g.fillRoundedRectangle (in, 2.0f);

    // 40 square LEDs, 1 dB each: LED i lights from (i - 39) dBFS, so the last one is 0 dBFS (red: the input
    // times Drive reaches the clipper's ceiling), the three before it (-3, -2, -1) are yellow, the rest green
    // (-39 to -4). Nothing above 0 dBFS is shown.
    constexpr int n = 40;
    auto threshold = [] (int i) { return (float) (i - (n - 1)); };
    const float left = r.getX() + 30.0f, right = r.getRight() - 14.0f;
    const float step = (right - left) / n, sq = step - 3.2f;
    const float rowY[2] = { r.getY() + 9.0f, r.getBottom() - 9.0f - sq };
    const char* names[2] = { "L", "R" };
    for (int k = 0; k < 2; ++k)
    {
        g.setColour (juce::Colour (0xffc9c9c2));
        g.setFont (a.label (9.0f, 0.0f));
        g.drawText (twoRows ? names[k] : (k == 0 ? "M" : ""), juce::Rectangle<float> (r.getX() + 10.0f, rowY[k] - 2.0f, 14.0f, sq + 4.0f),
                    juce::Justification::centred);
        const auto& row = rows[twoRows ? k : 0];
        int holdLed = -1;                                // the highest LED the peak hold reaches
        for (int i = 0; i < n; ++i) if (row.hold >= threshold (i)) holdLed = i;
        for (int i = 0; i < n; ++i)
        {
            const bool red = i == n - 1, yellow = ! red && i >= n - 4;
            const bool on = row.shown >= threshold (i) || i == holdLed;
            const juce::Rectangle<float> led (left + (float) i * step, rowY[k], sq, sq);
            if (on)
            {
                const auto c = red ? col::ledRed : (yellow ? col::ledYellow : col::ledGreen);
                g.setColour (c.withAlpha (0.25f));
                g.fillRoundedRectangle (led.expanded (1.2f), 1.5f);
                g.setColour (c);
            }
            else
                g.setColour (red ? col::ledRedOff : (yellow ? col::ledYellowOff : col::ledGreenOff));
            g.fillRoundedRectangle (led, 0.6f);
        }
    }

    // scale between the rows: a tick and its value under the LED that lights from that level; 0 in orange
    const float my = r.getCentreY();
    auto ledCentre = [&] (int db) { return left + (float) (db + n - 1) * step + sq * 0.5f; };
    g.setColour (col::scale);
    g.drawLine (left, my, ledCentre (0), my, 0.8f);
    g.setFont (a.label (6.5f, 0.0f));
    for (int db : { -39, -36, -30, -24, -18, -12, -9, -6, -3, 0 })
    {
        const float px = ledCentre (db);
        g.setColour (db == 0 ? col::scaleOver : col::scale);
        g.drawLine (px, my - 3.0f, px, my, 0.8f);
        if (db != -39) g.drawText (juce::String (db), juce::Rectangle<float> (px - 12.0f, my + 1.0f, 24.0f, 9.0f), juce::Justification::centredTop, false);
    }
}

// ---------------------------------------------------------------------------------------------------- mode screens, readouts
void ModeScreen::setText (const juce::String& t, bool enabled)
{
    if (t == text && enabled == on) return;
    text = t; on = enabled;
    setMouseCursor (on ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void ModeScreen::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    drawGlass (g, r);
    if (! on) return;                                   // Mode B outside Morph: screen off
    // 10.5 px, smaller for the longest names (ASYMMETRIC 73) so they fit between the arrows
    const auto shown = text.toUpperCase();
    const auto area = r.reduced (arrowZone, 0.0f);
    float size = 10.5f;
    while (size > 8.0f && juce::GlyphArrangement::getStringWidth (Assets::get().screen (size), shown) > area.getWidth() - 2.0f)
        size -= 0.25f;
    drawGlowText (g, shown, area, juce::Justification::centred, Assets::get().screen (size), col::screenText);
    const float cy = r.getCentreY();
    for (float dir : { -1.0f, 1.0f })                   // < and >, centred in their click zones
    {
        const float cx = dir < 0 ? r.getX() + arrowZone * 0.5f + 1.0f : r.getRight() - arrowZone * 0.5f - 1.0f;
        juce::Path chevron;
        chevron.startNewSubPath (cx - 1.8f * dir, cy - 4.0f);
        chevron.lineTo (cx + 1.8f * dir, cy);
        chevron.lineTo (cx - 1.8f * dir, cy + 4.0f);
        g.setColour (col::screenText.withAlpha (0.25f));    // a little phosphor glow
        g.strokePath (chevron, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (col::screenText);
        g.strokePath (chevron, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

void Readout::paint (juce::Graphics& g)
{
    const auto& a = Assets::get();
    const auto r = getLocalBounds().toFloat();
    drawGlass (g, r);
    if (! active) g.beginTransparencyLayer (0.3f);        // switched off
    g.setColour (col::phosphorDim);
    const auto unitArea = r.withTrimmedRight (3.0f).removeFromRight (unit.length() > 2 ? 15.0f : 9.0f);
    // a long legend (SHRT) gets smaller so the widest value ("-99.9") never touches it
    const float room = unitArea.getX() - 1.5f - juce::GlyphArrangement::getStringWidth (a.screen (9.5f), "-99.9") - 5.0f - 2.0f;
    auto legendFont = a.label (6.0f, 0.4f);
    for (float sz = 6.0f, tr = 0.4f; sz >= 4.0f && juce::GlyphArrangement::getStringWidth (legendFont, legend) > room; sz -= 0.25f, tr = 0.0f)
        legendFont = a.label (sz, tr);
    g.setFont (legendFont);
    if (tag.isEmpty())
        g.drawText (legend, r.withTrimmedLeft (5.0f), juce::Justification::centredLeft, false);
    else                                                   // two lines: legend, then the tag (e.g. PRE)
    {
        const auto l = r.withTrimmedLeft (5.0f);
        g.drawText (legend, l.withTrimmedBottom (r.getHeight() * 0.5f - 0.5f).translated (0.0f, 1.5f), juce::Justification::centredLeft, false);
        g.setFont (a.label (5.0f, 0.4f));
        g.drawText (tag, l.withTrimmedTop (r.getHeight() * 0.5f - 0.5f).translated (0.0f, -1.5f), juce::Justification::centredLeft, false);
    }
    g.setFont (a.label (5.5f, 0.2f));
    g.drawText (unit, unitArea.translated (0.0f, 1.0f), juce::Justification::centredLeft, false);
    drawGlowText (g, value, r.withRight (unitArea.getX() - 1.5f), juce::Justification::centredRight, a.screen (9.5f), col::screenText);
    if (! active) g.endTransparencyLayer();
}

// ---------------------------------------------------------------------------------------------------- display
void Display::setMatch (bool measuring, float p, float db, int count)
{
    const bool changed = measuring != matching || count != matchCount;
    if (matchCount >= 0 && count != matchCount) resultUntil = juce::Time::getMillisecondCounter() + 2500;   // new result
    matchCount = count;
    if (measuring && ! matching) { std::fill (std::begin (roll), std::end (roll), 0.0f); rollPos = 0; }
    matching = measuring; progress = p; matchDb = db;
    if (changed || measuring) repaint();                // the roll moves every frame while measuring
}

void Display::refresh()
{
    auto get = [this] (const char* id) { return state.getRawParameterValue (id)->load(); };
    const std::array<float, 6> key { get ("mode"), get ("morphB"), get ("drive"), get ("character"), get ("delta"),
                                     dynamicBadge ? 1.0f : 0.0f };
    const bool result = juce::Time::getMillisecondCounter() < resultUntil;
    if (key != lastKey || result != showingResult) { lastKey = key; showingResult = result; repaint(); }
}

void Display::pushRoll (const float* v, int n)
{
    for (int i = 0; i < n; ++i)
    {
        roll[rollPos] = v[i];
        rollPos = (rollPos + 1) % rollLen;
    }
}

void Display::paintGraticule (juce::Graphics& g, juce::Rectangle<float> s)
{
    g.setColour (col::phosphorDim.withAlpha (0.35f));
    for (int i = 1; i < 8; ++i)
    {
        const float x = s.getX() + s.getWidth() * (float) i / 8.0f, y = s.getY() + s.getHeight() * (float) i / 8.0f;
        g.drawLine (x, s.getY() + 3.0f, x, s.getBottom() - 3.0f, 0.6f);
        g.drawLine (s.getX() + 3.0f, y, s.getRight() - 3.0f, y, 0.6f);
    }
    for (int i = 1; i < 40; ++i)
    {
        const float x = s.getX() + s.getWidth() * (float) i / 40.0f, y = s.getY() + s.getHeight() * (float) i / 40.0f;
        g.drawLine (x, s.getCentreY() - 1.5f, x, s.getCentreY() + 1.5f, 0.6f);
        g.drawLine (s.getCentreX() - 1.5f, y, s.getCentreX() + 1.5f, y, 0.6f);
    }
}

static void strokeGlow (juce::Graphics& g, const juce::Path& p, juce::Colour c, float w)
{
    g.setColour (c.withAlpha (0.10f));
    g.strokePath (p, juce::PathStrokeType (w + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c.withAlpha (0.22f));
    g.strokePath (p, juce::PathStrokeType (w + 1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void Display::paintCurve (juce::Graphics& g, juce::Rectangle<float> s)
{
    auto get = [this] (const char* id) { return state.getRawParameterValue (id)->load(); };
    const int mode = juce::roundToInt (get ("mode"));
    const int morphB = juce::roundToInt (get ("morphB"));
    const double drive = std::pow (10.0, get ("drive") / 20.0), ch = get ("character") / 100.0;
    const bool deltaOn = get ("delta") > 0.5f;

    constexpr float R = 2.0f;                           // axes from -2 to +2 (0 dBFS = +-1)
    const auto b = s.reduced (6.0f);
    auto X = [&] (double v) { return b.getX() + (float) ((v + R) / (2 * R)) * b.getWidth(); };
    auto Y = [&] (double v) { return b.getBottom() - (float) ((v + R) / (2 * R)) * b.getHeight(); };

    const float dash[] = { 2.0f, 2.0f };
    g.setColour (col::phosphor.withAlpha (0.25f));
    g.drawDashedLine ({ X (-R), Y (-R), X (R), Y (R) }, dash, 2, 0.7f);          // unity
    g.setColour (col::scaleOver.withAlpha (0.45f));
    g.drawDashedLine ({ b.getX(), Y (1.0), b.getRight(), Y (1.0) }, dash, 2, 0.7f);  // 0 dBFS
    g.drawDashedLine ({ b.getX(), Y (-1.0), b.getRight(), Y (-1.0) }, dash, 2, 0.7f);

    juce::Path p, dp;
    const int n = juce::jmax (2, (int) b.getWidth() * 2);
    for (int i = 0; i <= n; ++i)
    {
        const double x = -R + 2.0 * R * i / n;
        const double y = juce::jlimit (-(double) R, (double) R, ec::staticShape (mode, x * drive, ch, morphB));
        const double yd = juce::jlimit (-(double) R, (double) R, ec::staticShape (mode, x * drive, ch, morphB) - x * drive);
        if (i == 0) { p.startNewSubPath (X (x), Y (y)); dp.startNewSubPath (X (x), Y (yd)); }
        else { p.lineTo (X (x), Y (y)); dp.lineTo (X (x), Y (yd)); }
    }
    strokeGlow (g, p, deltaOn ? col::phosphor.withAlpha (0.4f) : col::phosphor, 1.4f);
    if (deltaOn) strokeGlow (g, dp, col::delta, 1.4f);   // what the clipper removes (or adds)
}

void Display::paintRoll (juce::Graphics& g, juce::Rectangle<float> s)
{
    const float x0 = s.getX() + 6.0f, x1 = s.getRight() - 6.0f, cy = s.getCentreY(), amp = s.getHeight() * 0.36f;
    float peak = 0.05f;
    for (float v : roll) peak = juce::jmax (peak, std::abs (v));
    const float gain = 1.0f / peak;                      // fills the screen whatever the level
    constexpr int segs = 8;                              // persistence: older parts dimmer
    for (int sgi = 0; sgi < segs; ++sgi)
    {
        juce::Path p;
        const int a = sgi * rollLen / segs, b = juce::jmin (rollLen - 1, (sgi + 1) * rollLen / segs);
        for (int j = a; j <= b; ++j)
        {
            const float v = roll[(rollPos + j) % rollLen] * gain;
            const juce::Point<float> pt (x0 + (x1 - x0) * (float) j / (float) (rollLen - 1), cy - v * amp);
            if (j == a) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        const float op = 0.15f + 0.85f * std::pow ((float) (sgi + 1) / segs, 1.6f);
        strokeGlow (g, p, col::phosphor.withAlpha (op), 1.2f);
    }
    const float last = roll[(rollPos + rollLen - 1) % rollLen] * gain;
    g.setColour (juce::Colour (0xffe8ffe9));
    g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ x1, cy - last * amp }));

    const int dots = 1 + (int) (juce::Time::getMillisecondCounter() / 330) % 3;
    drawGlowText (g, "MATCH" + juce::String::repeatedString (".", dots), s.reduced (8.0f, 5.0f).removeFromTop (12.0f),
                  juce::Justification::centredLeft, Assets::get().screen (9.0f), col::phosphor);
    const auto bar = juce::Rectangle<float> (s.getX() + 8.0f, s.getBottom() - 9.0f, s.getWidth() - 16.0f, 2.0f);
    g.setColour (col::phosphorDim.withAlpha (0.3f));
    g.fillRect (bar);
    g.setColour (col::phosphor);
    g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, progress)));
}

void Display::paint (juce::Graphics& g)
{
    const auto s = getLocalBounds().toFloat();
    juce::Path clip;
    clip.addRoundedRectangle (s, 8.0f);
    g.reduceClipRegion (clip);
    paintGraticule (g, s);
    if (matching) { paintRoll (g, s); return; }
    paintCurve (g, s);
    const auto& a = Assets::get();
    if (dynamicBadge)
        drawGlowText (g, "DYN", s.reduced (8.0f, 5.0f).removeFromTop (12.0f), juce::Justification::centredRight, a.screen (8.0f),
                      col::phosphorDim);
    if (juce::Time::getMillisecondCounter() < resultUntil)
        drawGlowText (g, "OUTPUT " + juce::String (matchDb > 0 ? "+" : "") + juce::String (matchDb, 1) + " dB",
                      s.reduced (8.0f, 5.0f).removeFromTop (12.0f), juce::Justification::centredLeft, a.screen (9.0f), col::phosphor);
}

// ---------------------------------------------------------------------------------------------------- about
void AboutOverlay::paint (juce::Graphics& g)
{
    const auto& a = Assets::get();
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    const auto box = getLocalBounds().toFloat().withSizeKeepingCentre (300.0f, 150.0f);
    drawGlass (g, box, 4.0f);
    auto t = box.reduced (16.0f, 14.0f);
    juce::String version (JucePlugin_VersionString);       // "1.0.0" -> "1.0"
    if (version.endsWith (".0") && version.retainCharacters (".").length() == 2) version = version.dropLastCharacters (2);
    drawGlowText (g, "EVERY CLIPPER " + version, t.removeFromTop (18.0f), juce::Justification::centred,
                  a.screen (12.0f), col::screenText);
    g.setColour (juce::Colour (0xffc9c9c2));
    g.setFont (a.label (8.0f, 0.4f));
    for (auto line : { "ANOTR FUCKN PLUGN", "", "Free software, GPL-3.0-or-later", "Fonts: Fira Sans (SIL OFL 1.1), DejaVu Sans Mono", "" })
        g.drawText (line, t.removeFromTop (14.0f), juce::Justification::centred, false);
    updateArea = t.removeFromTop (14.0f);
    if (updateHighlight)
        drawGlowText (g, updateLine, updateArea, juce::Justification::centred, a.label (8.0f, 0.4f), col::amber);
    else
    {
        g.setColour (juce::Colour (0xffc9c9c2));
        g.drawText (updateLine, updateArea, juce::Justification::centred, false);
    }
    g.setColour (juce::Colour (0xff8a8a84));
    g.drawText ("Click elsewhere to close", t.removeFromTop (14.0f), juce::Justification::centred, false);
}

// ---------------------------------------------------------------------------------------------------- editor
void EveryClipperEditor::Background::paint (juce::Graphics& g)
{
    const auto& a = Assets::get();
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    if (a.panel.isValid())
        g.drawImage (a.panel, juce::Rectangle<float> ((float) designW, (float) designH));
    else
        g.fillAll (juce::Colour (0xffc4c3bc));

    g.setColour (col::ink);
    g.setFont (a.title());
    g.drawText ("EVERY CLIPPER", juce::Rectangle<float> (titleX, 13.0f, 300.0f, 28.0f), juce::Justification::centredLeft, false);

    g.setFont (a.label (8.0f, 0.8f));
    auto nameLeftOf = [&] (const char* t, float right, float centreY)
    {
        g.drawText (t, juce::Rectangle<float> (right - 80.0f, centreY - 6.0f, 80.0f, 12.0f), juce::Justification::centredRight, false);
    };
    nameLeftOf ("MODE", namesRight, modeRect.getCentreY());
    if (showModeB) nameLeftOf ("MODE B", namesRight, modeBRect.getCentreY());
    nameLeftOf ("DELTA", namesRight, deltaCentre.y);
    nameLeftOf ("MATCH", namesRight, matchCentre.y);
    nameLeftOf ("UNITY", unityNameRight, unityCentre.y);
}

EveryClipperEditor::EveryClipperEditor (EveryClipperProcessor& p)
    : AudioProcessorEditor (&p), proc (p), display (p.apvts),
      drive (p.apvts, ecid::drive, "Drive"), character (p.apvts, ecid::character, "Character"),
      mix (p.apvts, ecid::mix, "Mix"), output (p.apvts, ecid::output, "Output")
{
    // Read the saved size first: setResizeLimits() below resizes the (still empty) editor to the minimum,
    // and resized() would overwrite it (that is why it opened at 75 %).
    const float savedScale = juce::jlimit (0.75f, 2.0f, proc.uiScale.load());
    setLookAndFeel (&lnf);
    lnf.menuParent = this;
    content.setBounds (0, 0, designW, designH);
    addAndMakeVisible (content);
    background.setBounds (0, 0, designW, designH);
    content.addAndMakeVisible (background);

    // power / bypass
    lamp.setTooltip ("Power: lit = on. Click to bypass the plugin");
    lampAtt = std::make_unique<juce::ButtonParameterAttachment> (*p.apvts.getParameter (ecid::bypass), lamp);
    lamp.setBounds (centred (lampCentre, lampD * 2.6f, lampD * 2.6f));
    content.addAndMakeVisible (lamp);

    menu.setTooltip ("Oversampling, stereo link, loudness, updates, user manual, about");
    menu.onClick = [this] { showMainMenu(); };
    menu.setBounds (731, 14, 26, 26);
    content.addAndMakeVisible (menu);

    // keys and their padlocks (right-click a key to show its padlock)
    delta.setClickingTogglesState (true);
    delta.setTooltip ("Delta: hear only what the clipper changes (output minus the same signal without clipping)");
    deltaAtt = std::make_unique<juce::ButtonParameterAttachment> (*p.apvts.getParameter (ecid::delta), delta);
    delta.onStateChange = [this] { delta.setLit (delta.getToggleState()); display.repaint(); };
    unity.setClickingTogglesState (true);
    unity.setTooltip ("Unity (auto gain): the output stays at the input level whatever the drive");
    unityAtt = std::make_unique<juce::ButtonParameterAttachment> (*p.apvts.getParameter (ecid::autoGain), unity);
    unity.onStateChange = [this] { unity.setLit (unity.getToggleState()); };
    match.setTooltip ("Match: measures 3 s of playback, then sets Output so the output is as loud as the input "
                      "(opens Output's padlock). Click again to cancel");
    match.onClick = [this] { proc.toggleMatch(); };
    delta.setBounds (centred (deltaCentre, keySize, keySize));
    unity.setBounds (centred (unityCentre, keySize, keySize));
    match.setBounds (centred (matchCentre, keySize, keySize));
    truePeak.setClickingTogglesState (true);
    truePeak.setTooltip ("True peak: last stage, after Mix and Output; keeps the output under 0 dBTP (lit = on)");
    truePeakAtt = std::make_unique<juce::ButtonParameterAttachment> (*p.apvts.getParameter (ecid::truePeak), truePeak);
    truePeak.onStateChange = [this] { truePeak.setLit (truePeak.getToggleState()); };
    truePeak.setBounds (truePeakRect.toNearestInt());
    for (auto* k : { &delta, &unity, &match, &truePeak }) content.addAndMakeVisible (*k);

    // padlocks of the keys: right of the key
    deltaLock.setBounds (centred ({ deltaCentre.x + keySize * 0.5f + 9.0f, deltaCentre.y }, 12.0f, 11.0f));
    unityLock.setBounds (centred ({ unityCentre.x + keySize * 0.5f + 9.0f, unityCentre.y }, 12.0f, 11.0f));
    content.addAndMakeVisible (deltaLock);
    content.addAndMakeVisible (unityLock);
    deltaLock.getToggleStateValue().referTo (p.locks.getPropertyAsValue ("lock_" + ecid::delta, nullptr));
    unityLock.getToggleStateValue().referTo (p.locks.getPropertyAsValue ("lock_" + ecid::autoGain, nullptr));

    vu.setBounds (vuRect.toNearestInt());
    content.addAndMakeVisible (vu);

    modeScreen.setBounds (modeRect.toNearestInt());
    modeScreen.onClick = [this] { showModeMenu(); };
    modeScreen.onStep = [this] (int d) { stepChoice (ecid::mode, ec::numModes, d); };
    modeScreen.setTooltip ("Clipping mode: < > previous / next, click the name for the list");
    modeBScreen.setBounds (modeBRect.toNearestInt());
    modeBScreen.onClick = [this] { showModeBMenu(); };
    modeBScreen.onStep = [this] (int d) { stepChoice (ecid::morphB, EveryClipperProcessor::morphNames().size(), d); };
    modeBScreen.setTooltip ("Mode B: the mode Morph goes to (Morph only); < > previous / next");
    content.addAndMakeVisible (modeScreen);
    content.addAndMakeVisible (modeBScreen);

    display.setBounds (screenRect.toNearestInt());
    display.setTooltip ("Transfer curve (input across, output up; dashed: 0 dBFS)");
    content.addAndMakeVisible (display);

    ecui::Knob* knobs[] = { &drive, &character, &mix, &output };
    for (int i = 0; i < 4; ++i)
    {
        auto& k = *knobs[i];
        k.place ({ knobX[i], knobY }, knobNameBaseline);
        k.onChange = [this] { display.repaint(); };
        k.slider.setTooltip ("Drag up / down (Shift: fine). Option-click: default");
        k.lock.getToggleStateValue().referTo (p.locks.getPropertyAsValue ("lock_" + EveryClipperProcessor::knobIds()[i], nullptr));
        content.addAndMakeVisible (k.slider);
        content.addAndMakeVisible (k.name);
        content.addAndMakeVisible (k.lock);
    }

    clipReadout.setBounds (clipRect.toNearestInt());
    clipReadout.setTooltip ("Most clipping since the last reset (dB). Click to reset");
    clipReadout.onClick = [this] { clipHold = 0.0f; clipReadout.setValue ("0.0"); };
    intReadout.setBounds (intRect.toNearestInt());
    intReadout.setTooltip ("Integrated loudness (EBU R128) of the output, or Pre (menu > Loudness). Click to restart; restarts when playback starts");
    intReadout.onClick = [this] { proc.resetLoudness(); };
    shortReadout.setBounds (shortRect.toNearestInt());
    shortReadout.setTooltip ("Short-term loudness (3 s window, EBU R128) of the output, or Pre (menu > Loudness)");
    for (auto* r : { &clipReadout, &intReadout, &shortReadout }) content.addAndMakeVisible (*r);
    clipReadout.setValue ("0.0");

    about.setBounds (0, 0, designW, designH);
    about.onUpdateClick = [this]
    {
        if (updates->getStatus() == ec::UpdateChecker::Status::available) updates->getDownload().launchInDefaultBrowser();
        else updates->checkNow();
    };
    updates->checkIfDue();                              // at most once a day, in the background
    content.addChildComponent (about);

    // Resizable at the design ratio, 75 % to 200 % (limits exactly at the ratio: 585 x 231, 1560 x 616).
    // Our own invisible corner sets one width and derives the height, so the size never jumps; the host
    // may still resize (the constrainer keeps the ratio there).
    setResizable (true, false);
    setResizeLimits (designW * 3 / 4, designH * 3 / 4, designW * 2, designH * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) designW / designH);
    corner.getWidthNow = [this] { return getWidth(); };
    corner.setWidthNow = [this] (int w) { setWidthKeepingRatio (w); };
    addAndMakeVisible (corner);
    constructed = true;
    setWidthKeepingRatio (juce::roundToInt ((float) designW * savedScale));

    delta.setLit (delta.getToggleState());
    unity.setLit (unity.getToggleState());
    truePeak.setLit (truePeak.getToggleState());
    updateModeDependent();
    startTimerHz (30);
}

EveryClipperEditor::~EveryClipperEditor()
{
    stopTimer();
    lnf.menuParent = nullptr;
    setLookAndFeel (nullptr);
}

void EveryClipperEditor::setWidthKeepingRatio (int w)
{
    w = juce::jlimit (designW * 3 / 4, designW * 2, w);
    const int h = juce::roundToInt ((double) w * designH / designW);
    if (w != getWidth() || h != getHeight()) setSize (w, h);
}

void EveryClipperEditor::resized()
{
    // never distorted: if a host forces another shape, the design is scaled to fit and centred
    const float s = juce::jmin ((float) getWidth() / (float) designW, (float) getHeight() / (float) designH);
    content.setTransform (juce::AffineTransform::scale (s).translated (0.5f * ((float) getWidth() - designW * s),
                                                                     0.5f * ((float) getHeight() - designH * s)));
    corner.setBounds (getWidth() - 18, getHeight() - 18, 18, 18);
    corner.toFront (false);
    if (constructed) proc.uiScale = s;
}

void EveryClipperEditor::setParam (const juce::String& id, float plainValue)
{
    if (auto* prm = proc.apvts.getParameter (id))
    {
        const float v = prm->convertTo0to1 (plainValue);
        if (std::abs (prm->getValue() - v) < 1e-6f) return;
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (v);
        prm->endChangeGesture();
    }
}

// Whole list below the target, one column, compact rows; inside the plugin window.
juce::PopupMenu::Options EveryClipperEditor::menuOptions (juce::Component& target)
{
    return juce::PopupMenu::Options().withTargetComponent (&target).withParentComponent (this)
                                     .withMaximumNumColumns (1).withStandardItemHeight (18)
                                     .withPreferredPopupDirection (juce::PopupMenu::Options::PopupDirection::downwards);
}

void EveryClipperEditor::showModeMenu()
{
    const int current = juce::roundToInt (proc.apvts.getRawParameterValue (ecid::mode)->load());
    juce::PopupMenu m;
    const char* lastGroup = "";
    for (int i = 0; i < ec::numModes; ++i)
    {
        const auto& info = ec::modeInfo (i);
        if (std::strcmp (info.group, lastGroup) != 0) { m.addSectionHeader (info.group); lastGroup = info.group; }
        m.addItem (i + 1, info.name, true, i == current);
    }
    m.showMenuAsync (menuOptions (modeScreen),
                     [safe = juce::Component::SafePointer<EveryClipperEditor> (this)] (int r)
                     { if (safe != nullptr && r > 0) { safe->setParam (ecid::mode, (float) (r - 1)); safe->updateModeDependent(); } });
}

// Mode / Mode B arrows: previous / next in the menu's order, wrapping around (same as choosing it in the menu)
void EveryClipperEditor::stepChoice (const juce::String& id, int count, int step)
{
    const int now = juce::roundToInt (proc.apvts.getRawParameterValue (id)->load());
    setParam (id, (float) ((now + step + count) % count));
    updateModeDependent();
}

void EveryClipperEditor::showModeBMenu()
{
    const int current = juce::roundToInt (proc.apvts.getRawParameterValue (ecid::morphB)->load());
    juce::PopupMenu m;
    const auto& names = EveryClipperProcessor::morphNames();
    for (int i = 0; i < names.size(); ++i) m.addItem (i + 1, names[i], true, i == current);
    m.showMenuAsync (menuOptions (modeBScreen),
                     [safe = juce::Component::SafePointer<EveryClipperEditor> (this)] (int r)
                     { if (safe != nullptr && r > 0) { safe->setParam (ecid::morphB, (float) (r - 1)); safe->updateModeDependent(); } });
}

void EveryClipperEditor::showMainMenu()
{
    auto get = [this] (const juce::String& id) { return proc.apvts.getRawParameterValue (id)->load(); };
    juce::PopupMenu os, link, loud, m;
    const int osNow = juce::roundToInt (get (ecid::oversampling));
    const int minOs = ec::minOversampling (juce::roundToInt (get (ecid::mode)));
    const char* osNames[] = { "Off", "2x", "4x", "8x", "16x" };
    const int osFactors[] = { 1, 2, 4, 8, 16 };
    for (int i = 0; i < 5; ++i)
    {
        juce::String t = osNames[i];
        if (osFactors[i] < minOs) t << "  (this mode runs at " << minOs << "x)";
        os.addItem (100 + i, t, true, i == osNow);
    }
    const float linkNow = get (ecid::stereoLink);
    const float linkSteps[] = { 0.0f, 25.0f, 50.0f, 75.0f, 100.0f };
    const char* linkNames[] = { "Unlinked (0 %)", "25 %", "50 %", "75 %", "Linked (100 %)" };
    for (int i = 0; i < 5; ++i) link.addItem (200 + i, linkNames[i], true, std::abs (linkNow - linkSteps[i]) < 12.5f);
    const bool preNow = get (ecid::loudnessPre) > 0.5f;
    loud.addItem (300, "Post (the output)", true, ! preNow);
    loud.addItem (301, "Pre (clipper output, normalised to 0 dBFS)", true, preNow);
    if (updates->getStatus() == ec::UpdateChecker::Status::available)
    {
        m.addItem (500, "Update available: " + updates->getLatest() + " - Download");
        m.addSeparator();
    }
    m.addSubMenu ("Oversampling", os);
    m.addSubMenu ("Stereo link", link);
    m.addSubMenu ("Loudness", loud);
    m.addSeparator();
    const auto manual = manualFile();
    m.addItem (510, "Check for updates automatically", true, updates->isAutoCheckOn());
    m.addItem (350, "User Manual", manual.existsAsFile());
    m.addItem (400, "About Every Clipper");
    m.showMenuAsync (menuOptions (menu),
                     [safe = juce::Component::SafePointer<EveryClipperEditor> (this), linkSteps] (int r)
                     {
                         auto* ed = safe.getComponent();
                         if (ed == nullptr) return;               // editor closed while the menu was open
                         if (r >= 100 && r < 105) ed->setParam (ecid::oversampling, (float) (r - 100));
                         else if (r >= 200 && r < 205) ed->setParam (ecid::stereoLink, linkSteps[r - 200]);
                         else if (r == 300 || r == 301) ed->setParam (ecid::loudnessPre, r == 301 ? 1.0f : 0.0f);
                         else if (r == 500) ed->updates->getDownload().launchInDefaultBrowser();
                         else if (r == 510) ed->updates->setAutoCheck (! ed->updates->isAutoCheckOn());
                         else if (r == 350) manualFile().startAsProcess();     // opens in Preview
                         else if (r == 400) { ed->about.setVisible (true); ed->about.toFront (false); }
                     });
}

void EveryClipperEditor::updateModeDependent()
{
    const int mode = juce::roundToInt (proc.apvts.getRawParameterValue (ecid::mode)->load());
    const auto& info = ec::modeInfo (mode);
    modeScreen.setText (info.name, true);
    const bool morph = mode == ec::Morph;
    const int b = juce::roundToInt (proc.apvts.getRawParameterValue (ecid::morphB)->load());
    modeBScreen.setText (EveryClipperProcessor::morphNames()[b], morph);
    if (background.showModeB != morph) { background.showModeB = morph; background.repaint(); }
    const bool hasChar = info.character[0] != 0;
    character.setName (hasChar ? info.character : "Character");
    character.setActive (hasChar);
    display.setDynamicBadge (info.dynamic);
    lastMode = mode;
}

void EveryClipperEditor::timerCallback()
{
    updateModeDependent();                            // cheap; follows automation and presets
    {
        using S = ec::UpdateChecker::Status;
        const auto st = updates->getStatus();
        menu.setDot (st == S::available);
        about.setUpdateLine (st == S::available ? "Update available: " + updates->getLatest() + " - click to download"
                           : st == S::checking  ? juce::String ("Checking for updates...")
                           : st == S::upToDate  ? juce::String ("Up to date - click to check again")
                                                : juce::String ("Click to check for updates"),
                             st == S::available);
    }
    delta.setLit (delta.getToggleState());
    unity.setLit (unity.getToggleState());
    truePeak.setLit (truePeak.getToggleState());

    for (auto* k : { &drive, &character, &mix, &output }) k->tick();

    const bool stereo = proc.getTotalNumOutputChannels() > 1;
    vu.setLevels (proc.fetchInPeak (0), proc.fetchInPeak (1), stereo);

    clipHold = juce::jmax (clipHold, proc.fetchClipDb());
    clipReadout.setValue (juce::String (clipHold, 1));
    // loudness: always measuring; Pre (after Mix, unity gain) is marked in the legends
    const bool pre = proc.apvts.getRawParameterValue (ecid::loudnessPre)->load() > 0.5f;
    intReadout.setTag (pre ? "PRE" : "");
    shortReadout.setTag (pre ? "PRE" : "");
    intReadout.setValue (lufsText (proc.getIntegratedLufs()));
    shortReadout.setValue (lufsText (proc.getShortTermLufs()));

    const int n = proc.readRoll (rollScratch.data(), (int) rollScratch.size());
    display.pushRoll (rollScratch.data(), n);
    const bool measuring = proc.isMatching();
    const int count = proc.getMatchCount();
    display.setMatch (measuring, proc.getMatchProgress(), proc.getLastMatchDb(), count);
    display.refresh();
    const auto now = juce::Time::getMillisecondCounter();
    if (lastMatchCount >= 0 && count != lastMatchCount) matchLitUntil = now + 2500;   // result applied to Output
    lastMatchCount = count;
    match.setLit (measuring ? ((now / 250) % 2 == 0) : now < matchLitUntil);

}
