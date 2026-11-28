// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
// Interface (2026-11-27 redesign, design/layout.json): a 780 x 308 faceplate rendered in Blender
// (design/gui), knobs from a Blender filmstrip, everything that moves or is text drawn here. The whole
// design is laid out in its own 780 x 308 coordinates and scaled to the window, which keeps that ratio.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "UpdateChecker.h"

namespace ecui
{
    // Design grid (layout board, mockup v14).
    constexpr int designW = 780, designH = 308;

    namespace col
    {
        const juce::Colour ink { 0xff2b2a26 }, dot { 0xff1e1d1a }, dotLit { 0xff8dff6a },
                           phosphor { 0xff9dffb0 }, phosphorDim { 0xff5fae74 }, screenText { 0xff8dff9e },
                           ledGreen { 0xff46ff6e }, ledGreenOff { 0xff12301a }, ledRed { 0xffff3b2f },
                           ledRedOff { 0xff3a1512 }, ledYellow { 0xffffd23a }, ledYellowOff { 0xff3a3112 },
                           scale { 0xffd8d8d2 }, scaleOver { 0xffe0603a },
                           frame { 0xff6f706b }, glassTop { 0xff16181a }, glassBottom { 0xff0a0b0c },
                           amber { 0xffffb648 }, amberOff { 0xff3d2810 }, pointer { 0xff5a3a1e },
                           delta { 0xffff8a4a };
    }

    // Images and fonts compiled into the plugin (design/gui, design/fonts). Owned by the open editors
    // (SharedResourcePointer): loaded when the first one opens, freed with the last one, never left to
    // static destruction at unload. get() is only valid while an editor exists.
    struct Assets
    {
        Assets();
        ~Assets();
        static const Assets& get();
        juce::Image panel, knobStrip, lampOn, lampOff;
        std::vector<juce::Image> knobFrames;                         // the strip cut into its frames
        juce::Typeface::Ptr semiBold, bold, mono;
        juce::Font label (float px, float tracking = 0.8f) const;     // Fira Sans SemiBold, px = CSS size
        juce::Font title() const;
        juce::Font screen (float px) const;                            // DejaVu Sans Mono
    };

