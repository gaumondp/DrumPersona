// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "HoverTip.h"
#include "PluginProcessor.h"
#include "Readout.h"
#include "Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "ValueSlider.h"
#include <functional>
#include <memory>
#include <vector>

// The Fill dock: a per-part panel that follows the selected part.
// RF/TF (does a fill FIRE) sit fixed at the top; the ~24 fill dials are split
// into four COLLAPSIBLE groups in a juce::ConcertinaPanel (Density & focus /
// Structure / Length & kick / Toms & ending) so the user opens the group being
// tuned instead of scrolling a 30-row column.
//
// Zero == never for every additive dial (proven in dp_compose/fill_test).
class FillDock : public juce::Component
{
public:
    explicit FillDock (DrumPersonaProcessor& proc) : proc_ (proc)
    {
        resetBtn_.setButtonText (TRANS ("Reset to drummer"));
        resetBtn_.setTooltip (TRANS ("Drop this part's own fill and inherit the drummer's defaults"));
        resetBtn_.onClick = [this] {
            proc_.clearPartFillOverride (part_);
            load();
        };
        addAndMakeVisible (resetBtn_);

        scopeLabel_.setFont (dp::theme::font (11.0f));
        scopeLabel_.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (scopeLabel_);

        trgTitle_.setText (TRANS ("Trigger"), juce::dontSendNotification);
        trgTitle_.setFont (dp::theme::font (10.0f, juce::Font::bold));
        addAndMakeVisible (trgTitle_);
        trgTitle_.attachToComponent (&rfL_, false); // JUCE keeps the group title above its first caption
        rfL_.setText (TRANS ("Repetition fill (RF)"), juce::dontSendNotification);
        tfL_.setText (TRANS ("Transition fill (TF)"), juce::dontSendNotification);
        for (auto* l : { &rfL_, &tfL_ })
        {
            l->setFont (dp::theme::font (11.0f));
            addAndMakeVisible (*l);
        }
        rfL_.tipFrom (rfBox_); // hovering the caption explains the field
        tfL_.tipFrom (tfBox_);
        for (auto* b : { &rfBox_, &tfBox_ })
        {
            b->addItem (TRANS ("auto"), 1);
            b->addItem (TRANS ("on"), 2);
            b->addItem (TRANS ("off"), 3);
            addAndMakeVisible (*b);
        }
        rfBox_.setTooltip (TRANS ("Play a fill when this part repeats (auto = style default)"));
        tfBox_.setTooltip (TRANS ("Play a fill on the transition to the next part (auto = style default)"));
        rfBox_.onChange = [this] {
            proc_.setPartRf (part_, rfBox_.getSelectedId() - 1);
        };
        tfBox_.onChange = [this] {
            proc_.setPartTf (part_, tfBox_.getSelectedId() - 1);
        };

        buildGroups();
        addAndMakeVisible (concertina_);

        refreshTheme();
    }

    void refreshTheme()
    {
        const auto accent = dp::theme::toColour (proc_.currentTheme().accentRgba());
        trgTitle_.setColour (juce::Label::textColourId, accent);
        repaint();
    }

    void setPart (std::size_t i)
    {
        part_ = i;
        load();
        resized();
    }

    // Re-resolve every TRANS() string after a language change, in place (no
    // concertina rebuild): re-label the chrome, the group headers, and each
    // dial row/tooltip by walking the schema in the same order buildGroups did.
    void rebuildUiText()
    {
        resetBtn_.setButtonText (TRANS ("Reset to drummer"));
        resetBtn_.setTooltip (TRANS ("Drop this part's own fill and inherit the drummer's defaults"));
        trgTitle_.setText (TRANS ("Trigger"), juce::dontSendNotification);
        rfL_.setText (TRANS ("Repetition fill (RF)"), juce::dontSendNotification);
        tfL_.setText (TRANS ("Transition fill (TF)"), juce::dontSendNotification);
        for (auto* b : { &rfBox_, &tfBox_ })
        {
            b->changeItemText (1, TRANS ("auto"));
            b->changeItemText (2, TRANS ("on"));
            b->changeItemText (3, TRANS ("off"));
        }
        rfBox_.setTooltip (TRANS ("Play a fill when this part repeats (auto = style default)"));
        tfBox_.setTooltip (TRANS ("Play a fill on the transition to the next part (auto = style default)"));

        std::size_t ri = 0, gi = 0;
        for (const auto& grp : schema())
        {
            if (gi < headers_.size()) headers_[gi]->setHeading (TRANS (grp.title));
            ++gi;
            for (const auto& d : grp.descs)
            {
                if (ri >= allRows_.size()) break;
                auto* r = allRows_[ri++];
                const juce::String tip = d.tip[0] != '\0' ? TRANS (d.tip) : juce::String();
                r->name.setText (TRANS (d.label), juce::dontSendNotification);
                if (tip.isNotEmpty())
                {
                    r->name.setTooltip (tip);
                    if (r->slider) r->slider->setTooltip (tip);
                    if (r->combo) r->combo->setTooltip (tip);
                    if (r->toggle) r->toggle->setTooltip (tip);
                }
            }
        }
        refreshScope();
    }