    // Dark glass window in a grey frame (mode screens, readouts, VU).
    void drawGlass (juce::Graphics&, juce::Rectangle<float>, float radius = 2.0f);
    // Text with a soft phosphor glow.
    void drawGlowText (juce::Graphics&, const juce::String&, juce::Rectangle<float>, juce::Justification,
                       const juce::Font&, juce::Colour);

    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();
        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                               float start, float end, juce::Slider&) override;
        juce::Font getPopupMenuFont() override { return juce::Font (juce::FontOptions (13.0f)); }
        // Compact group headings, so the whole mode list fits under the screen of a 308 px window.
        void getIdealPopupMenuSectionHeaderSizeWithOptions (const juce::String& text, int standardMenuItemHeight, int& w, int& h,
                                                            const juce::PopupMenu::Options& o) override
        {
            getIdealPopupMenuItemSizeWithOptions (text, false, standardMenuItemHeight, w, h, o);
            h += 4;
        }
        juce::Font getLabelFont (juce::Label&) override { return Assets::get().label (9.5f, 1.2f); }
        // Menus open inside the plugin window: in Logic a separate popup window does not always get the
        // first click (it only activates), so changing mode could take several clicks.
        juce::Component* getParentComponentForMenuOptions (const juce::PopupMenu::Options& o) override
        {
            if (auto* p = o.getParentComponent()) return p;
            return menuParent;
        }
        juce::Component* menuParent = nullptr;
    };

    // Tiny padlock, always visible: locked = the control keeps its value when the mode changes.
    class LockIcon : public juce::Button
    {
    public:
        LockIcon() : juce::Button ("lock") { setClickingTogglesState (true); setTooltip ("Lock: keep this value when the mode changes"); }
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    };

    // Rotary knob: dot ring (the dot at the value lights up), Blender filmstrip, pointer. Drag up / down,
    // Shift = fine, Option-click = default. The name under it shows the value while hovered or dragged;
    // double-click the name to type a value.
    // Rotary knob dragged up / down: 180 px (design) for the whole range; Shift = 20 times finer, whatever the
    // mouse speed. Moves are relative, so pressing or releasing Shift mid-drag never makes the knob jump.
    class FineSlider : public juce::Slider
    {
    public:
        static constexpr double pixelsForRange = 180.0, fineFactor = 20.0;
        void mouseDown (const juce::MouseEvent& e) override
        {
            juce::Slider::mouseDown (e);                       // gesture start, Option-click = default
            dragging = isEnabled() && ! e.mods.isPopupMenu() && ! e.mods.isAltDown();
            lastY = e.position.y;
            proportion = valueToProportionOfLength (getValue());
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! dragging) return;
            const double k = e.mods.isShiftDown() ? fineFactor : 1.0;
            proportion = juce::jlimit (0.0, 1.0, proportion + (double) (lastY - e.position.y) / (pixelsForRange * k));
            lastY = e.position.y;
            setValue (proportionOfLengthToValue (proportion), juce::sendNotificationSync);
        }
    private:
        bool dragging = false;
        float lastY = 0.0f;
        double proportion = 0.0;
    };

    class Knob : public juce::Component
    {
    public:
        Knob (juce::AudioProcessorValueTreeState&, const juce::String& paramId, const juce::String& name);
        void setName (const juce::String& n) { nameText = n; refresh(); }
        void setActive (bool a);
        void place (juce::Point<float> centre, float nameBaseline);   // design coordinates
        void tick();                                                   // timer: name / value
        FineSlider slider;
        LockIcon lock;
        juce::Label name;
        std::function<void()> onChange;
    private:
        void refresh();
        juce::String nameText;
        bool active = true;
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    // Bakelite push key: square with an amber lamp in its cap, or, with a legend, a wide key whose
    // engraved legend is backlit amber when lit.
    class Key : public juce::Button
    {
    public:
        explicit Key (const juce::String& n, const juce::String& legendText = {}) : juce::Button (n), legend (legendText) {}
        void setLit (bool l) { if (l != lit) { lit = l; repaint(); } }
        bool isLit() const { return lit; }
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) return;                  // right-click does not press the key
            juce::Button::mouseDown (e);
        }
    private:
        bool lit = false;
        juce::String legend;
    };

    // Power / bypass lamp (red jewel): lit = plugin on.
    class Lamp : public juce::Button
    {
    public:
        Lamp() : juce::Button ("Power") { setClickingTogglesState (true); }
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        bool hitTest (int x, int y) override { return getLocalBounds().toFloat().getCentre().getDistanceFrom ({ (float) x, (float) y }) <= 17.0f; }
    };

    // Three-bar menu button.
    class MenuButton : public juce::Button
    {
    public:
        MenuButton() : juce::Button ("Menu") {}
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        void setDot (bool d) { if (d != dot) { dot = d; repaint(); } }     // amber dot: an update is available
    private:
        bool dot = false;
    };

    // Input VU: two rows (L, R) of square LEDs, -36 to +12 dB, green up to 0 dB, red above, with a
    // peak hold.
    class VuMeter : public juce::Component
    {
    public:
        void setLevels (float peakL, float peakR, bool stereo);      // linear peaks since the last frame
        void paint (juce::Graphics&) override;
    private:
        struct Row { float shown = -100.0f, hold = -100.0f; int holdFrames = 0; };
        Row rows[2];
        bool twoRows = true;
    };

    // Mode / Mode B screen: green text on dark glass, click for the list.
    class ModeScreen : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        void setText (const juce::String& t, bool enabled);
        void paint (juce::Graphics&) override;
        // < and > at the ends step to the previous / next mode (onStep), the name opens the menu (onClick)
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! on || ! getLocalBounds().contains (e.getPosition())) return;
            const int step = e.position.x < arrowZone ? -1 : (e.position.x > (float) getWidth() - arrowZone ? 1 : 0);
            if (step != 0) { if (onStep) onStep (step); }
            else if (onClick) onClick();
        }
        std::function<void()> onClick;
        std::function<void (int)> onStep;
        static constexpr float arrowZone = 17.0f;
    private:
        juce::String text;
        bool on = true;
    };

    // Small number window: legend, value, unit.
    class Readout : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Readout (juce::String legend_, juce::String unit_) : legend (std::move (legend_)), unit (std::move (unit_)) {}
        void setValue (const juce::String& v) { if (v != value) { value = v; repaint(); } }
        void setTag (const juce::String& t) { if (t != tag) { tag = t; repaint(); } }   // small line under the legend
        void setActive (bool a) { if (a != active) { active = a; setMouseCursor (a && onClick ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); repaint(); } }
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent& e) override { if (active && onClick && getLocalBounds().contains (e.getPosition())) onClick(); }
        std::function<void()> onClick;
    private:
        juce::String legend, unit, value { "--.-" }, tag;
        bool active = true;
    };

    // Oscilloscope screen: graticule and transfer curve; while Match measures, the input rolls across the
    // screen (roll mode) with the progress at the bottom; then the correction is shown for a moment.
    class Display : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Display (juce::AudioProcessorValueTreeState& s) : state (s) {}
        void paint (juce::Graphics&) override;
        void setDynamicBadge (bool b) { if (b != dynamicBadge) { dynamicBadge = b; repaint(); } }
        void setMatch (bool measuring, float progress, float lastDb, int count);
        void refresh();                          // timer: repaints only when the curve or the animation changes
        void pushRoll (const float* v, int n);
    private:
        void paintGraticule (juce::Graphics&, juce::Rectangle<float>);
        void paintCurve (juce::Graphics&, juce::Rectangle<float>);
        void paintRoll (juce::Graphics&, juce::Rectangle<float>);
        juce::AudioProcessorValueTreeState& state;
        bool dynamicBadge = false, matching = false;
        float progress = 0.0f, matchDb = 0.0f;
        int matchCount = -1;
        std::array<float, 6> lastKey { -1, -1, -1, -1, -1, -1 };     // mode, Mode B, drive, character, delta, badge
        bool showingResult = false;
        juce::uint32 resultUntil = 0;
        static constexpr int rollLen = 270;                         // 0.9 s at 300 values per second
        float roll[rollLen] {};
        int rollPos = 0;
    };

    class AboutOverlay : public juce::Component
    {
    public:
        void paint (juce::Graphics&) override;
        // the update line acts (download / check again); a click anywhere else closes
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (updateArea.contains (e.position) && onUpdateClick) onUpdateClick();
            else setVisible (false);
        }
        void setUpdateLine (const juce::String& t, bool highlight)
        {
            if (t != updateLine || highlight != updateHighlight) { updateLine = t; updateHighlight = highlight; repaint(); }
        }
        std::function<void()> onUpdateClick;
    private:
        juce::String updateLine;
        bool updateHighlight = false;
        juce::Rectangle<float> updateArea;
    };
}

namespace ecui
{
    // Invisible resize handle in the bottom-right corner: one width from the diagonal drag, the height
    // always follows it, so the window never jumps between width-led and height-led sizes.
    class CornerResizer : public juce::Component
    {
    public:
        std::function<int()> getWidthNow;
        std::function<void (int)> setWidthNow;
        CornerResizer() { setMouseCursor (juce::MouseCursor::BottomRightCornerResizeCursor); setRepaintsOnMouseActivity (false); }
        void mouseDown (const juce::MouseEvent& e) override { start = e.getScreenPosition(); startW = getWidthNow ? getWidthNow() : 0; }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            const auto d = e.getScreenPosition() - start;
            const double dw = 0.5 * ((double) d.x + (double) d.y * (double) designW / (double) designH);
            if (setWidthNow) setWidthNow (startW + juce::roundToInt (dw));
        }
    private:
        juce::Point<int> start;
        int startW = 0;
    };
}

class EveryClipperEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit EveryClipperEditor (EveryClipperProcessor&);
    ~EveryClipperEditor() override;

    void paint (juce::Graphics&) override {}
    void resized() override;

private:
    // Everything in design coordinates; scaled as a whole to the window.
    struct Content : public juce::Component {};
    // Faceplate and fixed lettering, cached as an image at the current size (redrawn only when the size or
    // the MODE B name changes, not under every meter frame).
    struct Background : public juce::Component
    {
        Background() { setBufferedToImage (true); setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics&) override;
        bool showModeB = false;                 // the MODE B name, only in Morph
    };

    void timerCallback() override;
    void updateModeDependent();
    void showModeMenu();
    void showModeBMenu();
    void stepChoice (const juce::String& id, int count, int step);
    void showMainMenu();
    void setParam (const juce::String& id, float plainValue);
    void setWidthKeepingRatio (int w);
    juce::PopupMenu::Options menuOptions (juce::Component& target);

    EveryClipperProcessor& proc;
    juce::SharedResourcePointer<ecui::Assets> assets;   // first member: built before, freed after everything
    ecui::LookAndFeel lnf;
    Content content;
    Background background;

    ecui::Lamp lamp;
    ecui::MenuButton menu;
    ecui::Key delta { "Delta" }, unity { "Unity" }, match { "Match" }, truePeak { "True peak", "TRUE PEAK" };
    ecui::LockIcon deltaLock, unityLock;
    ecui::VuMeter vu;
    ecui::ModeScreen modeScreen, modeBScreen;
    ecui::Display display;
    ecui::Knob drive, character, mix, output;
    ecui::Readout clipReadout { "CLIP", "dB" }, intReadout { "INT", "LUFS" }, shortReadout { "SHRT", "LUFS" };
    ecui::AboutOverlay about;
    juce::SharedResourcePointer<ec::UpdateChecker> updates;     // shared by all the plugin's windows
    ecui::CornerResizer corner;
    juce::uint32 matchLitUntil = 0;
    bool constructed = false;               // sizes set while building the editor are not saved
    int lastMatchCount = -1;
    std::unique_ptr<juce::ButtonParameterAttachment> lampAtt, deltaAtt, unityAtt, truePeakAtt;

    juce::TooltipWindow tooltips { this, 600 };
    int lastMode = -1;
    float clipHold = 0.0f;
    std::vector<float> rollScratch = std::vector<float> (4096);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EveryClipperEditor)
};