    // The captions JUCE attaches take their height from the look-and-feel, which
    // arrives with the editor: lay out again then (Component callbacks).
    void parentHierarchyChanged() override { resized(); }
    void lookAndFeelChanged() override { resized(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        resetBtn_.setBounds (r.removeFromTop (22));
        r.removeFromTop (2);
        scopeLabel_.setBounds (r.removeFromTop (28));
        r.removeFromTop (4);
        rfL_.setBounds (r.withSize (120, 22)); // JUCE sizes the title attached above it...
        r.removeFromTop (trgTitle_.getHeight()); // ...and the rows start under it
        auto line = r.removeFromTop (22);
        rfL_.setBounds (line.removeFromLeft (120));
        rfBox_.setBounds (line.removeFromLeft (76));
        r.removeFromTop (3);
        auto line2 = r.removeFromTop (22);
        tfL_.setBounds (line2.removeFromLeft (120));
        tfBox_.setBounds (line2.removeFromLeft (76));
        r.removeFromTop (6);
        concertina_.setBounds (r); // the accordion fills the rest
        // Open the first group (the rest start collapsed) once the accordion
        // has a height: expandPanelFully sizes a panel within the current one,
        // so in the constructor (height 0) it opened nothing.
        if (! firstOpened_ && concertina_.getHeight() > 0 && ! views_.empty())
            firstOpened_ = concertina_.expandPanelFully (views_.front().get(), false);
    }

    void paint (juce::Graphics& g) override
    {
        // Brushed in a Metal theme, the grain anchored at the tabs' corner so every tab shows the same sheet.
        dp::theme::paintPanel (g, getLocalBounds().toFloat(), proc_.currentTheme(), 6.0f,
                               juce::Point<float> ((float) -getX(), (float) -getY()));
    }

private:
    enum class Kind
    {
        FloatPct,
        FloatMult,
        FloatStop,
        Byte,
        TomDir,
        FillTy,
        StopM,
        HatFoot,
        PowerP,
        EndCym,
        Bool
    };
    struct Desc
    {
        const char* label;
        Kind kind;
        std::size_t offset;
        const char* tip = "";
    };
    struct GroupDef
    {
        const char* title;
        std::vector<Desc> descs;
    };

    static const std::vector<GroupDef>& schema()
    {
        using K = Kind;
#define OFF(member) offsetof (dp::FillDials, member)
        static const std::vector<GroupDef> s = {
            { "Density & focus",
              { { "Density", K::FloatMult, OFF (densityScale),
                  "How busy the fill is overall (100% = normal, higher = more notes)" },
                { "Tom focus", K::FloatPct, OFF (tomFocus), "How much the fill leans on toms vs other pieces" },
                { "Snare focus", K::FloatPct, OFF (snareFocus), "How much the fill leans on the snare" },
                { "Hat focus", K::FloatPct, OFF (hatFocus), "How much the fill leans on the hi-hat" },
                { "Ghosts", K::FloatPct, OFF (ghosts), "How many soft ghost notes the fill adds" },
                { "Simplify", K::FloatPct, OFF (simplify),
                  "The higher, the simpler the fill: fewer notes, on fewer drums (0 = the drummer's full fill)" },
                { "Balance S/D", K::FloatPct, OFF (styleDrummerBalance),
                  "Blend between the style's fill character and the drummer's (0 = style, 100 = drummer)" } } },
            { "Structure",
              { { "S/T emphasis", K::FloatPct, OFF (stEmph), "Emphasis on snare/tom hits within the fill" },
                { "Shuffle", K::FloatPct, OFF (shuffle),
                  "Pushes the fill's off-beats toward a triplet (shuffle) feel" },
                { "Uniformity", K::FloatPct, OFF (uniformity),
                  "How even the fill is: low = varied bar to bar, high = repeats the same shape" },
                { "Snare crash", K::FloatPct, OFF (snareCrash),
                  "Chance a snare hit in the fill is topped with a crash" },
                { "Modulation", K::FloatPct, OFF (modulation),
                  "How much the fill's intensity rises or falls across its length" },
                { "Fill type", K::FillTy, OFF (fillType),
                  "The shape of a transition fill, into the next part (free form, groove-like, a tom build...)" },
                { "Repeat type", K::FillTy, OFF (repetitionFillType),
                  "The shape of a repetition fill, inside the part (a groove fill keeps the hi-hat going)" },
                { "Stop mode", K::StopM, OFF (stopMode), "Whether the fill ends on a stop/accent, and how heavy" },
                { "Stop amount", K::FloatStop, OFF (stop), "How pronounced the stop is (0 = none)" },
                { "Power mode", K::PowerP, OFF (powerProfile),
                  "How loud the fill plays across its length: +20% throughout, ramps, or 8th-note accents" } } },
            { "Length & kick",
              { { "Length beats", K::Byte, OFF (lengthBeats),
                  "How many beats a transition fill, into the next part, takes (0 = the whole bar)" },
                { "Repeat length", K::Byte, OFF (repetitionLengthBeats),
                  "How many beats a repetition fill, inside the part, takes (0 = the whole bar)" },
                { "Length vary", K::FloatPct, OFF (lengthVary),
                  "How much the fill length varies from one fill to the next" },
                { "Double strk", K::FloatPct, OFF (doubleStrokes),
                  "How often the fill uses double strokes (two quick hits on one limb)" },
                { "Kick singles", K::FloatPct, OFF (kickSingles), "How many single kick notes the fill adds" },
                { "Kick doubles", K::FloatPct, OFF (kickDoubles), "How often the fill uses fast double kicks" },
                { "Kick cymbal", K::FloatPct, OFF (kickCymbal),
                  "Chance a kick in the fill is paired with a cymbal" } } },
            { "Toms & ending",
              { { "Tom range", K::FloatPct, OFF (tomRange),
                  "How far across the toms (high to floor) the fill travels" },
                { "Tom dir", K::TomDir, OFF (tomDirection),
                  "Direction the toms move: down (high->floor), up, or random" },
                { "Start crash", K::FloatPct, OFF (startCrash), "Chance the fill opens on a crash" },
                { "End crash", K::FloatPct, OFF (endCrash), "Chance the fill lands on a crash at the end (0 = never)" },
                { "End cymbal", K::EndCym, OFF (endCymbal),
                  "The cymbal the end crash lands on: the style's crash, or one you pick (when the style lets it play)" },
                { "Chimes", K::FloatPct, OFF (chimes), "How often chime/bell colour is added" },
                { "Hat ending", K::FloatPct, OFF (hatEnding), "Chance the fill resolves onto the hi-hat" },
                { "Early", K::FloatPct, OFF (early), "Pulls the fill to start a little earlier in the bar" },
                { "Open hat in", K::FloatPct, OFF (openHatIntro), "Chance the fill is introduced by an open hi-hat" },
                { "Hat opening", K::FloatPct, OFF (openHatOpening),
                  "How the hi-hat opens into the fill: 0 = one open stroke an eighth before, 100 = opening over the whole beat before" },
                { "HH foot", K::HatFoot, OFF (hihatFoot), "How the hi-hat foot keeps time under the fill" },
                { "No groove", K::Bool, OFF (noGroove),
                  "When on, the fill replaces the groove entirely instead of layering over it" } } },
        };
#undef OFF
        return s;
    }

    struct Row
    {
        Kind kind;
        std::size_t offset;
        TipLabel name; // captions the row's control and shows its tooltip
        std::unique_ptr<ValueSlider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::ToggleButton> toggle;
    };

    // One collapsible group = a titled Component holding its rows. It knows its
    // own preferred height so the ConcertinaPanel can size it.
    struct GroupPanel : juce::Component
    {
        std::vector<std::unique_ptr<Row>> rows;
        int preferredHeight() const { return (int) rows.size() * (rowH + gap) + pad * 2; }
        static constexpr int rowH = 22, gap = 3, pad = 4;

        void resized() override
        {
            int y = pad;
            for (auto& r : rows)
            {
                auto area = juce::Rectangle<int> (pad, y, getWidth() - 2 * pad, rowH);
                r->name.setBounds (area.removeFromLeft (96));
                if (r->slider)
                    r->slider->setBounds (area);
                else if (r->combo)
                    r->combo->setBounds (area);
                else if (r->toggle)
                    r->toggle->setBounds (area);
                y += rowH + gap;
            }
        }
    };

    // What the ConcertinaPanel holds for a group. The concertina fits every
    // panel into its height (juce_ConcertinaPanel.cpp, fitComponentsIntoSpace),
    // so in a short window an open group gets less than its rows need: the
    // group keeps its own height inside this view, which scrolls instead.
    struct GroupView : juce::Viewport
    {
        explicit GroupView (GroupPanel& g) : group (g)
        {
            setViewedComponent (&group, false);
            setScrollBarsShown (true, false);
        }
        void resized() override
        {
            const bool scrolls = group.preferredHeight() > getHeight();
            group.setSize (getWidth() - (scrolls ? getScrollBarThickness() : 0), group.preferredHeight());
            juce::Viewport::resized();
        }
        GroupPanel& group;
    };

    void buildGroups()
    {
        for (const auto& grp : schema())
        {
            auto panel = std::make_unique<GroupPanel>();
            panel->setName (grp.title);
            for (const auto& d : grp.descs)
            {
                auto row = std::make_unique<Row>();
                row->kind = d.kind;
                row->offset = d.offset;
                const juce::String tip = d.tip[0] != '\0' ? TRANS (d.tip) : juce::String();
                row->name.setText (TRANS (d.label), juce::dontSendNotification);
                row->name.setFont (dp::theme::font (11.0f));
                if (tip.isNotEmpty()) row->name.setTooltip (tip);
                panel->addAndMakeVisible (row->name);
                makeControl (*row, *panel);
                // Same tooltip on the control itself (slider/combo/toggle), so
                // hovering either the label or the control explains the dial.
                if (tip.isNotEmpty())
                {
                    if (row->slider) row->slider->setTooltip (tip);
                    if (row->combo) row->combo->setTooltip (tip);
                    if (row->toggle) row->toggle->setTooltip (tip);
                }
                allRows_.push_back (row.get());
                panel->rows.push_back (std::move (row));
            }
            // addPanel takes a raw pointer to the scrolling view; the header shows the group title.
            auto view = std::make_unique<GroupView> (*panel);
            concertina_.addPanel (-1, view.get(), false);
            concertina_.setPanelHeaderSize (view.get(), 22);
            concertina_.setMaximumPanelSize (view.get(), panel->preferredHeight());
            // Custom single-click header (title + chevron), owned by us.
            auto hdr = std::make_unique<dp::theme::AccordionHeader> (concertina_, *view, TRANS (grp.title),
                                                                     [this] { return proc_.currentTheme(); });
            concertina_.setCustomPanelHeader (view.get(), hdr.get(), false);
            headers_.push_back (std::move (hdr));
            groups_.push_back (std::move (panel));
            views_.push_back (std::move (view));
        }
    }

    void makeControl (Row& row, juce::Component& parent)
    {
        if (row.kind == Kind::Bool)
        {
            row.toggle = std::make_unique<juce::ToggleButton>();
            auto* r = &row;
            row.toggle->onClick = [this, r] {
                auto d = current();
                boolAt (d, r->offset) = r->toggle->getToggleState();
                commit (d);
            };
            row.name.tipFrom (*row.toggle);
            parent.addAndMakeVisible (*row.toggle);
        }
        else if (isEnum (row.kind))
        {
            row.combo = std::make_unique<juce::ComboBox>();
            for (const auto& it : comboItems (row.kind)) row.combo->addItem (it.second, it.first);
            auto* r = &row;
            row.combo->onChange = [this, r] {
                auto d = current();
                enumAt (d, *r) = r->combo->getSelectedId() - 1;
                commit (d);
            };
            row.name.tipFrom (*row.combo);
            parent.addAndMakeVisible (*row.combo);
        }
        else
        {
            row.slider = std::make_unique<ValueSlider> (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
            row.slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
            configureSliderRange (*row.slider, row.kind);
            // Fractions read as whole numbers; a multiplier as a percentage (100% = normal).
            if (row.kind == Kind::FloatMult)
                dp::ui::hundredsReadout (*row.slider, "%");
            else if (row.kind != Kind::Byte)
                dp::ui::hundredsReadout (*row.slider);
            auto* r = &row;
            row.slider->onValueChange = [this, r] {
                auto d = current();
                if (r->kind == Kind::Byte)
                    byteAt (d, r->offset) = (std::uint8_t) r->slider->getValue();
                else
                    floatAt (d, r->offset) = (float) r->slider->getValue();
                commit (d);
            };
            row.name.tipFrom (*row.slider);
            parent.addAndMakeVisible (*row.slider);
        }
    }

    static bool isEnum (Kind k)
    {
        return k == Kind::TomDir || k == Kind::FillTy || k == Kind::StopM || k == Kind::HatFoot || k == Kind::PowerP
            || k == Kind::EndCym;
    }

    static void configureSliderRange (juce::Slider& s, Kind k)
    {
        switch (k)
        {
            case Kind::FloatMult: s.setRange (0.0, 2.0, 0.01); break;
            case Kind::FloatStop: s.setRange (0.0, 0.5, 0.01); break;
            case Kind::Byte:      s.setRange (0.0, 8.0, 1.0); break;
            case Kind::FloatPct:
            case Kind::TomDir:
            case Kind::FillTy:
            case Kind::StopM:
            case Kind::HatFoot:
            case Kind::PowerP:
            case Kind::EndCym:
            case Kind::Bool:      s.setRange (0.0, 1.0, 0.01); break;
        }
    }

    static std::vector<std::pair<int, juce::String>> comboItems (Kind k)
    {
        switch (k)
        {
            case Kind::TomDir: return { { 1, "Down" }, { 2, "Up" }, { 3, "Random" } };
            case Kind::FillTy:
                return { { 1, "FreeForm" }, { 2, "Groove" },       { 3, "GrooveFree" },
                         { 4, "BuildTom" }, { 5, "BuildTomKick" }, { 6, "BuildSnareTom" } };
            case Kind::StopM: return { { 1, "None" }, { 2, "Downbeat" }, { 3, "Last beat" }, { 4, "Last two beats" } };
            case Kind::HatFoot: return { { 1, "Off" }, { 2, "Quarter" }, { 3, "Eighth" }, { 4, "Backbeat" } };
            case Kind::PowerP:
                return { { 1, "+20%" },           { 2, "Straight" }, { 3, "Ramp down" },
                         { 4, "Ramp down hard" }, { 5, "Ramp up" },  { 6, "Accented" } };
            case Kind::EndCym:
                return {
                    { 1, TRANS ("Any crash") }, { 2, "Crash 1" }, { 3, "Crash 2" }, { 4, "China" }, { 5, "Splash" }
                };
            case Kind::FloatPct:
            case Kind::FloatMult:
            case Kind::FloatStop:
            case Kind::Byte:
            case Kind::Bool:      return {};
        }
        return {}; // unreachable: every Kind is handled above
    }

    static float& floatAt (dp::FillDials& d, std::size_t off)
    { return *reinterpret_cast<float*> (reinterpret_cast<char*> (&d) + off); }
    static bool& boolAt (dp::FillDials& d, std::size_t off)
    { return *reinterpret_cast<bool*> (reinterpret_cast<char*> (&d) + off); }
    static std::uint8_t& byteAt (dp::FillDials& d, std::size_t off)
    { return *reinterpret_cast<std::uint8_t*> (reinterpret_cast<char*> (&d) + off); }

    static int enumGet (const dp::FillDials& d, const Row& r)
    {
        const char* base = reinterpret_cast<const char*> (&d) + r.offset;
        switch (r.kind)
        {
            case Kind::TomDir:    return (int) *reinterpret_cast<const dp::TomDirection*> (base);
            case Kind::FillTy:    return (int) *reinterpret_cast<const dp::FillType*> (base);
            case Kind::StopM:     return (int) *reinterpret_cast<const dp::StopMode*> (base);
            case Kind::HatFoot:   return (int) *reinterpret_cast<const dp::HihatFoot*> (base);
            case Kind::PowerP:    return (int) *reinterpret_cast<const dp::FillPowerProfile*> (base);
            case Kind::EndCym:    return (int) *reinterpret_cast<const dp::EndCymbal*> (base);
            case Kind::FloatPct:
            case Kind::FloatMult:
            case Kind::FloatStop:
            case Kind::Byte:
            case Kind::Bool:      return 0;
        }
        return 0; // unreachable: every Kind is handled above
    }
    struct EnumRef
    {
        char* p;
        Kind k;
        void operator= (int v)
        {
            switch (k)
            {
                case Kind::TomDir:    *reinterpret_cast<dp::TomDirection*> (p) = (dp::TomDirection) v; break;
                case Kind::FillTy:    *reinterpret_cast<dp::FillType*> (p) = (dp::FillType) v; break;
                case Kind::StopM:     *reinterpret_cast<dp::StopMode*> (p) = (dp::StopMode) v; break;
                case Kind::HatFoot:   *reinterpret_cast<dp::HihatFoot*> (p) = (dp::HihatFoot) v; break;
                case Kind::PowerP:    *reinterpret_cast<dp::FillPowerProfile*> (p) = (dp::FillPowerProfile) v; break;
                case Kind::EndCym:    *reinterpret_cast<dp::EndCymbal*> (p) = (dp::EndCymbal) v; break;
                case Kind::FloatPct:
                case Kind::FloatMult:
                case Kind::FloatStop:
                case Kind::Byte:
                case Kind::Bool:      break;
            }
        }
    };
    static EnumRef enumAt (dp::FillDials& d, const Row& r)
    { return { reinterpret_cast<char*> (&d) + r.offset, r.kind }; }

    dp::FillDials current() const { return proc_.resolvedFillDials (part_); }
    void commit (const dp::FillDials& d)
    {
        proc_.setPartFillOverride (part_, d);
        refreshScope();
    }

    void load()
    {
        auto d = proc_.resolvedFillDials (part_);
        for (auto* r : allRows_)
        {
            if (r->slider)
            {
                const double v =
                    r->kind == Kind::Byte ? (double) byteAt (d, r->offset) : (double) floatAt (d, r->offset);
                r->slider->setValue (v, juce::dontSendNotification);
            }
            else if (r->combo)
                r->combo->setSelectedId (enumGet (d, *r) + 1, juce::dontSendNotification);
            else if (r->toggle)
                r->toggle->setToggleState (boolAt (d, r->offset), juce::dontSendNotification);
        }
        if (const auto* p = proc_.structure_.at (proc_.structure_.groupHead (part_)))
        {
            rfBox_.setSelectedId (p->repetitionFill + 1, juce::dontSendNotification);
            tfBox_.setSelectedId (p->transitionFill + 1, juce::dontSendNotification);
        }
        refreshScope();
    }

    void refreshScope()
    {
        scopeLabel_.setText (proc_.partHasFillOverride (part_)
                                 ? TRANS ("This part has its own fill (overrides the drummer).")
                                 : TRANS ("Inheriting the drummer's fill - edit a dial to override this part."),
                             juce::dontSendNotification);
    }

    DrumPersonaProcessor& proc_;
    std::size_t part_{ 0 };
    juce::Label scopeLabel_;
    juce::TextButton resetBtn_;
    TipLabel rfL_, tfL_; // captions: they show their combo's tooltip
    juce::Label trgTitle_;
    juce::ComboBox rfBox_, tfBox_;
    // Declared so that `concertina_` is destroyed BEFORE the views it
    // references (takeOwnership=false), and each view before the group it
    // shows: members die in reverse declaration order, so the accordion
    // (last) releases its non-owning pointers first, then `views_`, then
    // `groups_`.
    std::vector<std::unique_ptr<GroupPanel>> groups_;
    std::vector<std::unique_ptr<GroupView>> views_; // the scrolling view of each group
    bool firstOpened_ = false;                      // the first group opened at the first layout
    std::vector<std::unique_ptr<dp::theme::AccordionHeader>> headers_; // custom single-click headers
    std::vector<Row*> allRows_; // non-owning, for load() across all groups
    juce::ConcertinaPanel concertina_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FillDock)
};
