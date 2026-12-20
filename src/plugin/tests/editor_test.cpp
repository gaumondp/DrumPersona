// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// In-process UI tests (pamplejuce pattern): the real DrumPersonaProcessor and
// its editor, headless, no DAW. They pin what the user sees: menu order and
// labels, the id a picker stores, and the hover tooltip driven through the
// window peer (the same entry point the OS mouse events take).

#include "HoverTip.h"
#include "KitPanels.h"
#include "KitLibraryWindow.h"
#include "AboutPanel.h"
#include "MixerPanel.h"
#include "OutputsWindow.h"
#include "Localisation.h"
#include "PartRow.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "ProcessorInternal.h"
#include "SongWizardPanel.h"
#include "SoundEditor.h"
#include "sound_fixture.h"
#include "../../dp_synth/tests/test_soundfont.hpp"
#include <DrumPersonaArt.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <vector>

namespace
{
using Proc = DrumPersonaProcessor;

/**
 * True for a private asset id (8 chars, Crockford base32 lowercase): what a
 * picker must never display.
 * @param s a displayed string.
 * @return whether it looks like a raw id.
 */
bool isShortId (const juce::String& s)
{ return s.length() == 8 && s.containsOnly ("0123456789abcdefghjkmnpqrstvwxyz"); }

/**
 * Run `test` with a live editor, then tear it down (pamplejuce
 * runWithinPluginEditor) -- also when the test leaves early (a failed REQUIRE
 * or a SKIP throws): an editor left on the desktop would outlive its processor
 * and the next mouse event would reach it.
 * @param test receives the processor and its active editor.
 */
void withEditor (const std::function<void (Proc&, juce::AudioProcessorEditor&)>& test)
{
    Proc proc;
    struct Teardown // declared after `proc`: runs first, while the processor lives
    {
        Proc& proc;
        juce::AudioProcessorEditor* editor;
        ~Teardown()
        {
            if (editor == nullptr) return;
            editor->removeFromDesktop();
            proc.editorBeingDeleted (editor);
            delete editor;
        }
    } teardown{ proc, proc.createEditorAndMakeActive() };
    REQUIRE (teardown.editor != nullptr);
    test (proc, *teardown.editor);
}

/**
 * Every descendant of `root` of type T, depth-first.
 * @param root the component to search.
 * @return the matches.
 */
template <typename T> std::vector<T*> descendants (juce::Component& root)
{
    std::vector<T*> out;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c) {
        for (auto* child : c.getChildren())
        {
            if (auto* t = dynamic_cast<T*> (child)) out.push_back (t);
            walk (*child);
        }
    };
    walk (root);
    return out;
}

/**
 * Run the message loop until a posted message (a triggerClick) has done its work.
 * A fixed short wait was flaky on a busy machine.
 * @param done whether the work is visible yet.
 * @param ms the longest wait.
 * @return done() at the end.
 */
bool pumpUntil (const std::function<bool()>& done, int ms = 2000)
{
    for (int waited = 0; ! done() && waited < ms; waited += 10)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    return done();
}

/**
 * Whether labels are in the order a reader expects (natural, case-insensitive).
 * @param labels displayed labels in menu order.
 * @return true when sorted.
 */
bool inLabelOrder (const juce::StringArray& labels)
{
    for (int i = 1; i < labels.size(); ++i)
        if (labels[i - 1].compareNatural (labels[i]) > 0) return false;
    return true;
}

/**
 * The labels of a list of ids.
 * @param ids asset ids.
 * @param label id -> label.
 * @return the labels, same order.
 */
juce::StringArray labelsOf (const juce::StringArray& ids, juce::String (*label) (const juce::String&))
{
    juce::StringArray out;
    for (const auto& id : ids) out.add (label (id));
    return out;
}

/**
 * The combo box whose tooltip is `tip` (unique per control).
 * @param root where to search.
 * @param tip the tooltip text.
 * @return the box, or nullptr.
 */
juce::ComboBox* comboWithTooltip (juce::Component& root, const juce::String& tip)
{
    for (auto* b : descendants<juce::ComboBox> (root))
        if (b->getTooltip() == tip) return b;
    return nullptr;
}
} // namespace

TEST_CASE ("asset lists are in label order, never id order", "[ui][pickers]")
{
    CHECK (inLabelOrder (labelsOf (Proc::styleIds(), &Proc::styleLabel)));
    CHECK (inLabelOrder (labelsOf (Proc::personaIds(), &Proc::personaLabel)));
    CHECK (inLabelOrder (labelsOf (Proc::kitIds(), &Proc::kitLabel)));
    CHECK (inLabelOrder (labelsOf (Proc::bridgeIds(), &Proc::bridgeLabel)));
    REQUIRE (Proc::personaIds().size() > 10); // the shipped library is loaded

    for (const auto& [title, ids] : Proc::personaGroups())
    {
        INFO ("drummer group " << title);
        CHECK (inLabelOrder (labelsOf (ids, &Proc::personaLabel)));
    }
    for (const auto& [title, ids] : Proc::styleGroups())
    {
        INFO ("style family " << title);
        CHECK (inLabelOrder (labelsOf (ids, &Proc::styleLabel)));
    }
}

TEST_CASE ("the drummer picker lists the percussionists apart, before the custom drummers", "[ui][pickers][percussion]")
{
    const auto groups = Proc::personaGroups();
    const auto at = [&] (const juce::String& title) {
        for (std::size_t i = 0; i < groups.size(); ++i)
            if (groups[i].first == title) return (int) i;
        return -1;
    };
    const int perc = at ("Percussionists");
    REQUIRE (perc >= 0);
    CHECK (groups[(std::size_t) perc].second.contains ("vbn8y052")); // Percu
    CHECK (groups[(std::size_t) perc].second.contains ("z7zwq9fg")); // Bia
    CHECK (perc > at ("Generic"));
    for (const auto& [title, ids] : groups)
        if (title != "Percussionists") CHECK_FALSE (ids.contains ("vbn8y052")); // in one group only
}

TEST_CASE ("a percussionist's percussion style is chosen under the style; a drummer has none to choose",
           "[ui][pickers][percussion]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        juce::ComboBox* box = nullptr;
        for (auto* b : descendants<juce::ComboBox> (editor))
            if (b->getComponentID() == "percussion.style") box = b;
        REQUIRE (box != nullptr);
        proc.setPersona ("7wgvytbq"); // Marge, a drummer
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200); // the editor's timer
        CHECK_FALSE (box->isVisible());

        proc.setPersona ("52q5qyq1"); // Nour
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        CHECK (box->isVisible());
        CHECK (box->getText().contains ("Maqsum and Baladi")); // the style that stars it, before any choice
        CHECK (box->getText().startsWith (juce::String::fromUTF8 ("\xE2\x98\x85"))); // starred: it suits Nour
        // One list, no sub-menu: a family holds one or two styles, so each entry names both.
        int entries = 0;
        for (juce::PopupMenu::MenuItemIterator it (*box->getRootMenu()); it.next();)
        {
            CHECK (it.getItem().subMenu == nullptr);
            CHECK (it.getItem().text.contains (juce::String::fromUTF8 (" \xE2\x80\x94 "))); // "Style — Family"
            ++entries;
        }
        CHECK (entries >= 10);
        // Choose another rhythm from the menu: the processor plays it.
        int other = 0;
        for (juce::PopupMenu::MenuItemIterator it (*box->getRootMenu(), true); it.next();)
            if (it.getItem().text.contains ("Afro-Cuban Son")) other = it.getItem().itemID;
        REQUIRE (other > 0);
        box->setSelectedId (other, juce::sendNotificationSync);
        CHECK (proc.drums().loadedPercussionStyle == "c5mq2t8z");
        CHECK (proc.effectivePercussionStyle() == "c5mq2t8z");
    });
}

TEST_CASE ("no menu in the editor shows a raw asset id", "[ui][pickers]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        const auto boxes = descendants<juce::ComboBox> (editor);
        REQUIRE (boxes.size() > 5);
        for (auto* box : boxes)
            for (juce::PopupMenu::MenuItemIterator it (*box->getRootMenu(), true); it.next();)
            {
                const auto& item = it.getItem();
                INFO ("combo '" << box->getTooltip() << "' item '" << item.text << "'");
                CHECK_FALSE (isShortId (item.text));
            }
    });
}

TEST_CASE ("drummer sub-menus list drummers alphabetically", "[ui][pickers]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        // The main drummer picker is the box whose sub-menus hold the loaded drummer.
        const auto loaded = Proc::personaLabel (proc.drums().loadedPersona);
        // A drummer the style suggests carries a leading star: the label is what follows it.
        const juce::String u8star = juce::String::fromUTF8 ("\xE2\x98\x85 ");
        juce::ComboBox* picker = nullptr;
        for (auto* box : descendants<juce::ComboBox> (editor))
            for (juce::PopupMenu::MenuItemIterator it (*box->getRootMenu(), true); it.next();)
                if ((it.getItem().text == loaded || it.getItem().text == u8star + loaded)
                    && it.getItem().subMenu == nullptr)
                    picker = box;
        REQUIRE (picker != nullptr);

        int subMenus = 0;
        for (juce::PopupMenu::MenuItemIterator top (*picker->getRootMenu()); top.next();)
            if (auto* sub = top.getItem().subMenu.get())
            {
                ++subMenus;
                juce::StringArray labels;
                for (juce::PopupMenu::MenuItemIterator it (*sub); it.next();)
                    labels.add (it.getItem().text.startsWith (u8star) ? it.getItem().text.substring (u8star.length())
                                                                      : it.getItem().text);
                INFO ("sub-menu " << top.getItem().text);
                CHECK (inLabelOrder (labels));
            }
        CHECK (subMenus > 0);
    });
}

namespace
{
/** The link box of part `i` (its component id is "part.link.<i>"). */
juce::ComboBox* linkBoxOf (juce::Component& editor, int i)
{
    for (auto* b : descendants<juce::ComboBox> (editor))
        if (b->getComponentID() == "part.link." + juce::String (i)) return b;
    return nullptr;
}
/** The button whose component id is `id`. */
juce::Button* partsButton (juce::Component& root, const juce::String& id)
{
    for (auto* b : descendants<juce::Button> (root))
        if (b->getComponentID() == id) return b;
    return nullptr;
}
} // namespace

TEST_CASE ("every part of a link group shows the group's letter; a part may follow only an earlier part of its kind",
           "[ui][parts][links]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        // The demo song: Intro, Verse, Chorus, Bridge, Outro. A sixth part, a Verse, follows part 2.
        REQUIRE (proc.structure_.size() == 5);
        proc.addPart (dp::SectionKind::Verse);
        ed->refreshStructure();
        REQUIRE (proc.structure_.at (5)->linkedTo == 1);
        auto* lead = linkBoxOf (editor, 1);
        auto* follower = linkBoxOf (editor, 5);
        REQUIRE (lead != nullptr);
        REQUIRE (follower != nullptr);
        CHECK (lead->getText() == TRANS ("%1 (lead)").replace ("%1", "A"));
        CHECK (follower->getText().startsWith ("A"));
        CHECK (follower->getText().contains ("2"));
        // The Chorus (part 3) has no earlier Chorus: "none" is its only choice.
        REQUIRE (linkBoxOf (editor, 2) != nullptr);
        CHECK (linkBoxOf (editor, 2)->getNumItems() == 1);
        // The new Verse may follow part 2 only, the only earlier Verse.
        CHECK (follower->getNumItems() == 2);

        // Unlinking it from its own box: every row says so, the lead's included.
        follower->setSelectedId (6, juce::sendNotificationSync); // its own item: none
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        CHECK (proc.structure_.at (5)->linkedTo == -1);
        REQUIRE (linkBoxOf (editor, 1) != nullptr);
        CHECK (linkBoxOf (editor, 1)->getText() == TRANS ("none"));
    });
}

TEST_CASE ("a part edit can be undone once: the bar says what changed", "[ui][parts][undo]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        const auto before = dp::serializeStructure (proc.structure_);
        auto* undo = partsButton (editor, "parts.undo");
        REQUIRE (undo != nullptr);
        CHECK_FALSE (undo->isVisible());

        PartRow* firstRow = nullptr;
        for (auto* r : descendants<PartRow> (editor))
            if (r->getComponentID() == "part.row.0") firstRow = r;
        REQUIRE (firstRow != nullptr);
        firstRow->choosePartMenuItem (PartRow::kMenuRemove);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        REQUIRE (proc.structure_.size() == 4);
        undo = partsButton (editor, "parts.undo");
        REQUIRE (undo != nullptr);
        CHECK (undo->isVisible());
        CHECK (proc.partsUndoText() == TRANS ("Part %1 removed.").replace ("%1", "1"));
        juce::Label* note = nullptr;
        for (auto* l : descendants<juce::Label> (editor))
            if (l->getComponentID() == "parts.undoNote") note = l;
        REQUIRE (note != nullptr);
        CHECK (note->getText().endsWith (proc.partsUndoText()));

        undo->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        CHECK (dp::serializeStructure (proc.structure_) == before);
        undo = partsButton (editor, "parts.undo");
        REQUIRE (undo != nullptr);
        CHECK_FALSE (undo->isVisible());

        // Following another part says it sets this part's settings aside.
        proc.addPart (dp::SectionKind::Chorus);
        proc.setPartLink (5, -1);
        proc.setPartLink (5, 2);
        CHECK (proc.partsUndoText()
               == TRANS ("Part %1 now follows part %2; its own settings are set aside.")
                      .replace ("%1", "6")
                      .replace ("%2", "3"));
        CHECK (proc.undoParts());
        CHECK (proc.structure_.at (5)->linkedTo == -1);
        CHECK (proc.undoParts()); // the edit before it: the unlink
        CHECK (proc.structure_.at (5)->linkedTo == 2);

        // An edit made since (a part's length) is never lost to Undo: Undo is gone instead.
        proc.removePart (5);
        REQUIRE (proc.partsUndoText().isNotEmpty());
        proc.setPartBars (0, 8);
        CHECK (proc.partsUndoText().isEmpty());
        CHECK_FALSE (proc.undoParts());
        CHECK (proc.structure_.at (0)->bars == 8);
    });
}

TEST_CASE ("a part's menu: a new take, the previous one, the same notes as its lead, unlink, remove",
           "[ui][parts][takes]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        proc.addPart (dp::SectionKind::Chorus); // part 6 follows part 3
        ed->refreshStructure();
        const auto rowOf = [&editor] (int i) -> PartRow* {
            for (auto* r : descendants<PartRow> (editor))
                if (r->getComponentID() == "part.row." + juce::String (i)) return r;
            return nullptr;
        };
        const auto items = [] (const juce::PopupMenu& m) {
            std::map<juce::String, std::pair<int, bool>> out; // text -> (id, enabled)
            // Every item, sub-menus' included; a sub-menu itself by its name (id 0).
            for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
                if (it.getItem().itemID != 0 || it.getItem().subMenu != nullptr)
                    out[it.getItem().text] = { it.getItem().itemID, it.getItem().isEnabled };
            return out;
        };
        const auto pump = [] {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
        };
        // The rows are rebuilt after a menu choice: look a row up again each time.
        const auto menuOf = [&] (int i) {
            auto* r = rowOf (i);
            REQUIRE (r != nullptr);
            return items (r->partMenu());
        };
        const auto pick = [&] (int i, const juce::String& text) {
            auto* r = rowOf (i);
            REQUIRE (r != nullptr);
            auto m = items (r->partMenu());
            REQUIRE (m.count (text));
            r->choosePartMenuItem (m[text].first);
            pump();
        };
        REQUIRE (partsButton (editor, "part.menu.0") != nullptr);
        CHECK (partsButton (editor, "part.delete.0") == nullptr); // Remove lives in the menu now

        auto m = menuOf (0);
        REQUIRE (m.count (TRANS ("New take")));
        CHECK (m[TRANS ("New take")].second);
        CHECK_FALSE (m[TRANS ("Takes")].second); // one take only: nothing to choose yet
        CHECK_FALSE (m.count (TRANS ("New take for all linked parts"))); // part 1 is alone

        pick (0, TRANS ("New take"));
        CHECK (proc.structure_.at (0)->take != 0);
        CHECK (proc.partsUndoText() == TRANS ("Part %1: a new take.").replace ("%1", "1"));
        m = menuOf (0);
        CHECK (m[TRANS ("Takes")].second);
        // The new take is listed with its time; the first one plays again from the list.
        const auto second = TRANS ("Take %1").replace ("%1", "2") + juce::String::fromUTF8 (" \xE2\x80\x94 ")
            + Proc::timeLabel (proc.structure_.at (0)->takes.back().made);
        CHECK (m.count (second));
        pick (0, TRANS ("Take %1").replace ("%1", "1"));
        CHECK (proc.structure_.at (0)->take == 0);
        CHECK (dp::takesOf (*proc.structure_.at (0)).size() == 2);

        // The linked Chorus: the same notes as its lead, a take for the whole group, unlink.
        pick (5, TRANS ("Same notes as part %1").replace ("%1", "3"));
        CHECK (proc.structure_.at (5)->sameNotes);
        m = menuOf (5);
        CHECK_FALSE (m[TRANS ("New take")].second); // a copy follows its lead's takes
        pick (5, TRANS ("New take for all linked parts"));
        CHECK (proc.structure_.at (2)->take != 0);
        pick (5, TRANS ("Unlink from part %1").replace ("%1", "3"));
        CHECK (proc.structure_.at (5)->linkedTo == -1);

        // A locked part takes no new take.
        proc.structure_.at (0)->locked = true;
        CHECK_FALSE (menuOf (0)[TRANS ("New take")].second);
        proc.structure_.at (0)->locked = false;

        // Remove, from the menu; Undo brings it back.
        pick (0, TRANS ("Remove this part"));
        CHECK (proc.structure_.size() == 5);
        CHECK (proc.undoParts());
        CHECK (proc.structure_.size() == 6);
    });
}

TEST_CASE ("the plug-in's own menus open in the editor's theme, and the new-part menu has a name",
           "[ui][parts][links][theme]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        auto* options = partsButton (editor, "parts.newLink");
        REQUIRE (options != nullptr);
        CHECK (options->getButtonText().startsWith (TRANS ("New part options")));
    });
    // A menu window takes the default look-and-feel unless it is given one, so every menu of the
    // plug-in opens through dp::theme::showMenu, which gives it the theme. (Opening a real menu
    // window from a test is not reliable: the system may close it at once.)
    const auto sources = juce::File (__FILE__).getParentDirectory().getSiblingFile ("Source");
    REQUIRE (sources.isDirectory());
    for (const auto& f : sources.findChildFiles (juce::File::findFiles, false, "*.h;*.cpp"))
    {
        if (f.getFileName() == "Theme.h") continue; // the one place that shows a menu
        INFO (f.getFileName());
        CHECK_FALSE (f.loadFileAsString().contains (".showMenuAsync ("));
    }
}

TEST_CASE ("Undo keeps the last five part edits with their time, and goes back to before any of them",
           "[ui][parts][undo]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor&) {
        std::vector<std::string> songs;
        for (int k = 0; k < 7; ++k)
        {
            songs.push_back (dp::serializeStructure (proc.structure_));
            proc.addPart (dp::SectionKind::Verse);
        }
        const auto history = proc.partsUndoHistory();
        REQUIRE (history.size() == Proc::kMaxUndo); // the two oldest went
        CHECK (history.back().text == TRANS ("Part %1 added.").replace ("%1", "12"));
        CHECK (history.back().when > 0);
        CHECK (Proc::timeLabel (history.back().when).length() == 8); // hh:mm:ss, today

        // Back to before the third of the five: it and the two after it are taken back.
        CHECK (proc.undoPartsTo (2));
        CHECK (dp::serializeStructure (proc.structure_) == songs[4]);
        CHECK (proc.partsUndoHistory().size() == 2); // the two before it can still come back
        CHECK (proc.undoParts());
        CHECK (dp::serializeStructure (proc.structure_) == songs[3]);

        // Another day reads with its date.
        CHECK (Proc::timeLabel (86400).contains ("1970-01-0"));
    });
}

TEST_CASE ("an edit of the song tells the host the project changed, a loaded project does not", "[ui][parts][host]")
{
    struct Heard final : juce::AudioProcessorListener
    {
        int changes = 0;
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override
        { changes += d.nonParameterStateChanged ? 1 : 0; }
    } heard;
    Proc proc;
    proc.addListener (&heard);
    proc.noteSongChanges(); // the first look only notes the song as it is
    CHECK (heard.changes == 0);
    proc.addPart (dp::SectionKind::Chorus);
    proc.noteSongChanges();
    CHECK (heard.changes == 1);
    proc.noteSongChanges(); // nothing new
    CHECK (heard.changes == 1);
    proc.newPartTake (0, false); // a take is saved with the project too
    proc.noteSongChanges();
    CHECK (heard.changes == 2);

    juce::MemoryBlock saved;
    proc.getStateInformation (saved);
    proc.setStateInformation (saved.getData(), (int) saved.getSize());
    proc.noteSongChanges();
    CHECK (heard.changes == 2); // loading is not a change
    proc.removeListener (&heard);
}

TEST_CASE ("new parts follow the project's link choice, kept with the project", "[ui][parts][links]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        REQUIRE (partsButton (editor, "parts.newLink") != nullptr);
        CHECK (proc.newPartLink() == Proc::NewPartLink::SameSettings); // the default: linked
        proc.addPart (dp::SectionKind::Verse);
        CHECK (proc.structure_.at (5)->linkedTo == 1);
        CHECK_FALSE (proc.structure_.at (5)->sameNotes);

        proc.setNewPartLink (Proc::NewPartLink::SameNotes);
        proc.addPart (dp::SectionKind::Verse);
        CHECK (proc.structure_.at (6)->linkedTo == 1);
        CHECK (proc.structure_.at (6)->sameNotes);

        proc.setNewPartLink (Proc::NewPartLink::Independent);
        proc.addPart (dp::SectionKind::Verse);
        CHECK (proc.structure_.at (7)->linkedTo == -1);
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        ed->refreshStructure(); // a project load or an edit outside the editor
        juce::Component* add = nullptr;
        for (auto* b : descendants<juce::TextButton> (editor))
            if (b->getButtonText() == TRANS ("+ Add part")) add = b;
        REQUIRE (add != nullptr);
        CHECK (dynamic_cast<juce::TextButton*> (add)->getTooltip().contains (TRANS ("New parts: independent")));

        juce::MemoryBlock saved;
        proc.getStateInformation (saved);
        Proc other;
        other.setStateInformation (saved.getData(), (int) saved.getSize());
        CHECK (other.newPartLink() == Proc::NewPartLink::Independent);
    });
}

TEST_CASE ("a part's kind box lists every kind, and a kind brings its starting values", "[ui][parts][kinds]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        juce::ComboBox* kinds = nullptr;
        for (auto* b : descendants<juce::ComboBox> (editor))
            if (b->getTooltip().startsWith (TRANS ("The part's kind.")) && kinds == nullptr) kinds = b;
        REQUIRE (kinds != nullptr);
        REQUIRE (kinds->getNumItems() == dp::kNumSectionKinds);
        CHECK (kinds->getItemText (dp::kNumSectionKinds - 1) == TRANS ("Other"));
        juce::StringArray texts;
        for (int i = 0; i < kinds->getNumItems(); ++i) texts.add (kinds->getItemText (i));
        for (const char* k : { "Interlude", "Transition", "Stop-time" }) CHECK (texts.contains (TRANS (k)));

        // The first part's box: an Interlude plays in half time, a little softer.
        const auto* first = proc.structure_.at (0);
        REQUIRE (first != nullptr);
        REQUIRE (first->kind != dp::SectionKind::Interlude);
        kinds->setSelectedId ((int) dp::SectionKind::Interlude + 1, juce::sendNotificationSync);
        const auto* head = proc.structure_.at (proc.structure_.groupHead (0));
        CHECK (proc.structure_.at (0)->kind == dp::SectionKind::Interlude);
        CHECK (head->halfTime);
        CHECK (head->powerOffset == Catch::Approx (-0.10f));
        // A Transition is two bars long.
        kinds->setSelectedId ((int) dp::SectionKind::Transition + 1, juce::sendNotificationSync);
        CHECK (proc.structure_.at (0)->bars == 2);
        CHECK_FALSE (proc.structure_.at (0)->halfTime);
    });
}

TEST_CASE ("a part may phrase its groove over the bar in another meter", "[ui][parts][phrase]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        juce::ComboBox* box = nullptr;
        for (auto* b : descendants<juce::ComboBox> (editor))
            if (b->getComponentID() == "part.phrase") box = b;
        REQUIRE (box != nullptr);
        REQUIRE (box->getNumItems() > 4);
        CHECK (box->getItemText (0) == TRANS ("None"));
        // Its caption sits right above it (a box with no caption cannot be found).
        juce::Label* caption = nullptr;
        for (auto* l : descendants<juce::Label> (editor))
            if (l->getText() == TRANS ("Phrase over the bar")) caption = l;
        REQUIRE (caption != nullptr);
        CHECK (caption->isVisible());
        CHECK (caption->getHeight() > 0);
        CHECK (caption->getBottom() <= box->getY());
        CHECK (box->getY() - caption->getBottom() < 8);
        const auto head = [&proc] {
            return proc.structure_.at (proc.structure_.groupHead (0));
        };
        int twoFour = 0;
        for (int i = 0; i < box->getNumItems(); ++i)
            if (box->getItemText (i) == "2/4") twoFour = box->getItemId (i);
        REQUIRE (twoFour != 0);
        // The limbs it moves: a box under it, live only while a phrase is set.
        juce::ComboBox* limbs = nullptr;
        for (auto* b : descendants<juce::ComboBox> (editor))
            if (b->getComponentID() == "part.phraseLimbs") limbs = b;
        REQUIRE (limbs != nullptr);
        CHECK_FALSE (limbs->isEnabled());
        box->setSelectedId (twoFour, juce::sendNotificationSync);
        CHECK (head()->phrase == std::pair<std::uint8_t, std::uint8_t>{ 2, 4 });
        CHECK (limbs->isEnabled());
        CHECK (limbs->getY() > box->getBottom());
        REQUIRE (limbs->getNumItems() == 3);
        CHECK (limbs->getItemText (0) == TRANS ("All limbs"));
        CHECK (limbs->getItemText (1) == TRANS ("Feet only"));
        CHECK (limbs->getItemText (2) == TRANS ("Hands only"));
        limbs->setSelectedId (2, juce::sendNotificationSync);
        CHECK (head()->phraseLimbs == dp::PhraseLimbs::Feet);
        limbs->setSelectedId (3, juce::sendNotificationSync);
        CHECK (head()->phraseLimbs == dp::PhraseLimbs::Hands);
        box->setSelectedId (1, juce::sendNotificationSync);
        CHECK_FALSE (limbs->isEnabled());
        CHECK (head()->phrase == std::pair<std::uint8_t, std::uint8_t>{ 0, 0 });
        // A locked part keeps its notes: the setting is refused.
        proc.structure_.at (0)->locked = true;
        proc.setPartPhrase (0, 3, 8);
        CHECK (head()->phrase.first == 0);
        proc.structure_.at (0)->locked = false;
    });
}

TEST_CASE ("the drummer menu and its tooltip name the kit the drummer suggests", "[ui][pickers]")
{
    const juce::String dada ("gwn9y2gn"), compact ("zqr6y55k");
    REQUIRE (Proc::suggestedKitOf (dada) == compact);
    CHECK (Proc::personaLabel (dada).endsWith (juce::String::fromUTF8 ("\xE2\x98\x85 ") + Proc::kitName (compact)));
    CHECK (Proc::kitName (compact) == "Compact");
    withEditor ([&] (Proc& proc, juce::AudioProcessorEditor& editor) {
        proc.setPersona (dada);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200); // the editor's timer
        juce::ComboBox* box = nullptr;
        for (auto* b : descendants<juce::ComboBox> (editor))
            if (b->getTooltip().startsWith (
                    TRANS ("The global drummer: how every part is played unless it overrides it")))
                box = b;
        REQUIRE (box != nullptr);
        // The kits of its styles to install, then Compact, the kit its file names (none installed suits it).
        const auto tip = box->getTooltip();
        INFO (tip);
        CHECK (tip.contains (TRANS ("Suggested kits: %1").upToFirstOccurrenceOf ("%1", false, false)));
        CHECK (tip.contains (dp::plug::fillIn (TRANS ("%1 (not installed)"), { "Red Zeppelin" })));
        CHECK (tip.endsWith (", Compact"));
    });
}

TEST_CASE ("the drummer menu stars the drummers the style suggests, and the style tooltip names them",
           "[ui][pickers][suggested]")
{
    const juce::String fusion ("77qgmqxx"), reggae ("5jwtkz3s");
    // Fusion suggests Vinnie, Tony and Terry (assets-xml/styles/fusion.xml).
    const juce::StringArray fusionPicks{ "sfht9a5a", "ahv0sq1m", "7x5b7bf7" };
    CHECK (Proc::suggestedPersonasOf (fusion) == fusionPicks);
    withEditor ([&] (Proc& proc, juce::AudioProcessorEditor& editor) {
        const juce::String star = juce::String::fromUTF8 ("\xE2\x98\x85 ");
        juce::ComboBox* drummers = nullptr;
        juce::ComboBox* styles = nullptr;
        for (auto* b : descendants<juce::ComboBox> (editor))
        {
            if (b->getTooltip().startsWith (
                    TRANS ("The global drummer: how every part is played unless it overrides it")))
                drummers = b;
            if (b->getTooltip().startsWith (
                    TRANS ("The global style: the grooves every part plays unless it overrides it")))
                styles = b;
        }
        REQUIRE (drummers != nullptr);
        REQUIRE (styles != nullptr);
        const auto starred = [&] {
            juce::StringArray out;
            for (juce::PopupMenu::MenuItemIterator it (*drummers->getRootMenu(), true); it.next();)
                if (it.getItem().itemID > 0 && it.getItem().text.startsWith (star)) out.add (it.getItem().text);
            out.sort (true);
            return out;
        };
        const auto expected = [&] (const juce::StringArray& ids) {
            juce::StringArray out;
            for (const auto& id : ids) out.add (star + Proc::personaLabel (id));
            out.sort (true);
            return out;
        };

        proc.setStyle (fusion);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200); // the editor's timer
        CHECK (starred() == expected (fusionPicks));
        juce::StringArray names;
        for (const auto& id : fusionPicks) names.add (Proc::personaName (id));
        CHECK (styles->getTooltip().contains (
            TRANS ("Suggested drummers: %1").replace ("%1", names.joinIntoString (", "))));

        // Another style moves the stars; nothing picks the drummer for the user.
        const auto drummer = proc.drums().loadedPersona;
        proc.setStyle (reggae);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        CHECK (starred() == expected (Proc::suggestedPersonasOf (reggae)));
        CHECK (proc.drums().loadedPersona == drummer);
    });
}

TEST_CASE ("a per-part drummer override shows labels and stores the id", "[ui][parts]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* box = comboWithTooltip (editor, TRANS ("Override the global drummer for this part"));
        REQUIRE (box != nullptr);
        const auto ids = Proc::personaIds();
        REQUIRE (box->getNumItems() == ids.size() + 1); // inherit + every drummer
        CHECK (box->getItemText (1) == Proc::personaLabel (ids[0]));

        box->setSelectedId (2, juce::sendNotificationSync); // first drummer
        const auto* head = proc.structure_.at (proc.structure_.groupHead (0));
        REQUIRE (head != nullptr);
        CHECK (juce::String (head->personaOverride) == ids[0]);

        box->setSelectedId (1, juce::sendNotificationSync); // back to inherit
        CHECK (proc.structure_.at (proc.structure_.groupHead (0))->personaOverride.empty());
    });
}

TEST_CASE ("the song's mood is picked beside the drummer; a part may name its own or drop its section's",
           "[ui][parts][mood]")
{
    auto pe = *Proc::loadPersonaDef (Proc::personaIds()[0]);
    pe.id = "zz9moodu";
    pe.displayName = "Moody UI";
    pe.category = dp::Category::Custom;
    dp::Mood floor;
    floor.id = "fl00rt0m";
    floor.name = "Floor tom groove";
    dp::Mood chorus;
    chorus.id = "ch0rusch";
    chorus.section = dp::SectionKind::Chorus;
    auto plain = pe; // a drummer with no mood of its own
    plain.id = "zz9plain";
    plain.displayName = "Plain UI";
    plain.moods.clear();
    REQUIRE (Proc::saveUserPersona (plain));
    pe.moods = { floor, chorus };
    REQUIRE (Proc::saveUserPersona (pe));
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        juce::ComboBox* song = nullptr;
        juce::ComboBox* part = nullptr;
        for (auto* box : descendants<juce::ComboBox> (editor))
        {
            if (box->getComponentID() == "mood.song") song = box;
            if (box->getComponentID() == "part.mood") part = box;
        }
        REQUIRE (song != nullptr);
        REQUIRE (part != nullptr);
        juce::Button* sectionBtn = nullptr;
        for (auto* b : descendants<juce::Button> (editor))
            if (b->getComponentID() == "part.sectionMood") sectionBtn = b;
        REQUIRE (sectionBtn != nullptr);

        // A drummer with no song mood: only Normal, greyed.
        proc.setPersona ("zz9plain");
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200); // the editor's timer
        CHECK (song->getNumItems() == 1);
        CHECK_FALSE (song->isEnabled());

        // The drummer with a mood: Normal, then its song moods (its section mood is not offered).
        proc.setPersona ("zz9moodu");
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        REQUIRE (song->getNumItems() == 2);
        CHECK (song->isEnabled());
        CHECK (song->getItemText (0) == TRANS ("Normal"));
        CHECK (song->getItemText (1) == juce::translate ("Floor tom groove"));
        song->setSelectedId (2, juce::sendNotificationSync);
        CHECK (proc.songMood() == "fl00rt0m");
        song->setSelectedId (1, juce::sendNotificationSync);
        CHECK (proc.songMood().isEmpty());

        // The part: the song's mood, Normal, or one of its drummer's.
        REQUIRE (part->getNumItems() == 3);
        part->setSelectedId (3, juce::sendNotificationSync);
        CHECK (proc.structure_.at (proc.structure_.groupHead (0))->moodOverride == "fl00rt0m");
        part->setSelectedId (2, juce::sendNotificationSync);
        CHECK (proc.structure_.at (proc.structure_.groupHead (0))->moodOverride == dp::kNoMood);
        part->setSelectedId (1, juce::sendNotificationSync);
        CHECK (proc.structure_.at (proc.structure_.groupHead (0))->moodOverride.empty());
        CHECK (sectionBtn->getToggleState());
        sectionBtn->setToggleState (false, juce::sendNotificationSync);
        CHECK_FALSE (proc.structure_.at (proc.structure_.groupHead (0))->sectionMood);
    });
    REQUIRE (Proc::trashUserPersona ("zz9moodu"));
    REQUIRE (Proc::trashUserPersona ("zz9plain"));
}

TEST_CASE ("renaming the drummer reaches every picker; its tip recalls the shipped name", "[ui][pickers][names]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        const auto id = proc.drums().loadedPersona;
        const auto own = Proc::personaName (id);
        REQUIRE (Proc::originalPersonaName (id).isEmpty());

        // Rename is the Drummer menu's first item, and live.
        const auto menu = ed->drummerMenu();
        juce::PopupMenu::MenuItemIterator first (menu);
        REQUIRE (first.next());
        CHECK (first.getItem().text.startsWith (TRANS ("Rename")));
        CHECK (first.getItem().isEnabled);

        REQUIRE (ed->applyDrummerName (id, "Zora") == Proc::RenameResult::Renamed);
        auto* part = comboWithTooltip (editor, TRANS ("Override the global drummer for this part"));
        REQUIRE (part != nullptr);
        const auto ids = Proc::personaIds();
        CHECK (part->getItemText (ids.indexOf (id) + 1).startsWith ("Zora"));
        juce::ComboBox* picker = nullptr;
        for (auto* box : descendants<juce::ComboBox> (editor))
            if (box->getTooltip().startsWith (
                    TRANS ("The global drummer: how every part is played unless it overrides it")))
                picker = box;
        REQUIRE (picker != nullptr);
        // The drummer the style suggests shows its star first: the name follows it.
        const auto shown = [picker] {
            const juce::String star = juce::String::fromUTF8 ("\xE2\x98\x85 ");
            const auto text = picker->getText();
            return text.startsWith (star) ? text.substring (star.length()) : text;
        };
        CHECK (shown().startsWith ("Zora"));
        CHECK (picker->getTooltip().contains (own));

        // Back to the shipped name: the tip no longer mentions it.
        REQUIRE (ed->applyDrummerName (id, "") == Proc::RenameResult::Restored);
        CHECK (shown().startsWith (own));
        CHECK_FALSE (picker->getTooltip().contains (own));
    });
}

TEST_CASE ("a part's style picker offers only styles on the song's grid", "[ui][parts][grid]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* box = comboWithTooltip (editor, TRANS ("Override the global style for this part (styles on its grid)"));
        REQUIRE (box != nullptr);
        const auto onGrid = proc.styleIdsOnGrid();
        REQUIRE (onGrid.size() > 5);
        CHECK (onGrid.size() < Proc::styleIds().size()); // the ternary (12) styles are left out
        CHECK (box->getNumItems() == onGrid.size() + 1);  // inherit + each
        juce::StringArray shown;
        for (int i = 1; i < box->getNumItems(); ++i) shown.add (box->getItemText (i));
        for (const auto& id : Proc::styleIds())
            if (! onGrid.contains (id)) CHECK_FALSE (shown.contains (Proc::styleLabel (id)));
    });
}

TEST_CASE ("the Intro settings show only on an Intro part", "[ui][parts][intro]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        // Selecting a part as a click on its row does.
        const auto select = [&editor] (int i) {
            for (auto* r : descendants<PartRow> (editor))
                if (r->getComponentID() == "part.row." + juce::String (i) && r->onSelectPart)
                    r->onSelectPart ((std::size_t) i);
        };
        auto* countIn = comboWithTooltip (editor, TRANS ("Intro parts only: how the first bar counts the band in"));
        REQUIRE (countIn != nullptr);
        REQUIRE (proc.structure_.at (0)->kind == dp::SectionKind::Intro);
        select (0);
        CHECK (countIn->isVisible());
        select (1); // a Verse: no intro to set
        CHECK_FALSE (countIn->isVisible());
        juce::Label* caption = nullptr;
        for (auto* l : descendants<juce::Label> (editor))
            if (l->getText() == TRANS ("Count-in")) caption = l;
        REQUIRE (caption != nullptr);
        CHECK_FALSE (caption->isVisible()); // its caption goes with it
        select (0);
        CHECK (countIn->isVisible());
        CHECK (caption->isVisible());
    });
}

TEST_CASE ("the part intro combos pin an override and 'drummer's' clears it", "[ui][parts][intro]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* countIn = comboWithTooltip (editor, TRANS ("Intro parts only: how the first bar counts the band in"));
        auto* body = comboWithTooltip (editor, TRANS ("Intro parts only: what the other intro bars play"));
        REQUIRE (countIn != nullptr);
        REQUIRE (body != nullptr);
        const auto head = [&] {
            return proc.structure_.at (proc.structure_.groupHead (0));
        };
        REQUIRE_FALSE (head()->introOverride.has_value()); // follows the drummer by default
        const auto drummers = proc.resolvedIntroDials (0);

        countIn->setSelectedId (4, juce::sendNotificationSync); // Hi-hat
        REQUIRE (head()->introOverride.has_value());
        CHECK (head()->introOverride->countIn == dp::CountIn::Hihat);
        // The untouched fields keep what the drummer plays.
        CHECK (head()->introOverride->body == drummers.body);
        CHECK (body->getSelectedId() == 2 + (int) head()->introOverride->body);

        body->setSelectedId (3, juce::sendNotificationSync); // Ride
        CHECK (head()->introOverride->body == dp::IntroBody::Ride);
        CHECK (head()->introOverride->countIn == dp::CountIn::Hihat); // earlier pin kept

        countIn->setSelectedId (1, juce::sendNotificationSync); // drummer's
        CHECK_FALSE (head()->introOverride.has_value());
        CHECK (body->getSelectedId() == 1);

        // How the last beat leads in: each gesture by name.
        auto* pickup = comboWithTooltip (
            editor,
            TRANS ("Intro parts only: how the last beat leads into the song (a roll, one snare hit, a flam, the "
                   "toms, an opening hi-hat), then a crash on the next part. A simpler song plays a simpler one"));
        REQUIRE (pickup != nullptr);
        pickup->setSelectedId (2 + (int) dp::IntroPickup::Toms, juce::sendNotificationSync);
        REQUIRE (head()->introOverride.has_value());
        CHECK (head()->introOverride->pickup == dp::IntroPickup::Toms);
    });
}

TEST_CASE ("the song's ending shows on its last part, Simplify on the dials and in the part's habits",
           "[ui][parts][simplify]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        const auto select = [&editor] (int i) {
            for (auto* r : descendants<PartRow> (editor))
                if (r->getComponentID() == "part.row." + juce::String (i) && r->onSelectPart)
                    r->onSelectPart ((std::size_t) i);
        };
        const auto byId = [&editor] (const juce::String& id) -> juce::Component* {
            for (auto* c : descendants<juce::Component> (editor))
                if (c->getComponentID() == id) return c;
            return nullptr;
        };
        auto* ending = dynamic_cast<juce::ComboBox*> (byId ("part.ending"));
        REQUIRE (ending != nullptr);
        const int last = (int) proc.structure_.size() - 1;
        select (0);
        CHECK_FALSE (ending->isVisible());
        select (last);
        CHECK (ending->isVisible());
        ending->setSelectedId (2 + (int) dp::Ending::Fade, juce::sendNotificationSync);
        CHECK (proc.resolvedOutroDials ((std::size_t) last).ending == dp::Ending::Fade);
        auto* length = dynamic_cast<juce::ComboBox*> (byId ("part.endingBars"));
        REQUIRE (length != nullptr);
        CHECK (length->isVisible());
        length->setSelectedId (1 + 3, juce::sendNotificationSync); // 3 bars
        CHECK (proc.resolvedOutroDials ((std::size_t) last) == dp::OutroDials{ dp::Ending::Fade, 3 }); // both kept
        ending->setSelectedId (1, juce::sendNotificationSync); // the drummer's
        CHECK_FALSE (proc.structure_.at ((std::size_t) last)->outroOverride.has_value());
        CHECK (length->getSelectedId() == 1);

        // The dial is the host parameter; the part's own value wins over it.
        auto* dial = dynamic_cast<juce::Slider*> (byId ("drums.simplify"));
        REQUIRE (dial != nullptr);
        dial->setValue (0.4, juce::sendNotificationSync);
        CHECK (proc.apvts.getRawParameterValue ("simplify")->load() == Catch::Approx (0.4f));
        CHECK (proc.resolvedSimplify (0) == Catch::Approx (0.4f));
        HabitsDock habits (proc); // the Habits tab, the part's own value
        habits.setPart (0);
        juce::Slider* own = nullptr;
        for (auto* c : descendants<juce::Slider> (habits))
            if (c->getComponentID() == "habits.simplify") own = c;
        REQUIRE (own != nullptr);
        CHECK (own->getValue() == Catch::Approx (0.4)); // follows the dial until moved
        own->setValue (0.9, juce::sendNotificationSync);
        CHECK (proc.partHasSimplify (0));
        CHECK (proc.resolvedSimplify (0) == Catch::Approx (0.9f));
        CHECK (proc.resolvedSimplify ((std::size_t) last) == Catch::Approx (0.4f));
    });
}

/**
 * Whether the user's real cursor is over `window` right now: its genuine events
 * would retarget an injected hover (measured: the flaky failures were exactly
 * the runs where the cursor sat on the test window).
 * @param window a component on the desktop.
 * @return true when the real cursor is inside it.
 */
static bool realCursorOver (juce::Component& window)
{ return window.getScreenBounds().contains (juce::Desktop::getMousePosition()); }

/**
 * Put `window` where it owns `localPoint` (no other window covers it -- the
 * macOS peer drops events there: NSViewComponentPeer::contains ->
 * isWindowAtPoint) and the real cursor is not over it.
 * @param window a component already on the desktop.
 * @param localPoint the point that must receive the injected events.
 * @return false when no screen position qualifies.
 */
static bool placeForInjection (juce::Component& window, juce::Point<int> localPoint)
{
    auto* peer = window.getPeer();
    const auto ok = [&] {
        return peer->contains (localPoint, true) && ! realCursorOver (window);
    };
    if (ok()) return true;
    for (const auto& d : juce::Desktop::getInstance().getDisplays().displays)
    {
        const auto area = d.userBounds.toNearestInt();
        for (int y = area.getY(); y + window.getHeight() <= area.getBottom() + 1; y += 120)
            for (int x = area.getX(); x + window.getWidth() <= area.getRight() + 1; x += 160)
            {
                window.setTopLeftPosition (x, y);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
                if (ok()) return true;
            }
    }
    return false;
}

/**
 * Hover a component through the editor's window peer (the OS mouse entry
 * point) and wait past HoverTip's delay, with the window placed where it can
 * receive the events. An attempt the real cursor walked into is retried.
 * @param editor the editor (put on the desktop for the duration).
 * @param pick finds the component to hover once the editor is shown.
 * @return the overlay; nullptr when it is missing; std::nullopt when this
 *         desktop cannot host the test right now (the caller SKIPs).
 */
static std::optional<HoverTip*> hover (juce::AudioProcessorEditor& editor,
                                       const std::function<juce::Component*(juce::AudioProcessorEditor&)>& pick)
{
    editor.setAlwaysOnTop (true);
    editor.setVisible (true);
    editor.addToDesktop (0);
    editor.toFront (true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200); // let the window come up
    auto* peer = editor.getPeer();
    auto* target = pick (editor);
    if (peer == nullptr || target == nullptr) return nullptr;
    const auto at = editor.getLocalPoint (target, target->getLocalBounds().getCentre());

    for (int attempt = 0; attempt < 3; ++attempt)
    {
        if (! placeForInjection (editor, at)) return std::nullopt;
        for (const auto p : { at.toFloat() + juce::Point<float> (2.0f, 0.0f), at.toFloat() })
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, p, {}, 0.0f, 0.0f,
                                    juce::Time::currentTimeMillis());
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1500); // past HoverTip's 1 s delay
        if (realCursorOver (editor)) continue; // the user's cursor interfered: redo it elsewhere
        const auto tips = descendants<HoverTip> (editor);
        return tips.size() == 1 ? tips.front() : nullptr;
    }
    return std::nullopt;
}

/**
 * Whether the overlay is shown AND painted on top: the editor's pixels inside
 * it are the tooltip background, not the control underneath.
 * @param editor the editor.
 * @param tip the overlay.
 * @return true when the tip is really visible.
 */
static bool tipIsOnScreen (juce::AudioProcessorEditor& editor, HoverTip& tip)
{
    if (! tip.isVisible() || tip.getWidth() <= 0) return false;
    const auto snap = editor.createComponentSnapshot (tip.getBounds(), true, 1.0f);
    return snap.getPixelAt (snap.getWidth() / 2, 2) == tip.findColour (juce::TooltipWindow::backgroundColourId);
}

TEST_CASE ("hovering a control shows its tooltip (mouse via the window peer)", "[ui][tooltip]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        const auto tip = hover (editor, [] (juce::AudioProcessorEditor& ed) -> juce::Component* {
            for (auto* c : descendants<juce::Component> (ed))
                if (auto* tc = dynamic_cast<juce::TooltipClient*> (c);
                    tc != nullptr && tc->getTooltip().isNotEmpty() && c->isShowing() && c->getWidth() > 4)
                    return c;
            return nullptr;
        });
        if (! tip) SKIP ("no screen position lets the test window receive mouse events here");
        REQUIRE (*tip != nullptr);
        CHECK (tipIsOnScreen (editor, **tip));
        editor.removeFromDesktop();
    });
}

TEST_CASE ("a test that leaves early never leaves its editor on the desktop", "[ui][harness]")
{
    // A SKIP or a failed REQUIRE throws out of the test body. The editor must
    // still go, or it outlives its processor and the next mouse event reaches it
    // (a use-after-free the CI runner hit, where the hover tests skip).
    const int before = juce::Desktop::getInstance().getNumComponents();
    CHECK_THROWS (withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        editor.addToDesktop (0);
        throw std::runtime_error ("leaves early");
    }));
    CHECK (juce::Desktop::getInstance().getNumComponents() == before);
}

TEST_CASE ("hovering a field's label shows its control's tooltip", "[ui][tooltip]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        // The part dock's "Drummer" label, right above its override menu.
        auto* box = comboWithTooltip (editor, TRANS ("Override the global drummer for this part"));
        REQUIRE (box != nullptr);
        const auto tip = hover (editor, [box] (juce::AudioProcessorEditor&) -> juce::Component* {
            for (auto* l : descendants<juce::Label> (*box->getParentComponent()))
                if (l->getText() == TRANS ("Drummer") && l->isShowing()) return l;
            return nullptr;
        });
        if (! tip) SKIP ("no screen position lets the test window receive mouse events here");
        REQUIRE (*tip != nullptr);
        CHECK (tipIsOnScreen (editor, **tip));
        editor.removeFromDesktop();
    });
}

TEST_CASE ("every field caption explains its field on hover", "[ui][tooltip]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        // Captions are TipLabels (main dials and pickers, Part setup, Pocket,
        // Habits, Fill rows): each must resolve to a non-empty tooltip. A
        // TabbedComponent only parents its CURRENT tab, so visit every tab.
        editor.setSize (editor.getWidth(), editor.getHeight()); // lay out once
        const auto tabs = descendants<juce::TabbedComponent> (editor);
        REQUIRE (tabs.size() == 1);
        std::set<TipLabel*> seen;
        for (int t = 0; t < tabs.front()->getNumTabs(); ++t)
        {
            tabs.front()->setCurrentTabIndex (t);
            for (auto* l : descendants<TipLabel> (editor))
                if (seen.insert (l).second)
                {
                    INFO ("tab '" << tabs.front()->getTabNames()[t] << "' caption '" << l->getText() << "'");
                    CHECK (l->getTooltip().isNotEmpty());
                }
        }
        CHECK (seen.size() > 30);

        // A plain Label in a tab is a group title (bold) or a note (a sentence,
        // ending with a full stop); anything else captions a field and must be a
        // TipLabel, or hovering the caption explains nothing.
        for (int t = 0; t < tabs.front()->getNumTabs(); ++t)
        {
            tabs.front()->setCurrentTabIndex (t);
            for (auto* l : descendants<juce::Label> (*tabs.front()->getTabContentComponent (t)))
            {
                if (dynamic_cast<TipLabel*> (l) != nullptr || l->getText().isEmpty()) continue;
                if (dynamic_cast<juce::ComboBox*> (l->getParentComponent()) != nullptr) continue; // its text field
                if (dynamic_cast<juce::Slider*> (l->getParentComponent()) != nullptr) continue;   // its value box
                const bool title = l->getFont().isBold();
                const bool note = l->getText().trim().endsWithChar ('.');
                INFO ("tab '" << tabs.front()->getTabNames()[t] << "' label '" << l->getText() << "'");
                CHECK ((title || note || l->getTooltip().isNotEmpty()));
            }
        }
    });
}

TEST_CASE ("the main dials' tooltips follow the UI language", "[ui][tooltip][i18n]")
{
    Proc proc;
    proc.langCode_ = "fr"; // the editor installs the language it is built with
    auto* editor = proc.createEditorAndMakeActive();
    REQUIRE (editor != nullptr);

    // Caption -> the dial's English tooltip (the TRANS key it must NOT show in French).
    const std::pair<const char*, const char*> dials[] = {
        { "Power", "Power: overall intensity. Scales velocity and the engine's reduction. Host-automatable." },
        { "Percussion",
          "Percussion: how much hand/Latin percussion joins the drums, from 0 (none) to 100 (all of it). Host-automatable." },
        { "Timing",
          "Global timing: push every hit ahead of the beat (rushed) or behind it (laid back), up to 20 ms. "
          "Centre is neutral. Host-automatable." },
        { "Accents",
          "Accents: how busy and ornamented the drummer plays (crashes, open hats, kick pushes, tom runs). "
          "100% = the drummer as authored. A part can override it (Habits tab)." },
    };
    const auto captions = descendants<TipLabel> (*editor);
    for (const auto& [caption, english] : dials)
    {
        TipLabel* found = nullptr;
        for (auto* l : captions)
            if (l->getText() == TRANS (caption)) found = l;
        INFO ("dial " << caption);
        REQUIRE (found != nullptr);
        const auto tip = found->getTooltip();
        CHECK (tip.isNotEmpty());
        CHECK (tip != juce::String (english)); // translated, not the English key
    }

    proc.editorBeingDeleted (editor);
    delete editor;
    dp::i18n::applyLanguage ("en"); // leave the process in English for other tests
}

TEST_CASE ("moving to another control waits the full delay again", "[ui][tooltip]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        // Two showing controls with distinct tooltips, in the part dock.
        auto* first = comboWithTooltip (editor, TRANS ("Override the global style for this part (styles on its grid)"));
        auto* second = comboWithTooltip (editor, TRANS ("Override the global drummer for this part"));
        REQUIRE (first != nullptr);
        REQUIRE (second != nullptr);

        const auto hovered =
            hover (editor, [first] (juce::AudioProcessorEditor&) -> juce::Component* { return first; });
        if (! hovered) SKIP ("no screen position lets the test window receive mouse events here");
        auto* tip = *hovered;
        REQUIRE (tip != nullptr);
        REQUIRE (tipIsOnScreen (editor, *tip)); // the first tip is up

        // Hop straight onto the second control: no instant re-show.
        auto* peer = editor.getPeer();
        REQUIRE (peer != nullptr);
        const auto at = editor.getLocalPoint (second, second->getLocalBounds().getCentre()).toFloat();
        if (! peer->contains (at.toInt(), true) || realCursorOver (editor))
            SKIP ("this desktop cannot receive the second hover right now (covered, or the real cursor is on it)");
        for (const auto p : { at + juce::Point<float> (2.0f, 0.0f), at })
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, p, {}, 0.0f, 0.0f,
                                    juce::Time::currentTimeMillis());
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        if (realCursorOver (editor)) SKIP ("the real cursor entered the test window mid-test");
        CHECK_FALSE (tip->isVisible());

        juce::MessageManager::getInstance()->runDispatchLoopUntil (1200); // the delay has now elapsed
        if (realCursorOver (editor)) SKIP ("the real cursor entered the test window mid-test");
        CHECK (tipIsOnScreen (editor, *tip));
        editor.removeFromDesktop();
    });
}

namespace
{
/**
 * Write a 4-bar 4/4 drum clip (GM channel 10: kick 1 & 3, snare 2 & 4, closed
 * hat on 8ths) as a format-1 Standard MIDI File.
 * @param file where to write it.
 * @return true when written.
 */
bool writeDrumClip (const juce::File& file)
{
    constexpr int ppq = 480;
    juce::MidiMessageSequence seq;
    for (int bar = 0; bar < 4; ++bar)
        for (int eighth = 0; eighth < 8; ++eighth)
        {
            const double t = (bar * 8 + eighth) * (ppq / 2.0);
            auto hit = [&] (int note, int vel) {
                seq.addEvent (juce::MidiMessage::noteOn (10, note, (juce::uint8) vel), t);
                seq.addEvent (juce::MidiMessage::noteOff (10, note), t + 60.0);
            };
            hit (42, 80);                                // closed hat
            if (eighth == 0 || eighth == 4) hit (36, 110); // kick on 1 and 3
            if (eighth == 2 || eighth == 6) hit (38, 105); // snare on 2 and 4
        }
    seq.updateMatchedPairs();
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);
    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && mf.writeTo (out);
}
} // namespace

TEST_CASE ("a MIDI import shows the new style in the picker, by label", "[ui][pickers][import]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        const auto before = Proc::styleIds();
        const auto loadedLabel = Proc::styleLabel (proc.loadedStyle);

        const auto clip = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getNonexistentChildFile ("dp-groove", ".mid", false);
        REQUIRE (writeDrumClip (clip));
        ed->importMidi (clip);
        clip.deleteFile();

        // Exactly one new style, with a private short id.
        juce::String newId;
        for (const auto& id : Proc::styleIds())
            if (! before.contains (id)) newId = id;
        REQUIRE (newId.isNotEmpty());
        CHECK (isShortId (newId));

        // The live style picker (the box holding the loaded style) lists it by
        // label, keeps its sub-menus, still shows the loaded style, no raw id.
        juce::ComboBox* picker = nullptr;
        for (auto* box : descendants<juce::ComboBox> (editor))
            for (juce::PopupMenu::MenuItemIterator it (*box->getRootMenu(), true); it.next();)
                if (it.getItem().text == loadedLabel) picker = box;
        REQUIRE (picker != nullptr);
        bool listed = false, hasSubMenus = false;
        for (juce::PopupMenu::MenuItemIterator it (*picker->getRootMenu(), true); it.next();)
        {
            const auto& item = it.getItem();
            hasSubMenus = hasSubMenus || item.subMenu != nullptr;
            listed = listed || item.text == Proc::styleLabel (newId);
            CHECK_FALSE (isShortId (item.text));
        }
        CHECK (listed);
        CHECK (hasSubMenus);
        CHECK (picker->getText() == loadedLabel);

        // Leave the shared temp data dir as we found it.
        juce::File (juce::SystemStats::getEnvironmentVariable ("DP_DATA_DIR", {}))
            .getChildFile ("user")
            .getChildFile ("styles")
            .deleteRecursively();
    });
}

TEST_CASE ("every tab renders (PNG snapshots for review when DP_UI_SNAPSHOT_DIR is set)", "[ui][snapshot]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        const auto tabs = descendants<juce::TabbedComponent> (editor);
        REQUIRE (tabs.size() == 1);
        const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
        for (int t = 0; t < tabs.front()->getNumTabs(); ++t)
        {
            tabs.front()->setCurrentTabIndex (t);
            const auto name = tabs.front()->getTabNames()[t];
            INFO ("tab " << name);
            CHECK (tabs.front()->getCurrentContentComponent()->isVisible()); // isShowing() needs a window

            const auto img = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            REQUIRE (img.isValid());
            // Not a blank frame: the rendered UI has more than one colour.
            bool varied = false;
            const auto first = img.getPixelAt (0, 0);
            for (int y = 0; y < img.getHeight() && ! varied; y += 7)
                for (int x = 0; x < img.getWidth() && ! varied; x += 7) varied = img.getPixelAt (x, y) != first;
            CHECK (varied);

            if (outDir.isNotEmpty())
            {
                const auto file = juce::File (outDir).getChildFile (
                    "tab-" + juce::String (t + 1) + "-"
                    + name.retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz") + ".png");
                juce::File (outDir).createDirectory();
                file.deleteFile();
                juce::FileOutputStream out (file);
                juce::PNGImageFormat png;
                CHECK ((out.openedOk() && png.writeImageToStream (img, out)));
            }
        }
    });
}

TEST_CASE ("the pad grid header names the kit, never its id", "[ui][pickers]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        REQUIRE (proc.drums().loadedKit.isNotEmpty());
        const auto title = ed->padsTitle();
        CHECK_FALSE (title.contains (proc.drums().loadedKit));
        CHECK (title.contains (Proc::kitLabel (proc.drums().loadedKit).upToFirstOccurrenceOf (" ", false, false)));
    });
}

TEST_CASE ("the Rhythm visualizer button sits right of the pads title and opens a window of its own", "[ui][rhythm]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        juce::TextButton* btn = nullptr;
        for (auto* b : descendants<juce::TextButton> (editor))
            if (b->getButtonText() == "Rhythm visualizer") btn = b;
        REQUIRE (btn != nullptr);

        const auto windowsBefore = juce::TopLevelWindow::getNumTopLevelWindows();
        btn->onClick();
        CHECK (juce::TopLevelWindow::getNumTopLevelWindows() == windowsBefore + 1);
        btn->onClick(); // a second click shows the same window, it does not make another
        CHECK (juce::TopLevelWindow::getNumTopLevelWindows() == windowsBefore + 1);

        // The window floats over the plug-in, not behind it.
        juce::TopLevelWindow* win = nullptr;
        for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
            if (auto* w = juce::TopLevelWindow::getTopLevelWindow (i); w->getName() == "Rhythm visualizer") win = w;
        REQUIRE (win != nullptr);
        CHECK (win->isAlwaysOnTop());
    });
}

TEST_CASE ("a part's power shows the power it plays at, the Power dial plus its offset, and follows the dial",
           "[ui][parts][power]")
{
    Proc proc;
    proc.apvts.getParameter ("power")->setValueNotifyingHost (0.6f);
    proc.setPartPowerOffset (0, 0.2f);
    PartSetupDock dock (proc);
    dock.setPart (0);
    ValueSlider* power = nullptr;
    for (auto* s : descendants<ValueSlider> (dock))
        if (s->getComponentID() == "part.power") power = s;
    REQUIRE (power != nullptr);
    const auto arrow = juce::String::fromUTF8 (" \xE2\x86\x92 ");
    CHECK (power->getTextFromValue (power->getValue()) == "+20" + arrow + "80 %");
    CHECK (juce::roundToInt (power->getValueFromText ("+20" + arrow + "80 %")) == 20); // typing reads the offset
    CHECK (juce::roundToInt (power->getValueFromText ("-15")) == -15);

    const auto shown = [&] { // what the slider's box says
        auto boxes = descendants<juce::Label> (*power);
        return boxes.empty() ? juce::String() : boxes.front()->getText();
    };
    CHECK (shown() == "+20" + arrow + "80 %");
    proc.apvts.getParameter ("power")->setValueNotifyingHost (0.9f); // the dial moves (automation)
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    CHECK (shown() == "+20" + arrow + "100 %"); // never past 100
}

TEST_CASE ("the colour picker colours the part it was opened on, and outlives its dock harmlessly",
           "[ui][parts][colour]")
{
    Proc proc;
    REQUIRE (proc.structure_.size() >= 2);
    REQUIRE (proc.structure_.groupHead (0) != proc.structure_.groupHead (1));
    auto dock = std::make_unique<PartSetupDock> (proc);
    dock->setPart (0);
    juce::TextButton* pick = nullptr;
    for (auto* b : descendants<juce::TextButton> (*dock))
        if (b->getButtonText() == TRANS ("Pick / reset")) pick = b;
    REQUIRE (pick != nullptr);
    pick->onClick();
    juce::ColourSelector* sel = nullptr;
    for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
        if (auto* c = juce::Desktop::getInstance().getComponent (i))
            for (auto* s : descendants<juce::ColourSelector> (*c)) sel = s;
    REQUIRE (sel != nullptr);
    juce::Component::SafePointer<juce::Component> box (sel->getParentComponent());

    dock->setPart (1); // the song moved on to part 1 while the picker is open
    sel->setCurrentColour (juce::Colours::red);
    sel->dispatchPendingMessages(); // the change message, now (ChangeBroadcaster)
    CHECK (proc.structure_.at (proc.structure_.groupHead (0))->colorOverride == "ff0000");
    CHECK (proc.structure_.at (proc.structure_.groupHead (1))->colorOverride.empty());

    dock.reset(); // the editor closed with the picker open
    sel->setCurrentColour (juce::Colours::blue);
    sel->dispatchPendingMessages(); // no call into the dead dock
    CHECK (proc.structure_.at (proc.structure_.groupHead (0))->colorOverride == "ff0000");
    if (auto* call = dynamic_cast<juce::CallOutBox*> (box.getComponent())) call->dismiss(); // closed as a click would
    for (int i = 0; i < 20 && box != nullptr; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    CHECK (box == nullptr);
}

TEST_CASE ("an editor closing after a newer one opened leaves the newer one's project callbacks", "[ui][editor]")
{
    Proc proc;
    std::unique_ptr<juce::AudioProcessorEditor> older (proc.createEditor());
    std::unique_ptr<juce::AudioProcessorEditor> newer (proc.createEditor()); // a host that overlaps them
    older.reset();
    CHECK (proc.onStructureRestored != nullptr); // a project load still refreshes the open editor
    CHECK (proc.onViewRestored != nullptr);
    newer.reset();
    CHECK (proc.onStructureRestored == nullptr); // none left pointing at a closed editor
}

TEST_CASE ("a dialog left open closes with the editor", "[ui][dialog]")
{
    const auto before = juce::TopLevelWindow::getNumTopLevelWindows();
    withEditor ([before] (Proc&, juce::AudioProcessorEditor& editor) {
        juce::TextButton* wizard = nullptr;
        for (auto* b : descendants<juce::TextButton> (editor))
            if (b->getButtonText().startsWith (TRANS ("Song wizard"))) wizard = b;
        REQUIRE (wizard != nullptr);
        wizard->onClick();
        CHECK (juce::TopLevelWindow::getNumTopLevelWindows() == before + 1);
    });
    // Its panel holds the processor by reference: it must not outlive the editor.
    CHECK (juce::TopLevelWindow::getNumTopLevelWindows() == before);
}

TEST_CASE ("what cannot change while the host plays is greyed, the rest stays live", "[ui][transport]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        auto* tabs = descendants<juce::TabbedComponent> (editor).front();
        juce::TextButton* bridge = nullptr; // the MIDI and reports menu (the map stays live)
        for (auto* b : descendants<juce::TextButton> (editor))
            if (b->getTooltip().startsWith (TRANS ("MIDI and reports"))) bridge = b;
        REQUIRE (bridge != nullptr);
        juce::Slider* power = nullptr;
        for (auto* s : descendants<juce::Slider> (editor))
            if (s->getTooltip().startsWith ("Power:")) power = s;
        REQUIRE (power != nullptr);

        // Stopped: everything can be edited.
        proc.playing_.store (false);
        ed->refreshTransportLock();
        const auto locked = ed->transportLockedComponents();
        REQUIRE (locked.size() > 10); // the fixed controls plus one row per part
        for (auto* c : locked) CHECK (c->isEnabled());

        // Playing: the locked list, every control of the Part panel, and the new
        // rows after a rebuild are greyed; Power and the MIDI map stay live.
        proc.playing_.store (true);
        ed->refreshTransportLock();
        for (auto* c : locked)
        {
            CHECK_FALSE (c->isEnabled());
            CHECK (ed->isTransportLocked (c));
        }
        for (int t = 0; t < tabs->getNumTabs(); ++t)
        {
            auto* tab = tabs->getTabContentComponent (t);
            for (auto* box : descendants<juce::ComboBox> (*tab)) CHECK_FALSE (box->isEnabled());
            for (auto* slider : descendants<juce::Slider> (*tab)) CHECK_FALSE (slider->isEnabled());
            for (auto* button : descendants<juce::Button> (*tab)) CHECK_FALSE (button->isEnabled());
        }
        CHECK (power->isEnabled());
        CHECK (bridge->isEnabled());
        CHECK_FALSE (ed->isTransportLocked (power));
        CHECK_FALSE (ed->isTransportLocked (bridge));
        // The kit changes while playing (from the next bars); only its editing waits for the stop.
        for (auto* c : descendants<juce::ComboBox> (editor))
            if (c->getComponentID() == "kit.picker")
            {
                CHECK (c->isEnabled());
                CHECK_FALSE (ed->isTransportLocked (c));
            }

        ed->refreshStructure(); // rows are rebuilt while playing
        for (auto* c : ed->transportLockedComponents()) CHECK_FALSE (c->isEnabled());

        const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
        if (outDir.isNotEmpty())
        {
            const auto img = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            const auto file = juce::File (outDir).getChildFile ("playing-locked.png");
            juce::File (outDir).createDirectory();
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat png;
            CHECK ((out.openedOk() && png.writeImageToStream (img, out)));
        }

        // Stopped again: everything is editable again.
        proc.playing_.store (false);
        ed->refreshTransportLock();
        for (auto* c : ed->transportLockedComponents()) CHECK (c->isEnabled());
    });
}

TEST_CASE ("the kit editor: off the screen is as before, on it shows its tools, never while playing", "[ui][kit]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        const auto buttons = descendants<juce::TextButton> (editor);
        const auto visibleWith = [&] (const juce::String& text) {
            for (auto* b : buttons)
                if (b->getButtonText() == text) return b->isVisible();
            return false;
        };
        CHECK_FALSE (ed->isKitEditMode());
        CHECK_FALSE (visibleWith (TRANS ("Save as new kit...")));

        ed->setKitEditMode (true);
        CHECK (ed->isKitEditMode());
        CHECK (visibleWith (TRANS ("Save as new kit...")));
        CHECK (visibleWith (TRANS ("List...")));

        const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
        if (outDir.isNotEmpty())
        {
            REQUIRE (proc.editKit ([] (dp::KitDef& k) {
                dp::mutePad (k, dp::Piece::HighMidTom);
                dp::setPadNote (k, dp::Piece::FloorTom, 90);
                dp::setPadLabel (k, dp::Piece::FloorTom, "Taiko");
                dp::removePad (k, dp::Piece::ClosedHat);
                std::vector<dp::Piece> reset;
                dp::redirectPad (k, dp::Piece::LowTom, dp::Piece::FloorTom, reset);
            }));
            ed->refreshStructure(); // any redraw
            for (int i = 0; i < 2; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            const auto img = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            juce::File (outDir).createDirectory();
            const auto file = juce::File (outDir).getChildFile ("kit-edit-top.png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat png;
            CHECK ((out.openedOk() && png.writeImageToStream (img, out)));
            // The pad area is below the fold of a 1000 px window: also snapshot the whole canvas.
            if (auto* vp = descendants<juce::Viewport> (editor).front(); vp->getViewedComponent() != nullptr)
            {
                auto* canvas = vp->getViewedComponent();
                const auto full = canvas->createComponentSnapshot (canvas->getLocalBounds(), true, 1.0f);
                const auto f2 = juce::File (outDir).getChildFile ("kit-edit-full.png");
                f2.deleteFile();
                juce::FileOutputStream out2 (f2);
                CHECK ((out2.openedOk() && png.writeImageToStream (full, out2)));
            }
        }

        // The host starts playing: the editing tools go away by themselves.
        proc.playing_.store (true);
        ed->refreshTransportLock();
        CHECK_FALSE (ed->isKitEditMode());
        CHECK_FALSE (visibleWith (TRANS ("Save as new kit...")));
        ed->setKitEditMode (true); // and it can not be turned on while playing
        CHECK_FALSE (ed->isKitEditMode());
        proc.playing_.store (false);
        ed->refreshTransportLock();
        ed->setKitEditMode (true);
        CHECK (ed->isKitEditMode());
    });
}

TEST_CASE ("the kit editor's words are translated", "[ui][kit][i18n]")
{
    for (const juce::String lang : { "fr", "es" })
    {
        dp::i18n::applyLanguage (lang);
        for (const char* key : { "Edit kit", "Save as new kit...", "Remove from kit", "Mute", "Redirect to...",
                                 "Change note...", "Same family", "Other pads", "Revert to kit", "Delete this kit",
                                 "Prefs...", "Preferences", "modified", "muted", "Change kit?" })
        {
            INFO (lang.toStdString() << " " << key);
            if (lang == "es" && juce::String (key) == "Prefs...") continue; // the same short word in Spanish
            CHECK (juce::translate (key) != juce::String (key));
        }
    }
    dp::i18n::applyLanguage ("en");
}

TEST_CASE ("locking a part from its row greys what it ignores, and unlocking gives it back", "[ui][lock]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        REQUIRE (proc.structure_.size() >= 2);
        auto locks = descendants<juce::DrawableButton> (editor);
        REQUIRE (locks.size() == proc.structure_.size()); // one padlock per row
        juce::ToggleButton* second = nullptr;
        for (auto* t : descendants<juce::ToggleButton> (editor))
            if (t->getButtonText() == TRANS ("Use the 2nd kick and snare")) second = t;
        REQUIRE (second != nullptr);
        auto* tabs = descendants<juce::TabbedComponent> (editor).front();

        locks[1]->triggerClick();
        pumpUntil ([&] { return proc.structure_.at (1)->locked; });
        REQUIRE (proc.structure_.at (1)->locked);
        CHECK (ed->selectedPart() == 1); // the tabs follow the part just locked
        CHECK (locks[1]->getToggleState());
        for (int t = 1; t < tabs->getNumTabs(); ++t) // Pocket, Habits, Fill
            CHECK_FALSE (tabs->getTabContentComponent (t)->isEnabled());
        CHECK (second->isEnabled()); // the drums are not a composition setting
        auto* styleOverride =
            comboWithTooltip (editor, TRANS ("Override the global style for this part (styles on its grid)"));
        REQUIRE (styleOverride != nullptr);
        CHECK_FALSE (styleOverride->isEnabled());
        CHECK (ed->isPartLocked (styleOverride));

        // Bars and repeats of a locked part do not move.
        const auto bars = proc.structure_.at (1)->bars;
        proc.setPartBars (1, bars + 1);
        CHECK (proc.structure_.at (1)->bars == bars);

        // Another part is not locked: its tabs are live.
        auto rows = descendants<PartRow> (editor);
        REQUIRE (rows.size() == proc.structure_.size());
        rows[0]->onSelectPart (0); // what a click on the row does
        CHECK (ed->selectedPart() == 0);
        for (int t = 1; t < tabs->getNumTabs(); ++t) CHECK (tabs->getTabContentComponent (t)->isEnabled());
        CHECK (styleOverride->isEnabled());

        locks[1]->triggerClick();
        pumpUntil ([&] { return ! proc.structure_.at (1)->locked; });
        CHECK_FALSE (proc.structure_.at (1)->locked);
        CHECK (proc.structure_.at (1)->frozen.empty());
        for (int t = 1; t < tabs->getNumTabs(); ++t) CHECK (tabs->getTabContentComponent (t)->isEnabled());

        const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
        if (outDir.isNotEmpty())
        {
            locks[2 % locks.size()]->triggerClick();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            const auto img = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            juce::File (outDir).createDirectory();
            const auto file = juce::File (outDir).getChildFile ("part-rows-locked.png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat png;
            CHECK ((out.openedOk() && png.writeImageToStream (img, out)));
        }
    });
}

TEST_CASE ("the song structure's words are translated", "[ui][lock][i18n]")
{
    for (const juce::String lang : { "fr", "es" })
    {
        dp::i18n::applyLanguage (lang);
        for (const char* key : { "Parts",
                                 "Part",
                                 "Bars",
                                 "Repeats",
                                 "Link",
                                 "Lock",
                                 "Order",
                                 "Verse",
                                 "Pre-Chorus",
                                 "Chorus",
                                 "Bridge",
                                 "Drum Solo",
                                 "Other",
                                 "Remove this part",
                                 "Move this part up",
                                 "Move this part down",
                                 "with",
                                 "locked",
                                 "Use the 2nd kick and snare",
                                 "Lock this part: it keeps the notes it plays now",
                                 "This part is locked: unlock it to change this" })
        {
            INFO (lang.toStdString() << " " << key);
            CHECK (juce::translate (key) != juce::String (key));
        }
    }
    dp::i18n::applyLanguage ("en");
}

namespace
{
/**
 * Whether the editor shows `edit` on its Edit kit switch and `tip` on the Fill
 * tab's Density dial, and no Fill dial left in English.
 * @param editor the open editor.
 * @param edit the expected Edit kit caption.
 * @param tip the expected Density tooltip.
 */
void checkLanguage (juce::AudioProcessorEditor& editor, const juce::String& edit, const juce::String& tip)
{
    bool editKit = false;
    for (auto* t : descendants<juce::ToggleButton> (editor)) editKit = editKit || t->getButtonText() == edit;
    CHECK (editKit);
    auto* fill = descendants<juce::TabbedComponent> (editor).front()->getTabContentComponent (3);
    const auto sliders = descendants<juce::Slider> (*fill);
    REQUIRE (sliders.size() > 10);
    CHECK (sliders.front()->getTooltip() == tip + "\n" + ValueSlider::wheelHint()); // the wheel gesture after it
    for (auto* s : sliders) CHECK_FALSE (s->getTooltip().startsWith ("How "));
}
} // namespace

TEST_CASE ("a part row's bars and repeats: step with - and +, or type the number, held to 1..64", "[ui][parts]")
{
    Proc proc;
    auto* editor = proc.createEditorAndMakeActive();
    REQUIRE (editor != nullptr);
    auto rows = descendants<PartRow> (*editor);
    REQUIRE (! rows.empty());
    auto* row = rows.front();
    std::vector<juce::Slider*> values;
    for (auto* s : descendants<juce::Slider> (*row)) values.push_back (s);
    REQUIRE (values.size() == 2); // bars, repeats
    auto* bars = values[0];
    const auto& part = *proc.structure_.at (0);
    CHECK ((int) bars->getValue() == part.bars);
    CHECK (bars->getTextFromValue (bars->getValue()) == juce::String (part.bars)); // the bare number

    // Typed: the value box takes a number, JUCE holds it to the range.
    bars->setValue (bars->getValueFromText ("12"), juce::sendNotificationSync);
    CHECK (proc.structure_.at (0)->bars == 12);
    bars->setValue (bars->getValueFromText ("99"), juce::sendNotificationSync);
    CHECK (proc.structure_.at (0)->bars == 64);

    // The - and + buttons step the same value.
    std::vector<juce::TextButton*> steps;
    for (auto* b : descendants<juce::TextButton> (*row))
        if (b->getButtonText() == "+" || b->getButtonText() == juce::String::fromUTF8 ("\xE2\x88\x92"))
            steps.push_back (b);
    REQUIRE (steps.size() == 4); // bars -/+, repeats -/+
    steps[0]->triggerClick();
    pumpUntil ([&] { return proc.structure_.at (0)->bars == 63; });
    CHECK (proc.structure_.at (0)->bars == 63);
    CHECK ((int) bars->getValue() == 63);
    proc.editorBeingDeleted (editor);
    delete editor;
}

TEST_CASE ("the Part panel: every caption is tall enough for its text and touches no control", "[ui][layout]")
{
    Proc proc;
    auto* editor = proc.createEditorAndMakeActive();
    REQUIRE (editor != nullptr);
    auto* tabs = descendants<juce::TabbedComponent> (*editor).front();
    int checked = 0;
    for (int t = 0; t < tabs->getNumTabs(); ++t)
    {
        tabs->setCurrentTabIndex (t); // laid out as shown
        auto* page = tabs->getTabContentComponent (t);
        REQUIRE (page != nullptr);
        for (auto* lab : descendants<juce::Label> (*page))
        {
            if (! lab->isVisible() || lab->getText().isEmpty() || lab->getHeight() == 0) continue;
            if (dynamic_cast<juce::Slider*> (lab->getParentComponent()) != nullptr) continue; // a value box
            if (dynamic_cast<juce::ComboBox*> (lab->getParentComponent()) != nullptr) continue;
            INFO ("tab " << t << ": " << lab->getText().toStdString());
            // Lay the text out the way LookAndFeel_V2::drawLabel draws it, and
            // check the inked glyphs (descenders included) stay inside the caption.
            auto& lf = lab->getLookAndFeel();
            const auto font = lf.getLabelFont (*lab);
            const auto area = lf.getLabelBorderSize (*lab).subtractedFrom (lab->getLocalBounds());
            juce::GlyphArrangement glyphs;
            glyphs.addFittedText (font, lab->getText(), (float) area.getX(), (float) area.getY(),
                                  (float) area.getWidth(), (float) area.getHeight(), lab->getJustificationType(),
                                  juce::jmax (1, (int) ((float) area.getHeight() / font.getHeight())),
                                  lab->getMinimumHorizontalScale());
            const auto ink = glyphs.getBoundingBox (0, -1, true);
            INFO ("ink " << ink.getY() << ".." << ink.getBottom() << " in 0.." << lab->getHeight());
            // A little air below the ink: a descender ("g") never touches the control under it.
            CHECK (ink.getY() >= 0.0f);
            CHECK (ink.getBottom() <= (float) lab->getHeight() - 2.0f);
            // No sibling control starts inside the caption.
            for (auto* sib : lab->getParentComponent()->getChildren())
                if (sib != lab && sib->isVisible() && ! sib->getBounds().isEmpty())
                    CHECK_FALSE (lab->getBounds().intersects (sib->getBounds()));
            ++checked;
        }
    }
    CHECK (checked > 15);
    proc.editorBeingDeleted (editor);
    delete editor;
}

TEST_CASE ("every 0..1 setting reads as a whole number from 0 to 100, and typing one back works", "[ui][readout]")
{
    Proc proc;
    auto* editor = proc.createEditorAndMakeActive();
    REQUIRE (editor != nullptr);
    int checked = 0;
    // The window's own dials, plus every tab's (a tab not shown is not a child of the window).
    auto sliders = descendants<juce::Slider> (*editor);
    auto* tabs = descendants<juce::TabbedComponent> (*editor).front();
    for (int t = 0; t < tabs->getNumTabs(); ++t)
        if (auto* page = tabs->getTabContentComponent (t); page != nullptr && ! page->isShowing())
            for (auto* s : descendants<juce::Slider> (*page)) sliders.push_back (s);
    for (auto* s : sliders)
    {
        if (s->getMaximum() > 2.0) continue; // ms, beats, velocity: already in their own units
        INFO (s->getTooltip().toStdString());
        for (const double v : { s->getMinimum(), s->getMaximum(), 0.42 })
        {
            if (v < s->getMinimum() || v > s->getMaximum()) continue;
            const auto text = s->getTextFromValue (v);
            CHECK_FALSE (text.containsChar ('.'));
            CHECK (text.retainCharacters ("-0123456789").getIntValue() == juce::roundToInt (v * 100.0));
            CHECK (std::abs (s->getValueFromText (text) - v) < 0.006); // typing "42" sets 0.42
        }
        ++checked;
    }
    CHECK (checked > 30); // the global dials and every dock's dials
    proc.editorBeingDeleted (editor);
    delete editor;
}

TEST_CASE ("a short Fill tab never hides a dial: an open group scrolls instead of clipping its rows", "[ui][fill]")
{
    Proc proc;
    auto* editor = proc.createEditorAndMakeActive();
    REQUIRE (editor != nullptr);
    auto* tabs = descendants<juce::TabbedComponent> (*editor).front();
    tabs->setCurrentTabIndex (3); // the Fill tab, shown
    auto* fill = tabs->getTabContentComponent (3);
    REQUIRE (fill != nullptr);
    fill->setSize (std::max (fill->getWidth(), 400), 260); // a small window: less room than "Density & focus" needs
    const auto sliders = descendants<juce::Slider> (*fill);
    REQUIRE (sliders.size() > 10);
    int inOpenGroup = 0;
    auto* open = sliders.front()->findParentComponentOfClass<juce::Viewport>(); // Density & focus
    REQUIRE (open != nullptr);
    CHECK (open->getHeight() > 0); // the first group opens with the tab
    for (auto* s : sliders)
    {
        // Every dial sits whole inside its group, and the group is the content
        // of a scrolling view (so a row past the visible area is reachable).
        auto* group = s->getParentComponent();
        REQUIRE (group != nullptr);
        CHECK (group->getLocalBounds().contains (s->getBounds()));
        auto* view = group->findParentComponentOfClass<juce::Viewport>();
        REQUIRE (view != nullptr);
        CHECK (view->getViewedComponent() == group);
        inOpenGroup += view == open ? 1 : 0;
    }
    CHECK (inOpenGroup == 7); // all seven Density & focus dials, Hat focus, Simplify and Balance S/D included
    // Squeezed below its rows, the open group scrolls.
    CHECK (open->getHeight() < open->getViewedComponent()->getHeight());
    CHECK (open->isVerticalScrollBarShown());
    proc.editorBeingDeleted (editor);
    delete editor;
}

TEST_CASE ("the project's language reaches every widget, the tabs included, and a change reaches them too",
           "[ui][i18n]")
{
    // Opened in French (the language saved with the project), from an English process.
    dp::i18n::applyLanguage ("en");
    {
        Proc proc;
        proc.langCode_ = "fr";
        auto* editor = proc.createEditorAndMakeActive();
        REQUIRE (editor != nullptr);
        checkLanguage (*editor, juce::String::fromUTF8 ("Modifier le kit"),
                       juce::String::fromUTF8 ("Densité globale du fill (100 % = normal, plus = plus de notes)"));
        proc.editorBeingDeleted (editor);
        delete editor;
    }
    // Switched to Spanish while open (the language menu).
    dp::i18n::applyLanguage ("en");
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        proc.langCode_ = "es";
        dp::i18n::applyLanguage ("es");
        ed->rebuildUiText();
        checkLanguage (editor, "Editar kit",
                       juce::String::fromUTF8 ("Densidad global del fill (100 % = normal, más = más notas)"));
        CHECK (ed->padsTitle().startsWith ("Pads"));
    });
    dp::i18n::applyLanguage ("en");
}

TEST_CASE ("theme and language live in Prefs only, and Prefs applies them to the open editor", "[ui][prefs]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        // The header has no theme menu and no language button any more.
        CHECK (comboWithTooltip (editor, TRANS ("The colour theme of the plug-in")) == nullptr);
        for (auto* b : descendants<juce::TextButton> (editor))
            CHECK (b->getButtonText() != juce::String::fromUTF8 ("\xF0\x9F\x8C\x90"));

        // The Prefs window: pick Spanish and Light for this project, OK.
        dp::ui::PrefsPanel panel (proc, [ed] { ed->applyPrefsLook(); });
        auto* language = comboWithTooltip (panel, TRANS ("The language of the plug-in's words"));
        auto* theme = comboWithTooltip (panel, TRANS ("The colour theme of the plug-in"));
        REQUIRE (language != nullptr);
        REQUIRE (theme != nullptr);
        language->setSelectedId (3, juce::sendNotificationSync);
        theme->setText ("Light - Simple", juce::sendNotificationSync);
        for (auto* t : descendants<juce::ToggleButton> (panel))
            if (t->getButtonText() == TRANS ("Only in this project"))
                t->setToggleState (true, juce::sendNotificationSync);
        for (auto* b : descendants<juce::TextButton> (panel))
            if (b->getButtonText() == TRANS ("OK")) b->triggerClick();
        pumpUntil ([&] { return proc.langCode_ == "es"; });

        CHECK (proc.langCode_ == "es");
        CHECK (proc.themeName_ == "Light");
        CHECK (proc.prefsScope() == Proc::PrefsScope::Project);
        bool editKit = false; // the open editor speaks Spanish now
        for (auto* t : descendants<juce::ToggleButton> (editor))
            editKit = editKit || t->getButtonText() == "Editar kit";
        CHECK (editKit);
    });
    dp::i18n::applyLanguage ("en");
}

TEST_CASE ("the header is the logo, the title and Prefs; the build stamp lives in Prefs", "[ui][header]")
{
    // The pictogram ships embedded and decodes (drawn as a mask in the theme's text colour).
    const auto logo =
        juce::ImageCache::getFromMemory (DrumPersonaArt::logo_mark_png, DrumPersonaArt::logo_mark_pngSize);
    REQUIRE (logo.isValid());
    CHECK (logo.hasAlphaChannel());
    // A mask: white where it draws, no background, and the drawing fills the picture (no wide
    // empty margin: the header gives it a fixed height, so a margin only makes it smaller).
    {
        int x0 = logo.getWidth(), y0 = logo.getHeight(), x1 = -1, y1 = -1;
        for (int y = 0; y < logo.getHeight(); ++y)
            for (int x = 0; x < logo.getWidth(); ++x)
            {
                const auto c = logo.getPixelAt (x, y);
                if (c.getAlpha() > 16)
                {
                    x0 = juce::jmin (x0, x);
                    y0 = juce::jmin (y0, y);
                    x1 = juce::jmax (x1, x);
                    y1 = juce::jmax (y1, y);
                    CHECK (c.getRed() >= 250); // white (the theme's text colour is applied when drawing)
                    CHECK (c.getGreen() >= 250);
                    CHECK (c.getBlue() >= 250);
                }
            }
        REQUIRE (x1 >= 0);
        CHECK (logo.getPixelAt (0, 0).getAlpha() == 0); // no background
        CHECK (logo.getPixelAt (logo.getWidth() - 1, logo.getHeight() - 1).getAlpha() == 0);
        CHECK ((x1 - x0 + 1) >= (int) (0.94 * logo.getWidth()));
        CHECK ((y1 - y0 + 1) >= (int) (0.94 * logo.getHeight()));
        const double ratio = (double) logo.getWidth() / (double) logo.getHeight();
        CHECK (ratio > 0.9);
        CHECK (ratio < 1.7);
        // Sharp enough for a Retina header (64 points high, so 128 pixels).
        CHECK (logo.getHeight() >= 160);
    }

    withEditor ([logo] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        CHECK (ed->hasLogo());
        // The header keeps the logo's own proportions at the header's height, whatever they are.
        {
            const auto area = ed->logoBounds();
            CHECK (area.getHeight() == 64);
            CHECK (std::abs ((double) area.getWidth() / area.getHeight() - (double) logo.getWidth() / logo.getHeight())
                   < 0.03);
        }
        // No build stamp and no "Style: … Drummer: …" status line in the window.
        for (auto* b : descendants<juce::TextButton> (editor)) CHECK_FALSE (b->getButtonText().startsWith ("build-"));
        for (auto* l : descendants<juce::Label> (editor))
        {
            INFO (l->getText());
            CHECK_FALSE (l->getText().startsWith (TRANS ("Style") + ": "));
        }
        // Edit kit is an on/off switch (a ToggleButton drawn as a switch).
        bool editKitSwitch = false;
        for (auto* t : descendants<juce::ToggleButton> (editor))
            if (t->getButtonText() == TRANS ("Edit kit")) editKitSwitch = (bool) t->getProperties()["dpSwitch"];
        CHECK (editKitSwitch);

        // Prefs shows the stamp, and a click copies it.
        dp::ui::PrefsPanel panel (proc, [] {});
        juce::TextButton* stamp = nullptr;
        for (auto* b : descendants<juce::TextButton> (panel))
            if (b->getButtonText().startsWith ("build-")) stamp = b;
        REQUIRE (stamp != nullptr);
        juce::SystemClipboard::copyTextToClipboard ({});
        stamp->triggerClick(); // posts a message (juce_Button.cpp): poll, a loaded runner is slow
        for (int waited = 0; waited < 3000 && ! juce::SystemClipboard::getTextFromClipboard().startsWith ("build-");
             waited += 10)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        CHECK (juce::SystemClipboard::getTextFromClipboard().startsWith ("build-"));
    });
}

namespace
{
/**
 * The items of a menu, sub-menus included, by text.
 * @param menu the menu.
 * @return text -> item (a copy of its flags).
 */
std::map<juce::String, juce::PopupMenu::Item> itemsOf (const juce::PopupMenu& menu)
{
    std::map<juce::String, juce::PopupMenu::Item> out;
    for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
        if (! it.getItem().isSeparator) out[it.getItem().text] = it.getItem();
    return out;
}
} // namespace

TEST_CASE ("the Drummer menu: rename, then the custom drummers, which wait while the host plays", "[ui][menus][i18n]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        const juce::String dots = juce::String::fromUTF8 ("\xE2\x80\xA6");
        const juce::StringArray creators{ TRANS ("New custom drummer") + dots, TRANS ("Edit custom drummer") + dots,
                                          TRANS ("New drummer from MIDI") + dots };
        auto items = itemsOf (ed->drummerMenu());
        REQUIRE (items.count (TRANS ("Rename") + dots));
        for (const auto& c : creators)
        {
            INFO (c);
            REQUIRE (items.count (c));
            CHECK (items[c].isEnabled);
        }
        proc.playing_.store (true);
        ed->refreshTransportLock();
        items = itemsOf (ed->drummerMenu());
        CHECK (items[TRANS ("Rename") + dots].isEnabled); // only a name: fine while playing
        for (const auto& c : creators) CHECK_FALSE (items[c].isEnabled);
        proc.playing_.store (false);

        // The old buttons and the custom drummers zone are gone.
        for (auto* b : descendants<juce::TextButton> (editor))
            for (const auto& gone :
                 { TRANS ("New") + dots, TRANS ("Edit") + dots, TRANS ("From MIDI") + dots, TRANS ("Rename") + dots })
                CHECK (b->getButtonText() != gone);
        for (auto* l : descendants<juce::Label> (editor)) CHECK (l->getText() != TRANS ("Custom drummers"));

        dp::i18n::applyLanguage ("fr");
        ed->rebuildUiText();
        CHECK (
            itemsOf (ed->drummerMenu()).count (juce::String::fromUTF8 ("Nouveau batteur personnalis\xC3\xA9") + dots));
    });
    dp::i18n::applyLanguage ("en");
}

TEST_CASE ("the MIDI and reports menu: the map (ticked, live while playing), import, export and analysis",
           "[ui][menus][i18n]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        const auto ids = Proc::bridgeIds();
        REQUIRE (ids.size() > 3);
        auto items = itemsOf (ed->midiMenu());
        for (const auto& id : ids)
        {
            INFO (id);
            const auto label = Proc::bridgeLabel (id);
            REQUIRE (items.count (label));
            CHECK (items[label].isTicked == (id == proc.drums().loadedBridge));
        }
        for (const auto& k : { "Import from MIDI...", "Export .mid...", "Export analysis (JSON)..." })
            CHECK (items.count (TRANS (k)));
        for (const auto& [text, item] : items) CHECK_FALSE (text.containsIgnoreCase ("report"));

        // Picking a map is live, also while the host plays; the button names it.
        proc.playing_.store (true);
        ed->refreshTransportLock();
        items = itemsOf (ed->midiMenu());
        for (const auto& k : { "Import from MIDI...", "Export .mid...", "Export analysis (JSON)..." })
            CHECK_FALSE (items[TRANS (k)].isEnabled);
        const auto other = ids[ids[0] == proc.drums().loadedBridge ? 1 : 0];
        CHECK (items[Proc::bridgeLabel (other)].isEnabled);
        ed->chooseMidiMenuItem (items[Proc::bridgeLabel (other)].itemID);
        CHECK (proc.drums().loadedBridge == other);
        CHECK (ed->midiMenuButtonText().startsWith (Proc::bridgeLabel (other)));
        proc.playing_.store (false);
    });
}

TEST_CASE ("the analysis JSON says where it was made: when, which OS, host, build and memory", "[processor][json]")
{
    Proc proc;
    const auto json = juce::JSON::parse (proc.describeSongJson());
    const auto env = json["environment"];
    REQUIRE (env.isObject());
    // When: an ISO 8601 local time with its UTC offset, this very minute.
    const auto made = juce::Time::fromISO8601 (env["createdAt"].toString());
    CHECK (std::abs ((made - juce::Time::getCurrentTime()).inSeconds()) < 120.0);
    CHECK (env["os"].toString() == juce::SystemStats::getOperatingSystemName());
    CHECK (env["cpu"].toString().isNotEmpty());
    CHECK ((int) env["ramMB"] == juce::SystemStats::getMemorySizeInMegabytes());
    CHECK ((int) env["ramMB"] > 0);
    CHECK (env.hasProperty ("host"));        // "Unknown" in a test runner, the DAW's name in a DAW
    CHECK (env.hasProperty ("hostVersion")); // empty when the host does not say
    CHECK (env["pluginFormat"].toString().isNotEmpty());
    CHECK (env["pluginVersion"].toString() == JucePlugin_VersionString);
    CHECK (env["pluginBuild"].toString().isNotEmpty());
    // Nothing personal: no file path (it would carry the user's name).
    for (const auto& p : env.getDynamicObject()->getProperties())
    {
        INFO (p.name.toString());
        CHECK_FALSE (p.value.toString().contains ("/Users/"));
        CHECK_FALSE (p.value.toString().contains ("\\Users\\"));
    }
}

TEST_CASE ("the analysis JSON names each part's fill triggers and what it inherits", "[processor][json]")
{
    Proc proc;
    REQUIRE (proc.structure_.size() >= 2);
    proc.structure_.at (1)->repetitionFill = 1;
    proc.structure_.at (1)->transitionFill = 2;
    proc.setPartPersonaOverride (1, Proc::personaIds()[0]);
    const auto json = juce::JSON::parse (proc.describeSongJson());
    const auto& parts = *json["partsData"].getArray();
    CHECK (parts[0]["repetitionFill"].toString() == "auto");
    CHECK (parts[1]["repetitionFill"].toString() == "on");
    CHECK (parts[1]["transitionFill"].toString() == "off");
    CHECK ((bool) parts[0]["drummerInherited"]);
    CHECK_FALSE ((bool) parts[1]["drummerInherited"]);
    CHECK ((bool) parts[1]["styleInherited"]);
    CHECK (parts[1].hasProperty ("fillOverride"));

    // The final hit the song ends on is in the file too.
    bool endKick = false;
    for (const auto& e : *json["ending"].getArray()) endKick = endKick || e["piece"].toString() == "Kick";
    CHECK (endKick);

    // No number carries more than 3 decimals (0.7, not 0.699999988079071).
    const auto text = proc.describeSongJson();
    int run = 0, worst = 0;
    bool afterPoint = false;
    for (auto c : text)
    {
        if (c == '.')
        {
            afterPoint = true;
            run = 0;
        }
        else if (afterPoint && juce::CharacterFunctions::isDigit (c))
            worst = juce::jmax (worst, ++run);
        else
            afterPoint = false;
    }
    CHECK (worst <= 3);
}

TEST_CASE ("Part setup's power slider sets the part's power, shows it signed, greys on a locked part",
           "[ui][parts][partpower]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        juce::Slider* power = nullptr;
        for (auto* s : descendants<juce::Slider> (editor))
            if (s->getComponentID() == "part.power") power = s;
        REQUIRE (power != nullptr);
        power->setValue (20.0, juce::sendNotificationSync);
        const auto part = ed->selectedPart();
        CHECK (proc.structure_.at (proc.structure_.groupHead (part))->powerOffset == Catch::Approx (0.2f));
        CHECK (power->getTextFromValue (20.0).startsWith ("+20 "));
        CHECK (power->getTextFromValue (-10.0).startsWith ("-10 "));
        proc.setPartLocked (part, true);
        ed->refreshPartLock();
        CHECK_FALSE (power->isEnabled());
        proc.setPartLocked (part, false);
    });
}

TEST_CASE ("the shipped MIDI-only kits are filed under MIDI only, last, and say so in their label",
           "[ui][pickers][kit]")
{
    const auto groups = Proc::kitGroups();
    REQUIRE_FALSE (groups.empty());
    CHECK (groups.back().first == "MIDI only");
    CHECK (groups.back().second.contains ("vj5e4wp4")); // Standard, the default kit, has no voice

    int total = 0;
    for (const auto& [title, ids] : groups)
    {
        INFO ("kit group " << title);
        CHECK (inLabelOrder (labelsOf (ids, &Proc::kitLabel)));
        total += ids.size();
        for (const auto& id : ids) CHECK (Proc::kitLabel (id).endsWith ("MIDI only") == (title == "MIDI only"));
    }
    CHECK (total == Proc::kitIds().size()); // every kit is in exactly one group
}

TEST_CASE ("the kit picker has a MIDI only sub-menu holding the loaded kit", "[ui][pickers][kit]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        const auto loaded = Proc::kitLabel (proc.drums().loadedKit);
        bool found = false;
        for (auto* box : descendants<juce::ComboBox> (editor))
            for (juce::PopupMenu::MenuItemIterator top (*box->getRootMenu()); top.next();)
                if (top.getItem().text == "MIDI only" && top.getItem().subMenu != nullptr)
                    for (juce::PopupMenu::MenuItemIterator it (*top.getItem().subMenu); it.next();)
                        if (it.getItem().text.upToFirstOccurrenceOf (juce::String::fromUTF8 (" \xE2\x98\x85"), false,
                                                                     false)
                            == loaded)
                            found = true; // the drummer's suggested kit carries a star
        CHECK (found);
    });
}

namespace
{
/**
 * A click, as the host would deliver it. JUCE posts it (Button::triggerClick), and a busy
 * message queue can hold it past a fixed wait: run the loop until the button reports the click
 * (a listener, called beside onClick), then a little longer for what the click itself posts.
 * @param b the button.
 */
void click (juce::Button& b)
{
    struct Heard : juce::Button::Listener
    {
        bool clicked = false;
        void buttonClicked (juce::Button*) override { clicked = true; }
    } heard;
    b.addListener (&heard);
    b.triggerClick();
    for (int i = 0; i < 100 && b.isEnabled() && ! heard.clicked; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    b.removeListener (&heard);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
}

juce::Button* buttonWithId (juce::Component& root, const juce::String& id)
{
    for (auto* b : descendants<juce::Button> (root))
        if (b->getComponentID() == id) return b;
    return nullptr;
}
juce::Slider* sliderWithId (juce::Component& root, const juce::String& id)
{
    for (auto* s : descendants<juce::Slider> (root))
        if (s->getComponentID() == id) return s;
    return nullptr;
}
} // namespace

TEST_CASE ("the mixer takes the place of the pads, with a card for every pad", "[ui][mixer]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        const auto panels = descendants<dp::ui::MixerPanel> (editor);
        REQUIRE (panels.size() == 1);
        CHECK_FALSE (panels[0]->isVisible()); // the pads are what shows first
        CHECK (descendants<dp::ui::PadCard> (editor).size() == (std::size_t) dp::kNumPieces);

        auto* mixer = buttonWithId (editor, "mode.mixer");
        auto* pads = buttonWithId (editor, "mode.pads");
        REQUIRE (mixer != nullptr);
        REQUIRE (pads != nullptr);
        click (*mixer);
        CHECK (panels[0]->isVisible());
        click (*pads);
        CHECK_FALSE (panels[0]->isVisible());
    });
}

TEST_CASE ("a selected choice button reads clearly, in every theme", "[ui][mixer][contrast]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        for (const auto& theme : proc.themeNames())
        {
            INFO ("theme " << theme);
            proc.themeName_ = theme;
            ed->applyPrefsLook();
            click (*buttonWithId (editor, "mode.mixer"));
            auto* on = buttonWithId (editor, "mode.mixer");
            REQUIRE (on->getToggleState());
            const auto back = on->findColour (juce::TextButton::buttonOnColourId);
            const auto text = on->findColour (juce::TextButton::textColourOnId);
            CHECK (dp::theme::contrastRatio (back, text) >= 4.5); // WCAG 1.4.3, normal text
            click (*buttonWithId (editor, "mode.pads"));
        }
    });
}

TEST_CASE ("a mixer card has room for its words and shows its values", "[ui][mixer]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        proc.setKit ("r8557n6v"); // eKit-Persona-1: a sound kit, every common pad has a voice
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        click (*buttonWithId (editor, "mode.mixer"));

        for (const char* id : { "mix.0.int", "mix.0.midi" })
        {
            INFO (id);
            auto* t = buttonWithId (editor, id);
            REQUIRE (t != nullptr);
            const int words =
                juce::roundToInt (juce::GlyphArrangement::getStringWidth (dp::theme::font (12.0f), t->getButtonText()));
            CHECK (t->getWidth() >= words + 40); // the switch (about 30 px) and its word, side by side
            CHECK (t->getHeight() >= 18);
        }
        for (const char* id : { "mix.0.level", "mix.0.pan" })
        {
            INFO (id);
            auto* s = sliderWithId (editor, id);
            REQUIRE (s != nullptr);
            CHECK (s->getTextBoxPosition() != juce::Slider::NoTextBox); // the value is written next to it
            CHECK (s->getHeight() >= 18);
        }
        CHECK (sliderWithId (editor, "mix.0.level")->getTextFromValue (-6.0) == "-6 dB");
        // What the box SHOWS, not only what the formatter would say: it is written once, at setRange.
        for (auto* l : descendants<juce::Label> (*sliderWithId (editor, "mix.0.level"))) CHECK (l->getText() == "0 dB");

        const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
        if (outDir.isNotEmpty())
            if (auto* vp = descendants<juce::Viewport> (editor).front(); vp->getViewedComponent() != nullptr)
            {
                auto* canvas = vp->getViewedComponent();
                const auto full = canvas->createComponentSnapshot (canvas->getLocalBounds(), true, 1.0f);
                juce::File (outDir).createDirectory();
                const auto f = juce::File (outDir).getChildFile ("mixer-tr9.png");
                f.deleteFile();
                juce::FileOutputStream out (f);
                juce::PNGImageFormat png;
                CHECK ((out.openedOk() && png.writeImageToStream (full, out)));
            }
    });
}

TEST_CASE ("a hit lights the light left of the pad's name, in the theme's hit colour", "[ui][mixer][light]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        proc.setKit ("r8557n6v"); // eKit-Persona-1
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        click (*buttonWithId (editor, "mode.mixer"));
        auto cards = descendants<dp::ui::PadCard> (editor);
        REQUIRE (cards.size() == (std::size_t) dp::kNumPieces);
        auto* kick = cards[(std::size_t) dp::Piece::Kick];

        const auto lightAt = [kick] {
            const auto img = kick->createComponentSnapshot (kick->getLocalBounds(), false, 1.0f);
            const auto c = dp::ui::PadCard::lightCentre();
            return img.getPixelAt (c.x, c.y);
        };
        const auto green = dp::theme::toColour (proc.currentTheme().hitLightRgba());
        const auto distance = [] (juce::Colour a, juce::Colour b) {
            return std::abs (a.getRed() - b.getRed()) + std::abs (a.getGreen() - b.getGreen())
                + std::abs (a.getBlue() - b.getBlue());
        };

        const auto idle = lightAt();
        proc.drums().hitMask_.set (dp::Piece::Kick); // what the audio thread does on a hit
        // The editor's 15 Hz timer picks it up within a tick: poll for it, a
        // fixed wait races that tick.
        for (int waited = 0; waited < 1000 && distance (lightAt(), green) > 30; waited += 10)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        const auto lit = lightAt();
        CHECK (distance (lit, green) <= 30);                 // lit: the theme's colour
        CHECK (distance (idle, green) > distance (lit, green) + 60); // at rest: clearly dimmer
        CHECK (dp::ui::PadCard::lightDiameter() == 10);      // 2 px smaller than the 12 px name

        // It fades out by itself, one step per editor timer tick: poll, as a
        // loaded CI runner fires the timer less often than a desktop.
        for (int waited = 0; waited < 3000 && distance (lightAt(), idle) > 30; waited += 100)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        CHECK (distance (lightAt(), idle) <= 30);
    });
}

namespace
{
/**
 * Whether a control is in sight inside the editor: it and every parent up to the editor are visible.
 * (Component::isShowing also wants a desktop window, which a headless test editor does not have.)
 */
bool inSight (const juce::Component& c, const juce::Component& editor)
{
    for (const auto* p = &c; p != nullptr && p != &editor; p = p->getParentComponent())
        if (! p->isVisible()) return false;
    return true;
}

juce::ComboBox* comboWithId (juce::Component& root, const juce::String& id)
{
    for (auto* c : descendants<juce::ComboBox> (root))
        if (c->getComponentID() == id) return c;
    return nullptr;
}
} // namespace

TEST_CASE ("cymbals and hi-hats start lower in the mixer, and a double-click goes back there", "[ui][mixer]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        proc.setKit ("r8557n6v"); // eKit-Persona-1
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        click (*buttonWithId (editor, "mode.mixer"));
        const auto levelOf = [&editor] (dp::Piece p) {
            return sliderWithId (editor, "mix." + juce::String ((int) p) + ".level");
        };
        CHECK (levelOf (dp::Piece::Crash1)->getValue() == Catch::Approx (-7.5));
        CHECK (levelOf (dp::Piece::Ride)->getValue() == Catch::Approx (-7.5));
        CHECK (levelOf (dp::Piece::ClosedHat)->getValue() == Catch::Approx (-3.0));
        CHECK (levelOf (dp::Piece::Kick)->getValue() == Catch::Approx (0.0).margin (1e-6));
        CHECK (levelOf (dp::Piece::Crash1)->getDoubleClickReturnValue() == Catch::Approx (-7.5));
        CHECK (levelOf (dp::Piece::OpenHat)->getDoubleClickReturnValue() == Catch::Approx (-3.0));
        CHECK (levelOf (dp::Piece::Snare)->getDoubleClickReturnValue() == Catch::Approx (0.0).margin (1e-6));
    });
}

TEST_CASE ("a card's Solo and Mute buttons set the pad for listening", "[ui][mixer][solo]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        proc.setKit ("r8557n6v"); // eKit-Persona-1
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        click (*buttonWithId (editor, "mode.mixer"));

        auto* solo = buttonWithId (editor, "mix.0.solo");
        auto* mute = buttonWithId (editor, "mix.0.mute");
        REQUIRE (solo != nullptr);
        REQUIRE (mute != nullptr);
        CHECK (inSight (*solo, editor));
        CHECK (solo->getTooltip().isNotEmpty());
        CHECK (mute->getTooltip().isNotEmpty());
        for (auto* b : { solo, mute }) // their word fits
            CHECK (b->getWidth() >= juce::roundToInt (juce::GlyphArrangement::getStringWidth (dp::theme::font (12.0f),
                                                                                              b->getButtonText()))
                       + 12);

        click (*solo);
        CHECK (proc.padSoloed (dp::Piece::Kick));
        CHECK (solo->getToggleState());
        click (*mute);
        CHECK (proc.padMuted (dp::Piece::Kick));
        click (*solo);
        click (*mute);
        CHECK_FALSE (proc.padSoloed (dp::Piece::Kick));
        CHECK_FALSE (proc.padMuted (dp::Piece::Kick));

        // A pad with no voice in this kit has nothing to solo or mute.
        auto* sticks = buttonWithId (editor, "mix." + juce::String ((int) dp::Piece::Sticks) + ".solo");
        REQUIRE (sticks != nullptr);
        CHECK_FALSE (sticks->isEnabled()); // Sticks: MIDI only in eKit-Persona-1
    });
}

TEST_CASE ("the main output strip writes the processor's main output", "[ui][mixer][master]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        proc.setKit ("r8557n6v"); // eKit-Persona-1
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        click (*buttonWithId (editor, "mode.mixer"));

        for (const char* id : { "master.compressor", "master.size", "master.level", "master.volume" })
        {
            INFO (id);
            auto* s = sliderWithId (editor, id);
            REQUIRE (s != nullptr);
            CHECK (inSight (*s, editor));
            CHECK (s->getTextBoxPosition() != juce::Slider::NoTextBox);
            CHECK (s->getTooltip().isNotEmpty());
        }
        auto* type = comboWithId (editor, "master.type");
        REQUIRE (type != nullptr);
        CHECK (type->getNumItems() == 3);

        sliderWithId (editor, "master.compressor")->setValue (0.5, juce::sendNotificationSync);
        sliderWithId (editor, "master.size")->setValue (0.8, juce::sendNotificationSync);
        sliderWithId (editor, "master.level")->setValue (0.2, juce::sendNotificationSync);
        sliderWithId (editor, "master.volume")->setValue (-3.0, juce::sendNotificationSync);
        type->setSelectedId (3, juce::sendNotificationSync); // Hall
        sliderWithId (editor, "mix.0.send")->setValue (0.6, juce::sendNotificationSync);

        const auto m = proc.master();
        CHECK (m.compressor == Catch::Approx (0.5f));
        CHECK (m.reverbSize == Catch::Approx (0.8f));
        CHECK (m.reverbLevel == Catch::Approx (0.2f));
        CHECK (m.volumeDb == Catch::Approx (-3.0f));
        CHECK (m.reverbType == dp::synth::ReverbType::Hall);
        CHECK (proc.padMix().pads[0].reverbSend == Catch::Approx (0.6f));
        CHECK (sliderWithId (editor, "master.volume")->getTextFromValue (-3.0) == "-3 dB");
    });
}

TEST_CASE ("No effect turns the effect controls off, but leaves them in sight", "[ui][mixer][master]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        proc.setKit ("r8557n6v");
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        click (*buttonWithId (editor, "mode.mixer"));
        auto* noEffect = buttonWithId (editor, "master.noEffect");
        REQUIRE (noEffect != nullptr);
        click (*noEffect);
        CHECK (proc.master().noEffect);

        for (const char* id : { "master.compressor", "master.size", "master.level", "mix.0.send" })
        {
            INFO (id);
            CHECK (inSight (*sliderWithId (editor, id), editor)); // in sight...
            CHECK_FALSE (sliderWithId (editor, id)->isEnabled()); // ...but off
        }
        CHECK_FALSE (comboWithId (editor, "master.type")->isEnabled());
        CHECK (sliderWithId (editor, "master.volume")->isEnabled()); // the volume stays

        click (*noEffect);
        CHECK_FALSE (proc.master().noEffect);
        CHECK (sliderWithId (editor, "master.compressor")->isEnabled());

        const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
        if (outDir.isNotEmpty())
            if (auto* vp = descendants<juce::Viewport> (editor).front(); vp->getViewedComponent() != nullptr)
            {
                auto* canvas = vp->getViewedComponent();
                const auto full = canvas->createComponentSnapshot (canvas->getLocalBounds(), true, 1.0f);
                juce::File (outDir).createDirectory();
                const auto f = juce::File (outDir).getChildFile ("mixer-master.png");
                f.deleteFile();
                juce::FileOutputStream out (f);
                juce::PNGImageFormat png;
                CHECK ((out.openedOk() && png.writeImageToStream (full, out)));
            }
    });
}

TEST_CASE ("on a MIDI-only kit no pad can play the internal sound, and the mixer says so", "[ui][mixer]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        click (*buttonWithId (editor, "mode.mixer"));
        auto* kickInt = buttonWithId (editor, "mix.0.int");
        REQUIRE (kickInt != nullptr);
        CHECK_FALSE (kickInt->isEnabled());
        CHECK (kickInt->getTooltip().isNotEmpty()); // it says why
        CHECK (buttonWithId (editor, "mix.0.midi")->isEnabled());
        auto* banner = dynamic_cast<juce::Label*> (editor.findChildWithID ("mixer.midiOnly"));
        (void) banner; // the banner is looked up by walking: it lives on the canvas
        bool bannerShown = false;
        for (auto* l : descendants<juce::Label> (editor))
            if (l->getComponentID() == "mixer.midiOnly" && l->isVisible()) bannerShown = true;
        CHECK (bannerShown);
    });
}

TEST_CASE ("a card's controls write the pad's mix", "[ui][mixer]")
{
    installSoundKit();
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        proc.setKit ("tstsndk1");
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150); // the editor follows the kit
        click (*buttonWithId (editor, "mode.mixer"));

        CHECK (buttonWithId (editor, "mix.0.int")->isEnabled());                  // the kick has a voice
        CHECK_FALSE (buttonWithId (editor, "mix.2.int")->isEnabled());            // the snare does not
        CHECK (buttonWithId (editor, "mix.2.midi")->isEnabled());

        sliderWithId (editor, "mix.0.level")->setValue (-6.0, juce::sendNotificationSync);
        sliderWithId (editor, "mix.0.pan")->setValue (0.25, juce::sendNotificationSync);
        sliderWithId (editor, "mix.0.tune")->setValue (0.7, juce::sendNotificationSync);
        sliderWithId (editor, "mix.0.decay")->setValue (0.2, juce::sendNotificationSync);
        sliderWithId (editor, "mix.0.tone")->setValue (0.9, juce::sendNotificationSync);
        click (*buttonWithId (editor, "mix.0.midi"));
        const auto kick = proc.padMix().pads[0];
        CHECK (kick.levelDb == Catch::Approx (-6.0f));
        CHECK (kick.pan == Catch::Approx (0.25f));
        CHECK (kick.tune == Catch::Approx (0.7f));
        CHECK (kick.decay == Catch::Approx (0.2f));
        CHECK (kick.tone == Catch::Approx (0.9f));
        CHECK_FALSE (kick.midi);
        CHECK (kick.internal);
        for (const char* id : { "mix.0.tune", "mix.0.decay", "mix.0.tone" })
        {
            INFO (id);
            CHECK (sliderWithId (editor, id)->getTextFromValue (0.5) == "50"); // 50: as the patch sounds
            CHECK (sliderWithId (editor, id)->getDoubleClickReturnValue() == Catch::Approx (0.5));
        }
        CHECK_FALSE (sliderWithId (editor, "mix.2.tune")->isEnabled()); // the snare has no voice here

        // The snare has no voice: its MIDI switch must not undo a choice made for another kit.
        proc.setPadMix (dp::Piece::Snare, { true, true, 0.0f, 0.5f });
        click (*buttonWithId (editor, "mix.2.midi"));
        CHECK (proc.padMix().pads[(std::size_t) dp::Piece::Snare].internal);
        CHECK_FALSE (proc.padMix().pads[(std::size_t) dp::Piece::Snare].midi);
    });
    removeSoundKit();
}

TEST_CASE ("the project keeps whether the pads or the mixer were showing", "[ui][mixer]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        CHECK_FALSE (proc.mixerView_); // a new project opens on the pads
        click (*buttonWithId (editor, "mode.mixer"));
        CHECK (proc.mixerView_);
        juce::MemoryBlock mixerProject;
        proc.getStateInformation (mixerProject);

        Proc other; // the project opened again: the mixer comes back
        other.setStateInformation (mixerProject.getData(), (int) mixerProject.getSize());
        CHECK (other.mixerView_);

        juce::MemoryBlock padsProject; // a project saved on the pads, loaded into the open editor
        click (*buttonWithId (editor, "mode.pads"));
        proc.getStateInformation (padsProject);
        click (*buttonWithId (editor, "mode.mixer"));
        proc.setStateInformation (padsProject.getData(), (int) padsProject.getSize());
        CHECK_FALSE (proc.mixerView_);
        CHECK (buttonWithId (editor, "mode.pads")->getToggleState());
        CHECK_FALSE (buttonWithId (editor, "mode.mixer")->getToggleState());
    });
    {
        Proc proc; // an editor opened on a project saved on the mixer starts on the mixer
        juce::MemoryBlock saved;
        proc.mixerView_ = true;
        proc.getStateInformation (saved);
        Proc reopened;
        reopened.setStateInformation (saved.getData(), (int) saved.getSize());
        std::unique_ptr<juce::AudioProcessorEditor> editor (reopened.createEditor());
        CHECK (buttonWithId (*editor, "mode.mixer")->getToggleState());
    }
}

namespace
{
/** Every slider of the sound editor (its id starts with "param."). */
std::vector<juce::Slider*> paramSliders (juce::Component& panel)
{
    std::vector<juce::Slider*> out;
    for (auto* s : descendants<juce::Slider> (panel))
        if (s->getComponentID().startsWith ("param.")) out.push_back (s);
    return out;
}

/** The card that holds a pad's Sound button. */
dp::ui::PadCard& cardOf (juce::Button& sound)
{
    auto* card = sound.findParentComponentOfClass<dp::ui::PadCard>();
    REQUIRE (card != nullptr);
    return *card;
}

/** Choose "Edit sound..." in a card's Sound menu (the menu itself opens asynchronously). */
void editSound (juce::Button& sound)
{
    auto& card = cardOf (sound);
    card.soundMenu();
    card.pickSoundMenu (dp::ui::PadCard::kEditSound);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
}
} // namespace

TEST_CASE ("a card's Sound menu edits, changes and resets the pad", "[ui][sound]")
{
    dp::plug::userAssetDir ("patches").deleteRecursively();
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        proc.setKit ("r8557n6v"); // eKit-Persona-1
        pumpUntil ([&] { return proc.drums().loadedKit == "r8557n6v"; });
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        click (*buttonWithId (editor, "mode.mixer"));
        const auto snare = "mix." + juce::String ((int) dp::Piece::Snare);
        auto& card = cardOf (*buttonWithId (editor, snare + ".sound"));
        const auto own = proc.padPatch (dp::Piece::Snare)->id;

        // Edit, Change sound, then the two resets apart under a separator.
        const auto menu = card.soundMenu();
        std::vector<juce::String> top;
        bool separatorBeforeResets = false;
        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        {
            const auto& item = it.getItem();
            if (item.isSeparator)
                separatorBeforeResets = top.size() == 2;
            else
                top.push_back (item.text);
        }
        CHECK (top.size() == 4);
        CHECK (separatorBeforeResets);
        CHECK (top[0].endsWith (juce::String::fromUTF8 ("\xE2\x80\xA6"))); // it opens a window

        // Change sound: pick another sound on the snare pad.
        int other = 0;
        for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
            if (it.getItem().itemID >= dp::ui::PadCard::kSoundItem && ! it.getItem().isTicked && other == 0)
                other = it.getItem().itemID;
        REQUIRE (other > 0);
        card.pickSoundMenu (other);
        CHECK (proc.padPatch (dp::Piece::Snare)->id != own);

        // Reset pad settings: the card's controls back, the sound kept.
        auto* rev = sliderWithId (editor, snare + ".send");
        rev->setValue (0.8, juce::sendNotificationSync);
        const auto picked = proc.padPatch (dp::Piece::Snare)->id;
        card.pickSoundMenu (dp::ui::PadCard::kResetSettings);
        CHECK (proc.padMix().pads[(std::size_t) dp::Piece::Snare].reverbSend == Catch::Approx (0.0f));
        CHECK (rev->getValue() == Catch::Approx (0.0)); // the card shows it
        CHECK (proc.padPatch (dp::Piece::Snare)->id == picked);

        // Reset pad settings and sound: the kit's own sound again.
        rev->setValue (0.8, juce::sendNotificationSync);
        card.pickSoundMenu (dp::ui::PadCard::kResetAll);
        CHECK (proc.padPatch (dp::Piece::Snare)->id == own);
        CHECK (rev->getValue() == Catch::Approx (0.0));
    });
}

TEST_CASE ("Edit kit stays live in the mixer and opens the pads in edit; the kit picker offers Import .sf2...",
           "[ui][soundfont]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        click (*buttonWithId (editor, "mode.mixer"));
        auto* edit = buttonWithId (editor, "kit.edit");
        REQUIRE (edit != nullptr);
        CHECK (edit->isEnabled()); // reported: greyed in the mixer, nothing said why
        click (*edit);
        CHECK (buttonWithId (editor, "mode.pads")->getToggleState()); // back on the pads
        CHECK (edit->getToggleState());
        CHECK (buttonWithId (editor, "kit.importSf2")->isVisible()); // the import is there

        // The kit picker ends with the import and the kit library, after a separator.
        juce::ComboBox* kitBox = nullptr;
        for (auto* c : descendants<juce::ComboBox> (editor))
            if (c->getComponentID() == "kit.picker") kitBox = c;
        REQUIRE (kitBox != nullptr);
        juce::StringArray items;
        for (juce::PopupMenu::MenuItemIterator it (*kitBox->getRootMenu()); it.next();)
            if (! it.getItem().isSeparator) items.add (it.getItem().text);
        REQUIRE (items.size() >= 2);
        CHECK (items[items.size() - 2]
               == TRANS ("Install ready-to-go kits from GitHub") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
        CHECK (items[items.size() - 1]
               == TRANS ("Import .sf2 or .sfz from your disk") + juce::String::fromUTF8 ("\xE2\x80\xA6"));
        const auto before = proc.drums().loadedKit;
        int opened = 0;
        ed->openSoundFontChooser = [&opened] {
            ++opened;
        }; // no native dialog in a test
        kitBox->setSelectedId (DrumPersonaEditor::kKitImportItem, juce::sendNotificationSync);
        CHECK (opened == 1);           // the file chooser opens
        CHECK (proc.drums().loadedKit == before); // and the kit stays
        CHECK (kitBox->getSelectedId() != DrumPersonaEditor::kKitImportItem);
        click (*buttonWithId (editor, "kit.importSf2"));
        CHECK (opened == 2); // the toolbar button, the same chooser
    });
}

TEST_CASE ("the kit toolbar imports a SoundFont with a button and loads its first kit", "[ui][soundfont]")
{
    dp::plug::userAssetDir ("soundfonts").deleteRecursively();
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        auto* import = buttonWithId (editor, "kit.importSf2");
        REQUIRE (import != nullptr);
        CHECK (import->getButtonText().endsWith (juce::String::fromUTF8 ("\xE2\x80\xA6"))); // it opens a file chooser
        CHECK (import->getTooltip().isNotEmpty());

        const auto bytes = dp::synth::test::testSoundFont();
        const auto sf2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-ui-kit.sf2");
        REQUIRE (sf2.replaceWithData (bytes.data(), bytes.size()));
        ed->importSoundFontFile (sf2);
        CHECK (proc.loadedKitIsUser());
        CHECK (proc.padPatch (dp::Piece::Kick)->engine == dp::EngineKind::SoundFont);
        const auto made = proc.drums().loadedKit;
        CHECK (proc.deleteUserKit (made));
        sf2.deleteFile();
    });
    dp::plug::userAssetDir ("patches").deleteRecursively();
    dp::plug::userAssetDir ("soundfonts").deleteRecursively();
}

TEST_CASE ("the kit library opens from the kit picker with no network, a box per kit, licences asked first",
           "[ui][kitlib]")
{
    dp::plug::userAssetDir ("catalog").deleteRecursively();
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        struct Counting final : dp::HttpClient
        {
            int calls = 0;
            dp::HttpReply get (const juce::URL&) override
            {
                ++calls;
                return {};
            }
        };
        auto net = std::make_shared<Counting>();
        ed->makeHttpClient = [net] {
            return net;
        };
        juce::ComboBox* kitBox = nullptr;
        for (auto* c : descendants<juce::ComboBox> (editor))
            if (c->getComponentID() == "kit.picker") kitBox = c;
        REQUIRE (kitBox != nullptr);
        kitBox->setSelectedId (DrumPersonaEditor::kKitLibraryItem, juce::sendNotificationSync);
        auto* win = ed->kitLibraryWindow();
        REQUIRE (win != nullptr);
        CHECK (win->isVisible());
        CHECK (net->calls == 0); // opening reads the embedded list only

        auto& panel = win->panel();
        CHECK (win->getName() == TRANS ("Kit Library"));
        CHECK (buttonWithId (panel, "kitlib.details") == nullptr);
        CHECK (buttonWithId (panel, "kitlib.cancel") == nullptr);
        auto* close = buttonWithId (panel, "kitlib.close");
        REQUIRE (close != nullptr);
        for (auto* b : descendants<juce::Button> (panel))
            if (b != close && b->isVisible() && dynamic_cast<juce::ToggleButton*> (b) == nullptr)
                CHECK (b->getRight() <= close->getX()); // Close at the far right
        juce::StringArray titles;
        for (auto* l : descendants<juce::Label> (panel))
            if (l->getFont().isBold()) titles.add (l->getText());
        CHECK (titles.contains (TRANS ("Available drum kits")));
        CHECK (titles.contains (TRANS ("Available percussion"))); // Buskmans Holiday, World Percussion
        auto* box = panel.toggleFor ("nemfgz5n");
        REQUIRE (box != nullptr);
        CHECK (box->getButtonText().contains ("Black Pearl"));
        CHECK (box->getButtonText().contains ("MB"));
        CHECK (box->getButtonText().contains ("14 MB")); // whole megabytes, no decimals (14 176 289 bytes)
        CHECK_FALSE (box->getButtonText().contains ("CC-BY")); // no licence nor author in the list
        CHECK (box->getWantsKeyboardFocus()); // a box the keyboard reaches
        CHECK (box->getDescription().contains (TRANS ("Not installed"))); // the state in words, read with the box
        auto* install = buttonWithId (panel, "kitlib.install");
        REQUIRE (install != nullptr);
        CHECK_FALSE (install->isEnabled()); // nothing checked
        box->setToggleState (true, juce::sendNotificationSync); // what a click does, without waiting on the queue
        CHECK (install->isEnabled());

        std::vector<dp::CatalogKit> asked;
        panel.confirmLicences = [&asked] (const std::vector<dp::CatalogKit>& kits, std::function<void (bool)> answer) {
            asked = kits;
            answer (false); // the user cancels
        };
        install->triggerClick();
        for (int i = 0; i < 200 && asked.empty(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        REQUIRE (asked.size() == 1);
        CHECK (asked[0].licence == "CC-BY-SA-3.0");
        CHECK (net->calls == 0); // no download without the licences accepted
        CHECK_FALSE (panel.library().busy());
        win->closeButtonPressed();
        CHECK_FALSE (win->isVisible());
    });
}

TEST_CASE ("the kit library uninstalls the installed kits checked, and refuses a mix of both", "[ui][kitlib]")
{
    dp::plug::userAssetDir ("catalog").deleteRecursively();
    // An installed catalogue kit: a user kit that names it as its origin.
    dp::KitDef k;
    k.id = "instk001";
    k.displayName = "Installed Pearl";
    k.pieces.push_back (dp::KitPiece (dp::Piece::Kick, 36));
    k.origin = { "nemfgz5n",
                 "Glen MacArthur",
                 "CC-BY-SA-3.0",
                 "https://www.bandshed.net/avldrumkits/",
                 "1ab43270ce4ea5d8794e98b158210a566e431d7e76646ef778ebabafba807609", // the index's Black Pearl
                 "Black Pearl",
                 {} };
    for (const auto& c : DrumPersonaProcessor::knownCatalog().kits) // installed under the index's map
        if (c.id == k.origin.catalogId) k.origin.map = dp::catalogMapText (c);
    const auto file = dp::plug::userAssetDir ("kits").getChildFile ("Installed Pearl.xml");
    file.getParentDirectory().createDirectory();
    REQUIRE (file.replaceWithText (juce::String::fromUTF8 (dp::kitToXml (k).c_str())));
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        struct NoNet final : dp::HttpClient
        {
            dp::HttpReply get (const juce::URL&) override { return {}; }
        };
        ed->makeHttpClient = [] {
            return std::make_shared<NoNet>();
        };
        ed->openKitLibrary();
        auto& panel = ed->kitLibraryWindow()->panel();
        auto* installed = panel.toggleFor ("nemfgz5n");
        auto* other = panel.toggleFor ("3nqmfnn7");
        auto* action = buttonWithId (panel, "kitlib.install");
        REQUIRE (installed != nullptr);
        REQUIRE (other != nullptr);
        CHECK (installed->isEnabled()); // an installed kit's box can be checked, to uninstall it
        CHECK (action->getButtonText() == TRANS ("Install selected"));

        installed->setToggleState (true, juce::sendNotificationSync);
        CHECK (action->isEnabled());
        CHECK (action->getButtonText() == TRANS ("Uninstall selected"));

        other->setToggleState (true, juce::sendNotificationSync); // one to install as well
        bool asked = false;
        panel.confirmUninstall = [&asked] (int, std::function<void (bool)> answer) {
            asked = true;
            answer (true);
        };
        juce::String warned;
        panel.warnMixed = [&warned] (const juce::String& text) {
            warned = text;
        };
        action->triggerClick();
        pumpUntil ([&] { return panel.statusText().contains (TRANS ("one after the other")); });
        CHECK (warned.contains (TRANS ("one after the other"))); // an alert, not only the status line
        CHECK_FALSE (asked); // refused: one after the other
        CHECK (panel.statusText().contains (TRANS ("one after the other")));
        CHECK (dp::plug::userFileForId ("instk001", "kits").existsAsFile());

        other->setToggleState (false, juce::sendNotificationSync);
        action->triggerClick();
        pumpUntil ([&] { return ! dp::plug::userFileForId ("instk001", "kits").existsAsFile(); });
        CHECK (asked);
        CHECK_FALSE (dp::plug::userFileForId ("instk001", "kits").existsAsFile());
        auto* again = panel.toggleFor ("nemfgz5n");
        REQUIRE (again != nullptr);
        CHECK (again->getDescription().contains (TRANS ("Not installed")));
    });
    dp::plug::userAssetDir ("catalog").deleteRecursively();
}

TEST_CASE ("a kit from the catalogue says where it came from in the kit picker's tip", "[ui][kitlib]")
{
    dp::KitDef kit;
    CHECK_FALSE (DrumPersonaEditor::kitTooltip (kit).contains ("CC-BY-SA-3.0"));
    kit.origin = { "nemfgz5n",
                   "Glen MacArthur",
                   "CC-BY-SA-3.0",
                   "https://www.bandshed.net/avldrumkits/",
                   std::string (64, 'a'),
                   "AVL",
                   {} };
    const auto tip = DrumPersonaEditor::kitTooltip (kit);
    CHECK (tip.contains ("Glen MacArthur"));
    CHECK (tip.contains ("CC-BY-SA-3.0"));
    CHECK (tip.contains ("https://www.bandshed.net/avldrumkits/"));
}

TEST_CASE ("the sound window imports a DX7 bank with a button and says what came of it", "[ui][sound][sysex]")
{
    dp::plug::userAssetDir ("patches").deleteRecursively();
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        proc.setKit ("r8557n6v");
        pumpUntil ([&] { return proc.drums().loadedKit == "r8557n6v"; });
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        click (*buttonWithId (editor, "mode.mixer"));
        editSound (*buttonWithId (editor, "mix." + juce::String ((int) dp::Piece::Snare) + ".sound"));
        auto* panel = ed->soundPanel();
        REQUIRE (panel != nullptr);
        auto* import = buttonWithId (*panel, "sound.import");
        REQUIRE (import != nullptr);
        CHECK (import->getButtonText().endsWith (juce::String::fromUTF8 ("\xE2\x80\xA6"))); // it opens a file chooser
        CHECK (import->getTooltip().isNotEmpty());

        const auto bad = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-ui-not.syx");
        REQUIRE (bad.replaceWithText ("not a bank"));
        panel->importFile (bad);
        bool said = false;
        for (auto* l : descendants<juce::Label> (*panel))
            if (l->getText() == TRANS ("This file is not a DX7 sound bank (.syx).")) said = true;
        CHECK (said);
        bad.deleteFile();
    });
}

TEST_CASE ("a card's Sound button opens the pad's sound, every parameter of its engine, and a change is heard",
           "[ui][sound]")
{
    dp::plug::userAssetDir ("patches").deleteRecursively();
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        proc.setKit ("r8557n6v"); // eKit-Persona-1: FM sounds
        pumpUntil ([&] { return proc.drums().loadedKit == "r8557n6v"; });
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150); // the editor follows the kit
        click (*buttonWithId (editor, "mode.mixer"));
        auto* open = buttonWithId (editor, "mix." + juce::String ((int) dp::Piece::Snare) + ".sound");
        REQUIRE (open != nullptr);
        CHECK (open->isEnabled());
        CHECK_FALSE (buttonWithId (editor, "mix." + juce::String ((int) dp::Piece::Sticks) + ".sound")->isEnabled());
        editSound (*open);
        auto* panel = ed->soundPanel();
        REQUIRE (panel != nullptr);
        if (const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
            outDir.isNotEmpty())
            for (auto [w, h, rare] :
                 { std::tuple{ 980, 600, false }, std::tuple{ 980, 720, true }, std::tuple{ 640, 420, false } })
            {
                if (rare) buttonWithId (*panel, "sound.rare")->setToggleState (true, juce::sendNotificationSync);
                panel->setSize (w, h);
                juce::File (outDir).createDirectory();
                juce::PNGImageFormat png;
                juce::FileOutputStream out (
                    juce::File (outDir).getChildFile ("sound-" + juce::String (w) + "x" + juce::String (h) + ".png"));
                out.setPosition (0);
                out.truncate();
                png.writeImageToStream (panel->createComponentSnapshot (panel->getLocalBounds(), true, 1.0f), out);
                if (rare) buttonWithId (*panel, "sound.rare")->setToggleState (false, juce::sendNotificationSync);
            }
        // Every FM parameter and the four sound macros, generated from the table.
        CHECK (paramSliders (*panel).size() == 4 + dp::synth::fmParamTable().size());
        int carriers = 0;
        for (auto* l : descendants<juce::Label> (*panel))
            if (l->getText().contains (TRANS ("carrier"))) ++carriers;
        CHECK (carriers == 2); // eKit-Persona-1 snare is algorithm 1: operators 1 and 3
        CHECK (sliderWithId (*panel, "param.op1_eg_r2")->getDoubleClickReturnValue() == Catch::Approx (99.0));
        CHECK (sliderWithId (*panel, "param.op1_eg_r2")->getTooltip().isNotEmpty());

        // A shipped sound: the first change makes the pad's own copy.
        CHECK_FALSE (buttonWithId (*panel, "sound.delete")->isEnabled());
        sliderWithId (*panel, "param.macro_level")->setValue (0.2, juce::sendNotificationSync);
        const auto copy = proc.padPatch (dp::Piece::Snare);
        REQUIRE (copy.has_value());
        CHECK (copy->id != "ng6htet4");
        CHECK (copy->macros.level == Catch::Approx (0.2f));
        CHECK (Proc::isUserPatch (juce::String (copy->id)));
        pumpUntil ([&] { return buttonWithId (*panel, "sound.delete")->isEnabled(); });
        CHECK (buttonWithId (*panel, "sound.delete")->isEnabled());
        sliderWithId (*panel, "param.op2_output_level")->setValue (40.0, juce::sendNotificationSync);
        CHECK (proc.padPatch (dp::Piece::Snare)->id == copy->id); // the same copy from then on

        // Listen plays the pad without the host.
        proc.drums().auditionMask_.clear();
        CHECK (buttonWithId (*panel, "sound.listen")->isEnabled());
        buttonWithId (*panel, "sound.listen")->triggerClick();
        pumpUntil ([&] { return proc.drums().auditionMask_.test (dp::Piece::Snare); });
        CHECK (proc.drums().auditionMask_.test (dp::Piece::Snare));
    });
    dp::plug::userAssetDir ("patches").deleteRecursively();
}

TEST_CASE ("the sound window has the pad's Solo and Mute, and picks a sound by kind", "[ui][sound]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        proc.setKit ("r8557n6v"); // eKit-Persona-1
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        click (*buttonWithId (editor, "mode.mixer"));
        const auto snare = "mix." + juce::String ((int) dp::Piece::Snare);
        editSound (*buttonWithId (editor, snare + ".sound"));
        auto* panel = ed->soundPanel();
        REQUIRE (panel != nullptr);

        // Solo and Mute: the window and the card are one switch (listening only).
        auto* solo = buttonWithId (*panel, "sound.solo");
        auto* mute = buttonWithId (*panel, "sound.mute");
        REQUIRE (solo != nullptr);
        REQUIRE (mute != nullptr);
        solo->triggerClick();
        pumpUntil ([&] { return proc.padSoloed (dp::Piece::Snare); });
        CHECK (proc.padSoloed (dp::Piece::Snare));
        CHECK (buttonWithId (editor, snare + ".solo")->getToggleState()); // the card follows
        click (*buttonWithId (editor, snare + ".mute"));                  // and the window follows the card
        pumpUntil ([&] { return mute->getToggleState(); });
        CHECK (mute->getToggleState());
        mute->triggerClick();
        pumpUntil ([&] { return ! proc.padMuted (dp::Piece::Snare); });
        CHECK_FALSE (proc.padMuted (dp::Piece::Snare));

        // The sound picker: one sub-menu per kind, every snare together.
        juce::ComboBox* picker = nullptr;
        for (auto* c : descendants<juce::ComboBox> (*panel))
            if (c->getComponentID() == "sound.patch") picker = c;
        REQUIRE (picker != nullptr);
        CHECK (picker->getText() == "eKit-P1 snare");
        std::map<juce::String, juce::StringArray> byKind;
        for (juce::PopupMenu::MenuItemIterator kinds (*picker->getRootMenu()); kinds.next();)
            if (auto* sub = kinds.getItem().subMenu.get())
                for (juce::PopupMenu::MenuItemIterator it (*sub); it.next();)
                    byKind[kinds.getItem().text].add (it.getItem().text);
        CHECK (byKind[TRANS ("Snares")].contains ("eKit-P1 snare"));
        CHECK (byKind[TRANS ("Snares")].contains ("eKit-P2 snare"));
        CHECK (byKind[TRANS ("Kicks")].contains ("eKit-P1 kick"));
        CHECK_FALSE (byKind[TRANS ("Kicks")].contains ("eKit-P1 snare"));
    });
}

TEST_CASE ("Listen repeats the pad at the chosen interval until Stop or the window closes", "[ui][sound]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        proc.setKit ("r8557n6v"); // eKit-Persona-1
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        click (*buttonWithId (editor, "mode.mixer"));
        editSound (*buttonWithId (editor, "mix." + juce::String ((int) dp::Piece::Snare) + ".sound"));
        auto* panel = ed->soundPanel();
        REQUIRE (panel != nullptr);
        juce::ComboBox* repeat = nullptr;
        for (auto* c : descendants<juce::ComboBox> (*panel))
            if (c->getComponentID() == "sound.repeat") repeat = c;
        REQUIRE (repeat != nullptr);
        CHECK (repeat->getNumItems() == 4); // No repeat, then every 1 to 3 s
        CHECK (repeat->getSelectedId() == 1);

        auto* listen = buttonWithId (*panel, "sound.listen");
        auto hits = [&] (int ms) { // count the auditions within ms
            // By the wall clock: on a loaded runner a 10 ms dispatch can take far longer, and counting
            // the loops would listen for several seconds instead of `ms` (5 hits where 3 are due).
            int n = 0;
            const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
            while (juce::Time::getMillisecondCounterHiRes() < end)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
                if (proc.drums().auditionMask_.exchangeClear().test (dp::Piece::Snare)) ++n;
            }
            return n;
        };

        // No repeat: one hit.
        listen->triggerClick();
        CHECK (hits (1300) == 1);
        CHECK_FALSE (panel->isRepeating());

        // Every 1 s: again and again, until Stop.
        repeat->setSelectedId (2, juce::sendNotificationSync);
        listen->triggerClick();
        CHECK (hits (2300) == 3); // at once, then at 1 s and 2 s
        CHECK (panel->isRepeating());
        CHECK (listen->getButtonText().contains (TRANS ("Stop")));
        listen->triggerClick();
        pumpUntil ([&] { return ! panel->isRepeating(); });
        CHECK (hits (1300) == 0);

        // Closing the window stops it too.
        listen->triggerClick();
        pumpUntil ([&] { return panel->isRepeating(); });
        if (auto* w = panel->findParentComponentOfClass<juce::DocumentWindow>()) w->closeButtonPressed();
        CHECK_FALSE (panel->isRepeating());
    });
}


TEST_CASE ("the dials catch the mouse on the dial only, and leave the wheel to the page", "[ui][dials]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        editor.setSize (1600, 900); // a wide window: the column is far wider than the dial
        int dials = 0;
        for (auto* s : descendants<juce::Slider> (editor))
        {
            if (s->getSliderStyle() != juce::Slider::RotaryHorizontalVerticalDrag) continue;
            ++dials;
            INFO (s->getTooltip());
            CHECK (dynamic_cast<ValueSlider*> (s) != nullptr); // the wheel scrolls the window (ValueSlider)
            // The bounds hold the drawn circle (LookAndFeel_V4: the area over the text box) and the value box.
            const int knobHeight = s->getHeight() - s->getTextBoxHeight();
            CHECK (s->getWidth() <= juce::jmax (s->getTextBoxWidth(), knobHeight) + 1);
        }
        CHECK (dials == 10); // the drums' five, the percussion's five
    });
}

TEST_CASE ("every value control leaves the wheel to the page; Cmd/Ctrl + wheel sets it", "[ui][wheel]")
{
    // The editor's whole tree, the mixer cards and the hidden docks included: none is a plain
    // juce::Slider, whose wheel would change a value while the user scrolls a list.
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        const auto sliders = descendants<juce::Slider> (editor);
        CHECK (sliders.size() > 20);
        for (auto* s : sliders)
        {
            INFO (s->getName() << " " << s->getTooltip());
            CHECK (dynamic_cast<ValueSlider*> (s) != nullptr);
        }
    });

    // The gesture itself, on a slider inside a parent that counts the wheel it receives.
    struct Page : juce::Component
    {
        int wheels = 0;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override { ++wheels; }
    } page;
    ValueSlider s (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox);
    s.setRange (0.0, 1.0, 0.01);
    s.setValue (0.5);
    page.addAndMakeVisible (s);
    juce::MouseWheelDetails up{};
    up.deltaY = 0.5f;
    std::int64_t t = 1000;
    const auto wheel = [&] (juce::ModifierKeys mods) {
        t += 100; // a new event time each turn (Slider skips a repeated one)
        const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), {}, mods, 0.0f, 0.0f, 0.0f, 0.0f,
                                  0.0f, &s, &s, juce::Time (t), {}, juce::Time (t), 0, false);
        s.mouseWheelMove (e, up);
    };
    wheel ({});
    CHECK (s.getValue() == Catch::Approx (0.5)); // the bare wheel leaves the value...
    CHECK (page.wheels == 1); // ...to the page, which scrolls
    wheel (juce::ModifierKeys (juce::ModifierKeys::commandModifier));
    CHECK (s.getValue() > 0.5); // Cmd (Ctrl on Windows) + wheel sets it
    CHECK (page.wheels == 1);
    s.setTooltip ("Level");
    CHECK (s.getTooltip() == "Level\n" + ValueSlider::wheelHint()); // and the tip says so
}

TEST_CASE ("the mixer resets every pad at once, after asking", "[ui][mixer]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        auto* reset = buttonWithId (editor, "mixer.resetAll");
        REQUIRE (reset != nullptr);
        CHECK_FALSE (reset->isVisible()); // the pads view
        click (*buttonWithId (editor, "mode.mixer"));
        CHECK (reset->isVisible());

        proc.setPadMix (dp::Piece::Kick, { true, true, -6.0f, 0.2f, 0.5f, 0.5f, 0.5f, 0.5f });
        bool askedSounds = true;
        ed->confirmResetAllPads = [&] (bool sounds, std::function<void (bool)> answer) {
            askedSounds = sounds;
            answer (false); // Cancel: nothing changes
        };
        ed->resetAllPadsPicked (DrumPersonaEditor::kResetAllSettings);
        CHECK_FALSE (askedSounds);
        CHECK (proc.padMix().pads[(std::size_t) dp::Piece::Kick].levelDb == Catch::Approx (-6.0f));
        ed->confirmResetAllPads = [] (bool, std::function<void (bool)> answer) {
            answer (true);
        };
        ed->resetAllPadsPicked (DrumPersonaEditor::kResetAllSettings);
        CHECK (proc.padMix().pads[(std::size_t) dp::Piece::Kick].levelDb
               == Catch::Approx (dp::synth::defaultPadMix (dp::Piece::Kick).levelDb));
    });
}

TEST_CASE ("a ? button right of Prefs opens About: who, licences, technologies, the manual and the kits", "[ui][about]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        auto* about = buttonWithId (editor, "about.open");
        REQUIRE (about != nullptr);
        CHECK (about->getButtonText() == "?");
        CHECK (about->getTitle().isNotEmpty()); // a screen reader says more than "?"
        juce::Button* prefs = nullptr;
        for (auto* b : descendants<juce::Button> (editor))
            if (b->getButtonText() == TRANS ("Prefs...")) prefs = b;
        REQUIRE (prefs != nullptr);
        CHECK (about->getX() > prefs->getRight());

        dp::ui::AboutPanel panel;
        CHECK (panel.text().startsWith (
            TRANS ("Developed by %1 and AI agents.").upToFirstOccurrenceOf ("%1", false, false)));
        CHECK (panel.text().contains ("Patrick Gaumond"));
        CHECK (panel.stampLine().startsWith ("build")); // under the name, not in the text box
        CHECK (panel.text().contains ("AGPLv3"));
        CHECK (panel.text().contains ("JUCE"));
        auto* manual = dynamic_cast<juce::HyperlinkButton*> (buttonWithId (panel, "about.manual"));
        auto* kits = dynamic_cast<juce::HyperlinkButton*> (buttonWithId (panel, "about.kits"));
        REQUIRE (manual != nullptr);
        REQUIRE (kits != nullptr);
        CHECK (manual->getURL().toString (false) == "https://github.com/gaumondp/drumpersona/blob/HEAD/docs/MANUAL.md");
        CHECK (kits->getURL().toString (false) == "https://github.com/gaumondp/drumpersona-kits");
    });
}

TEST_CASE ("the kit picker shows one sub-menu per sample file under Drum samples", "[ui][pickers][soundfont]")
{
    const juce::String sep (dp::kKitSubGroupSeparator);
    juce::ComboBox box;
    juce::StringArray ids;
    dp::ui::fillGroupedPicker (
        box, ids,
        { { juce::String (dp::kDrumSamplesKitGroup) + sep + "MuseScore General 0.2", { "m1", "m2" } },
          { juce::String (dp::kDrumSamplesKitGroup) + sep + "GeneralUser GS 2.0.3", { "g1" } },
          { "FM", { "r1" } } },
        "g1", [] (const juce::String& id) { return "Kit " + id; });
    juce::StringArray top;
    const juce::PopupMenu* soundFonts = nullptr;
    for (juce::PopupMenu::MenuItemIterator it (*box.getRootMenu()); it.next();)
    {
        top.add (it.getItem().text);
        if (it.getItem().text == TRANS (dp::kDrumSamplesKitGroup)) soundFonts = it.getItem().subMenu.get();
    }
    CHECK (top == juce::StringArray{ TRANS (dp::kDrumSamplesKitGroup), "FM" }); // one Drum samples entry, not two
    REQUIRE (soundFonts != nullptr);
    juce::StringArray files;
    for (juce::PopupMenu::MenuItemIterator it (*soundFonts); it.next();) files.add (it.getItem().text);
    CHECK (files == juce::StringArray{ "MuseScore General 0.2", "GeneralUser GS 2.0.3" });
    CHECK (box.getText() == "Kit g1"); // the loaded kit is found deep in the menu
    CHECK (ids == juce::StringArray{ "m1", "m2", "g1", "r1" });
}

TEST_CASE ("the kit picker opens on the kits that suit the drummer; one not installed opens the Kit Library, "
           "checked",
           "[ui][pickers][kit][suggest]")
{
    dp::plug::userAssetDir ("catalog").deleteRecursively();
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        struct NoNet final : dp::HttpClient
        {
            dp::HttpReply get (const juce::URL&) override { return {}; }
        };
        ed->makeHttpClient = [] {
            return std::make_shared<NoNet>();
        };
        proc.setPersona ("52q5qyq1"); // Nour, the darbuka
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200); // the editor's timer rebuilds the picker
        juce::ComboBox* kitBox = nullptr;
        for (auto* c : descendants<juce::ComboBox> (editor))
            if (c->getComponentID() == "kit.picker") kitBox = c;
        REQUIRE (kitBox != nullptr);
        juce::PopupMenu::MenuItemIterator top (*kitBox->getRootMenu());
        REQUIRE (top.next());
        CHECK (top.getItem().text == TRANS ("Suggested kits")); // first of all
        REQUIRE (top.getItem().subMenu != nullptr);
        juce::StringArray items;
        int worldItem = 0;
        for (juce::PopupMenu::MenuItemIterator it (*top.getItem().subMenu); it.next();)
        {
            items.add (it.getItem().text);
            if (it.getItem().text.startsWith ("World Percussion")) worldItem = it.getItem().itemID;
        }
        INFO (items.joinIntoString (" | "));
        REQUIRE (worldItem != 0);
        CHECK (items[0].startsWith ("World Percussion"));
        CHECK (items[0].contains (TRANS ("not installed")));

        // Chosen: the kit stays, and the Kit Library opens with World Percussion checked, ready to install.
        const auto kit = proc.drums().loadedKit;
        kitBox->setSelectedId (worldItem, juce::sendNotificationSync);
        CHECK (proc.drums().loadedKit == kit);
        REQUIRE (ed->kitLibraryWindow() != nullptr);
        CHECK (ed->kitLibraryWindow()->isVisible());
        auto* box = ed->kitLibraryWindow()->panel().toggleFor ("1vw3x27z");
        REQUIRE (box != nullptr);
        CHECK (box->getToggleState());
        ed->kitLibraryWindow()->closeButtonPressed();

        // The drummer's tooltip names them, those to install said so.
        juce::String tip;
        for (auto* b : descendants<juce::ComboBox> (editor))
            if (b->getTooltip().startsWith (
                    TRANS ("The global drummer: how every part is played unless it overrides it")))
                tip = b->getTooltip();
        CHECK (tip.contains (dp::plug::fillIn (TRANS ("%1 (not installed)"), { "World Percussion" })));
    });
}

TEST_CASE ("the kit picker's top level: samples, percussion samples, FM, MIDI only, then the two ways to get more",
           "[ui][pickers][kit]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        juce::ComboBox* kitBox = nullptr;
        for (auto* c : descendants<juce::ComboBox> (editor))
            if (c->getComponentID() == "kit.picker") kitBox = c;
        REQUIRE (kitBox != nullptr);
        juce::StringArray top;
        for (juce::PopupMenu::MenuItemIterator it (*kitBox->getRootMenu()); it.next();)
            top.add (it.getItem().isSeparator ? juce::String ("--") : it.getItem().text);
        // Whatever kits this computer has installed, the groups that are there come in this order.
        const juce::StringArray order{
            TRANS (dp::kDrumSamplesKitGroup),
            TRANS (dp::kPercussionSamplesKitGroup),
            "FM",
            TRANS (dp::kUserKitGroup),
            TRANS (dp::kMidiOnlyKitGroup),
            "--",
            TRANS ("Install ready-to-go kits from GitHub") + juce::String::fromUTF8 ("\xE2\x80\xA6"),
            TRANS ("Import .sf2 or .sfz from your disk") + juce::String::fromUTF8 ("\xE2\x80\xA6")
        };
        int last = -1;
        // First, the kits that suit the drummer loaded, when some do.
        const auto forDrummer = TRANS ("Suggested kits");
        if (top[0] == forDrummer) top.remove (0);
        for (const auto& t : top)
        {
            const int at = order.indexOf (t);
            INFO (top.joinIntoString (" | "));
            REQUIRE (at >= 0); // no other entry at the top: no group named after a file format
            CHECK (at > last);
            last = at;
        }
        CHECK (top.contains ("FM"));
        CHECK (top.contains (TRANS (dp::kMidiOnlyKitGroup)));
    });
}

TEST_CASE ("a picker's sub-menu that holds the selected entry is titled in bold, at any depth", "[editor][picker]")
{
    juce::ComboBox box;
    juce::StringArray ids;
    const std::vector<std::pair<juce::String, juce::StringArray>> groups{
        { "Rock", { "r1", "r2" } },
        { "Post-Punk", { "p1" } },
        { juce::String ("SoundFont (.sf2)") + dp::kKitSubGroupSeparator + "File A", { "s1" } },
    };
    const auto label = [] (const juce::String& id) {
        return id;
    };
    dp::theme::DpLookAndFeel laf{ dp::ThemeDef{} };
    const auto boldOf = [&] (const juce::String& title) {
        for (juce::PopupMenu::MenuItemIterator it (*box.getRootMenu(), true); it.next();)
            if (it.getItem().text == title) return laf.popupMenuFontFor (it.getItem()).isBold();
        FAIL ("no item " << title);
        return false;
    };
    // The picker ticks the selected entry as JUCE's ComboBox::showPopup does (it skips sub-menu items).
    const auto tickSelected = [&] {
        for (juce::PopupMenu::MenuItemIterator it (*box.getRootMenu(), true); it.next();)
            if (it.getItem().itemID != 0) it.getItem().isTicked = it.getItem().itemID == box.getSelectedId();
    };

    dp::ui::fillGroupedPicker (box, ids, groups, "p1", label);
    tickSelected();
    CHECK (boldOf ("Post-Punk"));
    CHECK_FALSE (boldOf ("Rock"));
    CHECK_FALSE (boldOf ("p1")); // an entry is never bold: only the folder that holds it

    dp::ui::fillGroupedPicker (box, ids, groups, "s1", label);
    tickSelected();
    CHECK (boldOf ("SoundFont (.sf2)")); // the parent folder, and the file inside it
    CHECK_FALSE (boldOf ("Post-Punk"));
}

TEST_CASE ("Show percussion adds the percussion slots' pads after the drum pads, and the project keeps it",
           "[ui][mixer][slots]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        const auto shownCards = [&editor] {
            int n = 0;
            for (auto* c : descendants<dp::ui::PadCard> (editor))
                if (c->isVisible()) ++n;
            return n;
        };
        auto* toggle = buttonWithId (editor, "pads.showPercussion");
        REQUIRE (toggle != nullptr);
        CHECK_FALSE (proc.showPercussion_); // a new project shows the drum pads only
        CHECK_FALSE (toggle->getToggleState());
        click (*buttonWithId (editor, "mode.mixer"));
        CHECK (shownCards() == dp::kNumDrumPieces);

        click (*toggle);
        CHECK (proc.showPercussion_);
        CHECK (shownCards() == dp::kNumPieces); // added, the drum pads still there
        for (auto* c : descendants<dp::ui::PadCard> (editor)) CHECK (c->isVisible());

        juce::MemoryBlock withPerc;
        proc.getStateInformation (withPerc);
        Proc other;
        other.setStateInformation (withPerc.getData(), (int) withPerc.getSize());
        CHECK (other.showPercussion_);

        click (*toggle);
        CHECK_FALSE (proc.showPercussion_);
        CHECK (shownCards() == dp::kNumDrumPieces);
        proc.setStateInformation (withPerc.getData(), (int) withPerc.getSize()); // a project load follows it
        CHECK (toggle->getToggleState());
        CHECK (shownCards() == dp::kNumPieces);
    });
}

TEST_CASE ("the kit picker stars the kit the drummer suggests, and follows a drummer change", "[ui][pickers][kit]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        juce::ComboBox* kits = nullptr;
        for (auto* c : descendants<juce::ComboBox> (editor))
            if (c->getComponentID() == "kit.picker") kits = c;
        REQUIRE (kits != nullptr);
        const juce::String star = juce::String::fromUTF8 (" \xE2\x98\x85");
        const auto starred = [&] {
            juce::StringArray out;
            for (juce::PopupMenu::MenuItemIterator it (*kits->getRootMenu(), true); it.next();)
                if (it.getItem().itemID > 0 && it.getItem().text.endsWith (star)) out.add (it.getItem().text);
            return out;
        };
        proc.setPersona ("z7zwq9fg"); // Bia: the Percussion kit
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        REQUIRE (starred().size() == 1);
        CHECK (starred()[0] == Proc::kitLabel ("zfq1qh92") + star);

        proc.setPersona ("52q5qyq1"); // Nour suggests the same kit
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        CHECK (starred().size() == 1);

        // A drummer that suggests another kit moves the star.
        juce::String other;
        for (const auto& id : Proc::personaIds())
            if (const auto kit = Proc::suggestedKitOf (id); kit.isNotEmpty() && kit != "zfq1qh92") other = id;
        REQUIRE (other.isNotEmpty());
        proc.setPersona (other);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        REQUIRE (starred().size() == 1);
        CHECK (starred()[0] == Proc::kitLabel (Proc::suggestedKitOf (other)) + star);
    });
}

TEST_CASE ("the three sections fold to their title bar, the next ones move up, and the project keeps it",
           "[ui][sections]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        editor.setSize (1100, 900);
        auto* global = buttonWithId (editor, "section.global");
        auto* parts = buttonWithId (editor, "section.parts");
        auto* pads = buttonWithId (editor, "section.pads");
        REQUIRE (global != nullptr);
        REQUIRE (parts != nullptr);
        REQUIRE (pads != nullptr);
        // A new plug-in has everything open, and each chevron says what it does.
        for (auto* b : { global, parts, pads })
        {
            CHECK (b->getToggleState());
            CHECK (b->getTitle().startsWith (TRANS ("Collapse")));
            CHECK (b->getWantsKeyboardFocus());
        }
        const auto rows = descendants<PartRow> (editor);
        REQUIRE_FALSE (rows.empty());
        juce::Slider* style = nullptr; // a Global control: the first dial (Power)
        for (auto* s : descendants<juce::Slider> (editor))
            if (style == nullptr && s->getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag) style = s;
        REQUIRE (style != nullptr);
        auto* mixer = buttonWithId (editor, "mode.mixer");
        REQUIRE (mixer != nullptr);
        const auto yOf = [&editor] (juce::Component* c) {
            return editor.getLocalPoint (c, juce::Point<int>()).y;
        };
        const int mixerOpenY = yOf (mixer), partsOpenY = yOf (parts);

        click (*parts);
        CHECK_FALSE (parts->getToggleState());
        CHECK (parts->getTitle().startsWith (TRANS ("Expand")));
        for (auto* r : rows) CHECK_FALSE (r->isVisible());
        CHECK (yOf (mixer) < mixerOpenY - 200); // the pads came up under the Parts title bar

        click (*global);
        CHECK_FALSE (style->isVisible());
        CHECK (yOf (parts) < partsOpenY - 150);

        click (*pads);
        CHECK_FALSE (mixer->isVisible());
        CHECK (pads->isVisible()); // the title bar and its chevron stay

        // The DAW project keeps the folds; a new plug-in opens everything.
        juce::MemoryBlock saved;
        proc.getStateInformation (saved);
        Proc other;
        CHECK (other.sectionsOpen_ == std::array<bool, 3>{ true, true, true });
        other.setStateInformation (saved.getData(), (int) saved.getSize());
        CHECK (other.sectionsOpen_ == std::array<bool, 3>{ false, false, false });

        click (*global);
        click (*parts);
        click (*pads);
        CHECK (style->isVisible());
        CHECK (mixer->isVisible());
        for (auto* r : rows) CHECK (r->isVisible());
        CHECK (yOf (mixer) == mixerOpenY);
    });
}

TEST_CASE ("each section is a card of its theme's colour, Parts set apart, its text readable",
           "[ui][sections][contrast]")
{
    for (const auto& theme : { dp::ThemeDef::defaultDark(), dp::ThemeDef::lightTheme(), dp::ThemeDef::graphite(),
                               dp::ThemeDef::aluminum(), dp::ThemeDef::cyberAnalog() })
    {
        INFO (theme.name);
        const auto text = dp::theme::toColour (theme.textRgba());
        const auto global = dp::theme::toColour (theme.globalBgRgba());
        const auto parts = dp::theme::toColour (theme.partsBgRgba());
        const auto pads = dp::theme::toColour (theme.padsBgRgba());
        CHECK (parts != global);
        CHECK (global != dp::theme::toColour (theme.windowBgRgba())); // a card, on the window
        for (const auto c : { global, parts, pads }) CHECK (dp::theme::contrastRatio (text, c) >= 4.5);
    }
}

TEST_CASE ("a dialog draws in the theme, not in JUCE's default look", "[ui][contrast][dialog]")
{
    // A dialog is a window of its own (not a child of the editor): found in Light, the
    // Preferences had white words and dark menus on a light background.
    Proc proc;
    const auto light = dp::ThemeDef::lightTheme();
    auto prefs = std::make_unique<dp::ui::PrefsPanel> (proc, [] {});
    auto* panel = prefs.get();
    dp::theme::ThemedDialogContent dialog (std::move (prefs), light);
    CHECK (dialog.getWidth() == panel->getWidth());
    const auto combos = descendants<juce::ComboBox> (*panel);
    REQUIRE_FALSE (combos.empty());
    CHECK (combos.front()->findColour (juce::ComboBox::backgroundColourId)
           == dp::theme::toColour (light.panelBgRgba()));
    for (auto* l : descendants<juce::Label> (*panel))
    {
        INFO (l->getText());
        CHECK (l->findColour (juce::Label::textColourId).withAlpha (1.0f) == dp::theme::toColour (light.textRgba()));
    }
}

TEST_CASE ("a text box and an alert window draw in the theme, not in JUCE's default blue-grey", "[ui][themes]")
{
    // Found by hand: the About text and the "project not found" notice kept JUCE's own dark colours.
    // An alert is a window of its own: it takes the look-and-feel of the component it is about.
    const auto light = dp::ThemeDef::lightTheme();
    const auto panel = dp::theme::toColour (light.panelBgRgba());
    const auto text = dp::theme::toColour (light.textRgba());
    dp::theme::DpLookAndFeel lnf (light);
    juce::Component host;
    host.setLookAndFeel (&lnf);

    juce::TextEditor box;
    host.addAndMakeVisible (box);
    CHECK (box.findColour (juce::TextEditor::backgroundColourId) == panel);
    CHECK (box.findColour (juce::TextEditor::textColourId).withAlpha (1.0f) == text);

    const auto options = juce::MessageBoxOptions()
                             .withIconType (juce::MessageBoxIconType::InfoIcon)
                             .withTitle ("t")
                             .withMessage ("m")
                             .withButton ("OK")
                             .withAssociatedComponent (&host);
    std::unique_ptr<juce::AlertWindow> alert (dp::theme::makeAlert (options));
    CHECK (alert->getNumButtons() == 1);
    CHECK (alert->findColour (juce::AlertWindow::backgroundColourId) == panel);
    CHECK (alert->findColour (juce::AlertWindow::textColourId).withAlpha (1.0f) == text);
    // What is drawn, not only what is configured: the window's corner area is the theme's panel.
    REQUIRE (alert->getWidth() > 40);
    const auto snap = alert->createComponentSnapshot (alert->getLocalBounds());
    CHECK (snap.getPixelAt (snap.getWidth() - 12, 12) == panel);
    CHECK (lnf.alertIconColour (juce::MessageBoxIconType::InfoIcon)
           == dp::theme::toColour (light.accentRgba()).withAlpha (0.4f));

    // About nothing in particular (no associated component): the default theme, not a crash.
    std::unique_ptr<juce::AlertWindow> plain (
        dp::theme::makeAlert (juce::MessageBoxOptions().withTitle ("t").withButton ("OK")));
    CHECK (plain != nullptr);
    host.setLookAndFeel (nullptr);
}

TEST_CASE (
    "in a Metal theme the header (logo and title) sits on brushed metal of the cards' tint; a flat theme stays flat",
    "[ui][themes][metal]")
{
    for (const char* themeName : { "Aluminum", "Graphite", "Cyber Analog", "Dark" })
    {
        INFO (themeName);
        Proc proc;
        proc.themeName_ = themeName;
        auto* editor = proc.createEditorAndMakeActive();
        REQUIRE (editor != nullptr);
        editor->setSize (1100, 700);
        auto* ed = dynamic_cast<DrumPersonaEditor*> (editor);
        REQUIRE (ed != nullptr);
        const auto theme = proc.currentTheme();
        const bool metal = theme.style == "Metal";
        const auto band = ed->headerAreaForTest();
        CHECK (band.getWidth() >= editor->getWidth() - 20); // across the window (less the scroll bar), edge to edge
        CHECK (band.getY() == 0);

        // A strip above the header's content (the content starts 20 px down): nothing but the band.
        const auto strip = juce::Rectangle<int> (editor->getWidth() / 2 - 60, 2, 120, 12);
        const auto img = editor->createComponentSnapshot (strip, true, 1.0f);
        double r = 0, gr = 0, b = 0;
        bool varied = false;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x)
            {
                const auto c = img.getPixelAt (x, y);
                r += c.getRed();
                gr += c.getGreen();
                b += c.getBlue();
                varied = varied || c != img.getPixelAt (0, 0);
            }
        const double n = img.getWidth() * img.getHeight();
        const auto tint = dp::theme::toColour (metal ? theme.globalBgRgba() : theme.windowBgRgba());
        CHECK (std::abs (r / n - tint.getRed()) < 10.0);
        CHECK (std::abs (gr / n - tint.getGreen()) < 10.0);
        CHECK (std::abs (b / n - tint.getBlue()) < 10.0);
        CHECK (varied == metal); // brushed grain on Metal, one flat colour otherwise

        // The margins beside and between the cards are the same brushed surface as the header.
        // (the cards start 12 px in: cardOf in PluginEditor.cpp)
        const auto margin = editor->createComponentSnapshot ({ 1, band.getBottom() + 40, 9, 60 }, true, 1.0f);
        double mr = 0, mg = 0, mb = 0;
        bool marginVaried = false;
        for (int y = 0; y < margin.getHeight(); ++y)
            for (int x = 0; x < margin.getWidth(); ++x)
            {
                const auto c = margin.getPixelAt (x, y);
                mr += c.getRed();
                mg += c.getGreen();
                mb += c.getBlue();
                marginVaried = marginVaried || c != margin.getPixelAt (0, 0);
            }
        const double mn = margin.getWidth() * margin.getHeight();
        // One surface: in Metal the margins are the header's own tint, with no step between them.
        const auto window = tint;
        CHECK (std::abs (mr / mn - window.getRed()) < 10.0);
        CHECK (std::abs (mg / mn - window.getGreen()) < 10.0);
        CHECK (std::abs (mb / mn - window.getBlue()) < 10.0);
        CHECK (marginVaried == metal);

        editor->removeFromDesktop();
        proc.editorBeingDeleted (editor);
        delete editor;
    }
}

TEST_CASE ("the numbers under the dials and the toggles' words read well in a theme chosen before the editor opens",
           "[ui][contrast][themes]")
{
    // Found in Light: a theme saved in the preferences is the one the editor is BUILT with, so no
    // look-and-feel change ever reaches the widgets made before it: they kept JUCE's white text.
    for (const char* themeName : { "Dark", "Light", "Graphite", "Aluminum", "Cyber Analog" })
    {
        Proc proc;
        proc.themeName_ = themeName;
        struct Teardown
        {
            Proc& proc;
            juce::AudioProcessorEditor* editor;
            ~Teardown()
            {
                editor->removeFromDesktop();
                proc.editorBeingDeleted (editor);
                delete editor;
            }
        } teardown{ proc, proc.createEditorAndMakeActive() };
        REQUIRE (teardown.editor != nullptr);
        auto& editor = *teardown.editor;
        const auto theme = proc.currentTheme();
        INFO (themeName);
        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {}); dir.isNotEmpty())
        {
            editor.setSize (1100, 900);
            const auto img = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            juce::PNGImageFormat png;
            juce::FileOutputStream out (juce::File (dir).getChildFile (juce::String ("theme-") + themeName + ".png"));
            if (out.openedOk()) png.writeImageToStream (img, out);
        }
        const auto text = dp::theme::toColour (theme.textRgba());
        int dials = 0;
        for (auto* s : descendants<juce::Slider> (editor))
        {
            if (s->getSliderStyle() != juce::Slider::RotaryHorizontalVerticalDrag) continue;
            ++dials;
            const auto labels = descendants<juce::Label> (*s);
            REQUIRE (labels.size() == 1);
            CHECK (labels[0]->findColour (juce::Label::textColourId).withAlpha (1.0f) == text);
            const auto behind = labels[0]->findColour (juce::Label::backgroundColourId).getAlpha() > 0
                ? labels[0]->findColour (juce::Label::backgroundColourId)
                : dp::theme::toColour (theme.globalBgRgba());
            CHECK (dp::theme::contrastRatio (text, behind) >= 4.5);
        }
        CHECK (dials == 10); // the drums' five, the percussion's five
        // The part panel is framed like its tabs: the outline colour runs round the content.
        const auto tabs = descendants<juce::TabbedComponent> (editor);
        REQUIRE (tabs.size() == 1);
        const auto frame = tabs.front()->createComponentSnapshot (tabs.front()->getLocalBounds(), false, 1.0f);
        CHECK (frame.getPixelAt (0, frame.getHeight() / 2).withAlpha (1.0f)
               == dp::theme::toColour (theme.widgetActiveRgba()));
        for (auto* b : descendants<juce::ToggleButton> (editor))
        {
            INFO (b->getButtonText());
            CHECK (b->findColour (juce::ToggleButton::textColourId).withAlpha (1.0f) == text);
            // What is really drawn: some pixel of the word is far from the card behind it.
            if (b->getWidth() < 40 || b->getHeight() < 10 || ! b->isEnabled() || b->getButtonText().isEmpty()) continue;
            const auto img =
                b->createComponentSnapshot (b->getLocalBounds().withTrimmedLeft (b->getHeight() * 2 + 8), false, 1.0f);
            double best = 1.0;
            for (int y = 0; y < img.getHeight(); ++y)
                for (int x = 0; x < img.getWidth(); ++x)
                    best = juce::jmax (best,
                                       dp::theme::contrastRatio (img.getPixelAt (x, y).withAlpha (1.0f),
                                                                 dp::theme::toColour (theme.panelBgRgba())));
            CHECK (best >= 4.5);
        }
    }
}

TEST_CASE ("a Metal card is brushed: fine grain, same average colour, and the text on it stays readable",
           "[ui][themes][metal]")
{
    const auto base = dp::theme::toColour (dp::ThemeDef::graphite().panelBgRgba());
    juce::Image img (juce::Image::ARGB, 200, 120, true);
    {
        juce::Graphics g (img);
        dp::theme::paintBrushed (g, img.getBounds().toFloat(), base, 8.0f);
    }
    // Inside the card (away from the bevel edges and the rounded corners).
    double sum = 0.0, sumSq = 0.0, worst = 1.0;
    int n = 0;
    std::set<juce::uint32> distinct;
    for (int y = 10; y < 110; ++y)
        for (int x = 10; x < 190; ++x)
        {
            const auto c = img.getPixelAt (x, y);
            const double v = c.getBrightness();
            sum += v;
            sumSq += v * v;
            ++n;
            distinct.insert (c.getARGB());
            worst = juce::jmax (worst, dp::theme::contrastRatio (c.withAlpha (1.0f), juce::Colour (0xffe6e9ed)));
        }
    const double mean = sum / n, sd = std::sqrt (juce::jmax (0.0, sumSq / n - mean * mean));
    CHECK (distinct.size() > 20); // not a flat fill
    CHECK (sd > 0.002); // there is grain
    CHECK (sd < 0.05); // but a subtle one
    CHECK (mean == Catch::Approx (base.getBrightness()).margin (0.03));
    // The light text colour keeps its contrast on the darkest and lightest grain.
    double minContrast = 100.0;
    for (int y = 10; y < 110; ++y)
        for (int x = 10; x < 190; ++x)
            minContrast = juce::jmin (
                minContrast,
                dp::theme::contrastRatio (img.getPixelAt (x, y).withAlpha (1.0f), juce::Colour (0xffe6e9ed)));
    CHECK (minContrast >= 7.0);
    // The same call is repeatable: the grain is seeded, not random per paint.
    juce::Image again (juce::Image::ARGB, 200, 120, true);
    {
        juce::Graphics g (again);
        dp::theme::paintBrushed (g, again.getBounds().toFloat(), base, 8.0f);
    }
    CHECK (again.getPixelAt (77, 55) == img.getPixelAt (77, 55));
    (void) worst;
}

TEST_CASE ("brushed grain runs along the angle it is given: flat at 0 degrees, rising to the right at -45",
           "[ui][themes][metal]")
{
    const auto base = dp::theme::toColour (dp::ThemeDef::graphite().panelBgRgba());
    // Mean brightness difference between a pixel and its neighbour in each direction.
    auto spread = [&] (float angle, int dx, int dy) {
        juce::Image img (juce::Image::ARGB, 160, 160, true);
        {
            juce::Graphics g (img);
            dp::theme::paintBrushed (g, img.getBounds().toFloat(), base, 4.0f, angle);
        }
        double sum = 0.0;
        int n = 0;
        for (int y = 20; y < 130; ++y)
            for (int x = 20; x < 130; ++x)
            {
                sum +=
                    std::abs (img.getPixelAt (x, y).getBrightness() - img.getPixelAt (x + dx, y + dy).getBrightness());
                ++n;
            }
        return sum / n;
    };
    // At 0 degrees the streaks run left to right: moving along x changes little, moving along y a lot.
    CHECK (spread (0.0f, 1, 0) < spread (0.0f, 0, 1) * 0.7);
    // At the pads' angle (-45) they run up and to the right, like a "/": along that diagonal changes
    // little, across it a lot.
    CHECK (std::abs (dp::theme::kBrushAngle + 45.0f) < 1e-6f);
    CHECK (spread (dp::theme::kBrushAngle, 1, -1) < spread (dp::theme::kBrushAngle, 1, 1) * 0.7);
}

TEST_CASE ("the Metal knob is one machined piece: grain on the body, a lit edge, the pointer still reads",
           "[ui][themes][metal]")
{
    const auto theme = dp::ThemeDef::graphite();
    dp::theme::DpLookAndFeel lnf (theme);
    juce::Slider knob (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
    knob.setLookAndFeel (&lnf);
    knob.setRange (0.0, 100.0);
    knob.setValue (0.0, juce::dontSendNotification); // the pointer at the start angle, away from the highlights
    knob.setSize (120, 120);
    const auto img = knob.createComponentSnapshot (knob.getLocalBounds(), false, 1.0f);
    knob.setLookAndFeel (nullptr);

    // Ring pixels along a radius of the body (between the centre and the rim, off the pointer's side).
    std::set<juce::uint32> distinct;
    double minB = 1.0, maxB = 0.0;
    for (int dy = -30; dy <= 30; ++dy)
        for (int dx = -30; dx <= 30; ++dx)
        {
            if (dx * dx + dy * dy > 30 * 30 || dx * dx + dy * dy < 12 * 12) continue;
            const auto c = img.getPixelAt (60 + dx, 60 + dy);
            if (c.getSaturation() > 0.4f) continue; // the accent pointer is not the body
            distinct.insert (c.getARGB());
            minB = juce::jmin (minB, (double) c.getBrightness());
            maxB = juce::jmax (maxB, (double) c.getBrightness());
        }
    CHECK (distinct.size() > 60); // grain and a gradient, not a flat disc
    CHECK (maxB - minB > 0.12); // a lit side and a shaded one
    CHECK (maxB < 0.85); // never white: the numbers and the pointer stay the brightest things
    // The value ring is the accent where the value reaches, and the knob body is darker than the text colour.
    const auto text = dp::theme::toColour (theme.textRgba());
    CHECK (dp::theme::contrastRatio (img.getPixelAt (60, 60).withAlpha (1.0f), text) >= 3.0);
}

TEST_CASE ("tabs sit apart with round top corners, the frame is round, and the bar shows the card behind it",
           "[ui][themes][tabs]")
{
    for (const char* themeName : { "Dark", "Graphite" })
    {
        INFO (themeName);
        const auto theme = themeName == std::string ("Dark") ? dp::ThemeDef::defaultDark() : dp::ThemeDef::graphite();
        dp::theme::DpLookAndFeel lnf (theme);
        dp::ui::FramedTabs tabs;
        tabs.setLookAndFeel (&lnf);
        tabs.setTabBarDepth (26);
        const auto bg = dp::theme::toColour (theme.panelBgRgba());
        juce::Label a, b;
        tabs.addTab ("One", bg, &a, false);
        tabs.addTab ("Two", bg, &b, false);
        tabs.setSize (300, 200);
        tabs.sendLookAndFeelChange();
        tabs.resized();

        juce::Image img (juce::Image::ARGB, 300, 200, true);
        {
            juce::Graphics g (img);
            tabs.paintEntireComponent (g, true);
        }
        auto& bar = tabs.getTabbedButtonBar();
        const auto t0 = bar.getTabButton (0)->getBounds().translated (bar.getX(), bar.getY());
        const auto t1 = bar.getTabButton (1)->getBounds().translated (bar.getX(), bar.getY());
        // The bar beyond the last tab is the card behind (transparent here), not a painted dark strip.
        CHECK (img.getPixelAt (290, 10).getAlpha() == 0);
        // The first tab's top-left corner is round: the very corner pixel is not painted.
        CHECK (img.getPixelAt (t0.getX(), 0).getAlpha() < 40);
        // Two tabs, a gap between them: nothing painted at mid height between the shapes.
        CHECK (t1.getX() > t0.getRight());
        CHECK (img.getPixelAt (t0.getRight(), 12).getAlpha() == 0); // the shapes do not touch
        // The frame is round at the bottom corners, and square under the first tab (top left).
        CHECK (img.getPixelAt (0, 199).getAlpha() < 40);
        CHECK (img.getPixelAt (299, 199).getAlpha() < 40);
        CHECK (img.getPixelAt (0, tabs.getTabBarDepth() + 1).getAlpha() > 200);
        // The side of the frame is the theme's outline colour.
        CHECK (img.getPixelAt (0, 120).withAlpha (1.0f) == dp::theme::toColour (theme.widgetActiveRgba()));
        tabs.setLookAndFeel (nullptr);
    }
}

TEST_CASE ("a Metal panel and the plate under the part tabs are brushed, a Simple one stays flat",
           "[ui][themes][metal]")
{
    auto distinctColours = [] (const juce::Image& img, juce::Rectangle<int> inside) {
        std::set<juce::uint32> s;
        for (int y = inside.getY(); y < inside.getBottom(); ++y)
            for (int x = inside.getX(); x < inside.getRight(); ++x) s.insert (img.getPixelAt (x, y).getARGB());
        return s.size();
    };
    for (const auto& theme : { dp::ThemeDef::defaultDark(), dp::ThemeDef::graphite() })
    {
        const bool metal = theme.style == "Metal";
        INFO (theme.name);
        juce::Image panel (juce::Image::ARGB, 200, 120, true);
        {
            juce::Graphics g (panel);
            dp::theme::paintPanel (g, panel.getBounds().toFloat(), theme, 6.0f, { 0.0f, 0.0f });
        }
        CHECK ((distinctColours (panel, { 10, 10, 180, 100 }) > 20) == metal);

        dp::theme::DpLookAndFeel lnf (theme);
        dp::ui::FramedTabs tabs;
        tabs.setLookAndFeel (&lnf);
        juce::Label a;
        tabs.addTab ("One", dp::theme::toColour (theme.panelBgRgba()), &a, false);
        tabs.setSize (300, 200);
        juce::Image img (juce::Image::ARGB, 300, 200, true);
        {
            juce::Graphics g (img);
            tabs.paintEntireComponent (g, true);
        }
        // The 3 px margin round the content is the plate itself: brushed in Metal, one colour otherwise.
        CHECK ((distinctColours (img, { 1, 40, 2, 140 }) > 6) == metal);
        tabs.setLookAndFeel (nullptr);
    }
}

TEST_CASE ("the fold arrow of a section is a raised brushed plate in Metal: lit on its top left, shaded on its "
           "bottom right",
           "[ui][themes][metal]")
{
    SectionFold fold ("section.test", "Test");
    fold.chevron.setSize (28, 28);
    fold.setColour (juce::Colour (0xffe6e9ed));
    auto look = [&] (bool metal) {
        fold.chevron.setMetal (metal, dp::theme::toColour (dp::ThemeDef::graphite().panelBgRgba()));
        juce::Image img (juce::Image::ARGB, 28, 28, true);
        juce::Graphics g (img);
        fold.chevron.paintEntireComponent (g, true);
        return img;
    };
    const auto flat = look (false);
    const auto raised = look (true);
    auto rowMean = [] (const juce::Image& img, int y) {
        double s = 0.0;
        for (int x = 8; x < 20; ++x) s += img.getPixelAt (x, y).getBrightness() * img.getPixelAt (x, y).getFloatAlpha();
        return s / 12.0;
    };
    auto colMean = [] (const juce::Image& img, int x) {
        double s = 0.0;
        for (int y = 8; y < 20; ++y) s += img.getPixelAt (x, y).getBrightness() * img.getPixelAt (x, y).getFloatAlpha();
        return s / 12.0;
    };
    CHECK (flat.getPixelAt (2, 2).getAlpha() == 0); // the flat arrow has no plate
    CHECK (raised.getPixelAt (14, 3).getAlpha() > 200); // the raised one does
    CHECK (rowMean (raised, 2) > rowMean (raised, 25)); // lit above, shaded below
    CHECK (colMean (raised, 2) > colMean (raised, 25)); // lit at the left, shaded at the right
    // The arrow is still the brightest thing on the plate.
    CHECK (raised.getPixelAt (14, 15).getBrightness() > raised.getPixelAt (5, 5).getBrightness() + 0.2f);
}

TEST_CASE ("an editor opened on a project whose sections were folded opens them folded", "[ui][sections]")
{
    juce::MemoryBlock saved;
    {
        Proc first;
        first.sectionsOpen_ = { false, true, false };
        first.getStateInformation (saved);
    }
    Proc proc;
    proc.setStateInformation (saved.getData(), (int) saved.getSize());
    REQUIRE (proc.sectionsOpen_ == std::array<bool, 3>{ false, true, false });
    auto* editor = proc.createEditorAndMakeActive();
    REQUIRE (editor != nullptr);
    editor->setSize (1100, 900);
    auto* global = buttonWithId (*editor, "section.global");
    auto* parts = buttonWithId (*editor, "section.parts");
    auto* pads = buttonWithId (*editor, "section.pads");
    REQUIRE (global != nullptr);
    CHECK_FALSE (global->getToggleState());
    CHECK (parts->getToggleState());
    CHECK_FALSE (pads->getToggleState());
    // What the user sees: the Parts rows are there, the pads' mixer is not.
    for (auto* r : descendants<PartRow> (*editor)) CHECK (r->isVisible());
    CHECK_FALSE (buttonWithId (*editor, "mode.mixer")->isVisible());
    editor->removeFromDesktop();
    proc.editorBeingDeleted (editor);
    delete editor;
}

TEST_CASE ("folding a section tells the host the project changed, so it asks to save", "[ui][sections]")
{
    struct Spy : juce::AudioProcessorListener
    {
        int dirty = 0;
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override
        {
            if (d.nonParameterStateChanged) ++dirty;
        }
    };
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        Spy spy;
        proc.addListener (&spy);
        auto* parts = buttonWithId (editor, "section.parts");
        REQUIRE (parts != nullptr);
        parts->setToggleState (false, juce::sendNotificationSync);
        CHECK (spy.dirty == 1);
        parts->setToggleState (true, juce::sendNotificationSync);
        CHECK (spy.dirty == 2);
        // Restoring a project is not a change of it.
        juce::MemoryBlock saved;
        proc.getStateInformation (saved);
        proc.setStateInformation (saved.getData(), (int) saved.getSize());
        CHECK (spy.dirty == 2);
        proc.removeListener (&spy);
    });
}

TEST_CASE ("a theme with a glow haloes the value ring of its dials, one without does not", "[ui][themes][metal]")
{
    auto ringOutside = [] (const dp::ThemeDef& theme) {
        dp::theme::DpLookAndFeel lnf (theme);
        juce::Slider knob (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
        knob.setLookAndFeel (&lnf);
        knob.setRange (0.0, 100.0);
        knob.setValue (100.0, juce::dontSendNotification); // the ring is lit all round, the top included
        knob.setSize (120, 120);
        const auto img = knob.createComponentSnapshot (knob.getLocalBounds(), false, 1.0f);
        knob.setLookAndFeel (nullptr);
        return img.getPixelAt (60, 2); // just outside the ring's outer edge, at the top
    };
    const auto cyber = ringOutside (dp::ThemeDef::cyberAnalog());
    CHECK (cyber.getAlpha() > 0);
    CHECK (cyber.getRed() > cyber.getBlue() + 20); // the halo is the theme's orange
    CHECK (ringOutside (dp::ThemeDef::graphite()).getAlpha() == 0);
}

TEST_CASE ("the number in a value well reads on a light Metal theme as on a dark one", "[ui][themes][metal]")
{
    for (const auto& theme : { dp::ThemeDef::aluminum(), dp::ThemeDef::cyberAnalog() })
    {
        INFO (theme.name);
        dp::theme::DpLookAndFeel lnf (theme);
        juce::Slider s (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
        s.setLookAndFeel (&lnf);
        s.setRange (0.0, 100.0);
        s.setValue (50.0, juce::dontSendNotification);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 22);
        s.setSize (120, 150);
        s.sendLookAndFeelChange();
        const auto img = s.createComponentSnapshot (s.getLocalBounds(), false, 1.0f);
        s.setLookAndFeel (nullptr);
        const auto text = dp::theme::toColour (theme.textRgba());
        // The well: pixels at the left end of the text box (no digits there), and the digits' best contrast.
        const auto well = img.getPixelAt (30, 140).withAlpha (1.0f);
        double best = 1.0;
        for (int y = 128; y < 148; ++y)
            for (int x = 40; x < 80; ++x)
                best = juce::jmax (best, dp::theme::contrastRatio (img.getPixelAt (x, y).withAlpha (1.0f), well));
        CHECK (dp::theme::contrastRatio (text, well) >= 4.5);
        CHECK (best >= 4.5);
    }
}

TEST_CASE ("a folded section's summary: the initials of the parts (the playing one bold), the global picks",
           "[ui][sections]")
{
    const juce::StringArray labels{ "Intro",     "Verse",     "Pre-Chorus", "Chorus",     "Bridge",    "Outro",
                                    "Drum Solo", "Breakdown", "Interlude",  "Transition", "Stop-time", "Other" };
    const auto initials = dp::ui::sectionInitials (labels);
    // The last word's first letter; two letters only where an earlier kind already has the same one.
    CHECK (initials == juce::StringArray{ "I", "V", "P", "C", "B", "O", "S", "Br", "In", "T", "St", "Ot" });


    const auto u8 = [] (const char* s) {
        return juce::String::fromUTF8 (s);
    };
    // Each pick by its name: what follows the dash (the family, the description, the pad count) is left out.
    CHECK (dp::ui::globalSummary (u8 ("Basic Rock — Rock"), u8 ("Marge — Laid-back pop/rock"),
                                  u8 ("Standard — Drums only, 14 pads, MIDI only ★"))
           == u8 ("Basic Rock  ·  Marge  ·  Standard"));
    CHECK (dp::ui::globalSummary ("Plain", u8 ("No dash ★"), "") == u8 ("Plain  ·  No dash"));
    CHECK (dp::ui::globalSummary ("A", "", "C") == "A  ·  C"); // an empty pick leaves no hole
}

TEST_CASE ("folded, each section shows its summary centred in its title bar, and the pads keep only the rhythm button",
           "[ui][sections]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        editor.setSize (1100, 900);
        auto* global = buttonWithId (editor, "section.global");
        auto* parts = buttonWithId (editor, "section.parts");
        auto* pads = buttonWithId (editor, "section.pads");
        REQUIRE (global != nullptr);
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        auto pump = [] {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
        };
        auto click = [&] (juce::Button* b) {
            b->setToggleState (! b->getToggleState(), juce::sendNotificationSync);
            pump();
        };
        // Painted ink in a rectangle of the editor: pixels far from the card colour behind.
        auto ink = [&] (juce::Rectangle<int> r) {
            const auto img = editor.createComponentSnapshot (r, false, 1.0f);
            const auto bg = img.getPixelAt (0, 0);
            int n = 0;
            for (int y = 0; y < img.getHeight(); ++y)
                for (int x = 0; x < img.getWidth(); ++x)
                    if (std::abs (img.getPixelAt (x, y).getBrightness() - bg.getBrightness()) > 0.25f) ++n;
            return n;
        };
        // Open: nothing is drawn in the room right of each title bar.
        CHECK (ed->globalSummaryAreaForTest().isEmpty());
        CHECK (ed->partsSummaryAreaForTest().isEmpty());

        click (global);
        const auto g = ed->globalSummaryAreaForTest();
        REQUIRE_FALSE (g.isEmpty());
        CHECK (ink (g) > 40);
        CHECK (global->getDescription().isNotEmpty()); // a screen reader reads it
        // Centred between the title and the chevron: equal room each side of the text, to a few pixels.
        CHECK (g.getCentreX() > 300);
        CHECK (g.getRight() < global->getBounds().getX()); // the text never runs under the chevron

        click (parts);
        const auto p = ed->partsSummaryAreaForTest();
        REQUIRE_FALSE (p.isEmpty());
        CHECK (ink (p) > 20);
        CHECK (parts->getDescription().isNotEmpty());
        // The playing part is bold: the ink grows when it plays (a bold letter has more of it).
        const int quiet = ink (p);
        proc.playing_.store (true);
        proc.currentBar_.store (0);
        pump();
        pump();
        const int playing = ink (p);
        CHECK (playing > quiet);
        proc.playing_.store (false);

        click (pads);
        juce::TextButton* rhythm = nullptr;
        for (auto* b : descendants<juce::TextButton> (editor))
            if (b->getButtonText() == TRANS ("Rhythm visualizer")) rhythm = b;
        REQUIRE (rhythm != nullptr);
        CHECK (rhythm->isVisible());
        const auto padsBar = editor.getLocalArea (pads->getParentComponent(), pads->getBounds());
        const auto rb = editor.getLocalArea (rhythm->getParentComponent(), rhythm->getBounds());
        // Centred in the bar's free room: left of the chevron, right of the title, a button on its own.
        CHECK (rb.getRight() < padsBar.getX());
        CHECK (rb.getCentreX() > 400);
        // The three summaries share one centre, the bar's own, whatever the titles on their left say.
        {
            const auto gA = ed->globalSummaryAreaForTest(), pA = ed->partsSummaryAreaForTest();
            const int middle = global->getParentComponent()->getWidth() / 2; // the canvas, the bars' own middle
            CHECK (std::abs (gA.getCentreX() - middle) <= 1);
            CHECK (std::abs (pA.getCentreX() - middle) <= 1);
            CHECK (std::abs (rb.getCentreX() - middle) <= 1);
            CHECK (pA.getHeight() > 30); // the Parts bar is taller: the dots have a row under the letters
            // And the room clears the longest title (here the pads', with its kit name).
            CHECK (gA.getX() > 150);
        }
        for (auto* other : { buttonWithId (editor, "mode.mixer"), buttonWithId (editor, "mode.pads") })
            if (other != nullptr) CHECK_FALSE (other->isVisible());

        // Opened again, the summaries go away and the rhythm button goes back beside the title.
        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {}); dir.isNotEmpty())
        {
            proc.playing_.store (true);
            pump();
            pump();
            const auto img = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            proc.playing_.store (false);
            juce::PNGImageFormat png;
            juce::FileOutputStream out (juce::File (dir).getChildFile ("folded.png"));
            if (out.openedOk()) png.writeImageToStream (img, out);
        }
        click (global);
        click (parts);
        click (pads);
        CHECK (ed->globalSummaryAreaForTest().isEmpty());
        CHECK (ed->partsSummaryAreaForTest().isEmpty());
        CHECK (global->getDescription().isEmpty());
        CHECK (rhythm->getBounds().getX() < 400);
    });
}

TEST_CASE ("the playing part's letter and the repeat it is on light up; a Metal theme adds a glow",
           "[ui][sections][themes]")
{
    using dp::ui::PartMark;
    const juce::Rectangle<float> room (0.0f, 0.0f, 300.0f, 44.0f);
    const std::vector<PartMark> marks{ { "I", 1, -1, false }, { "C", 4, 2, true }, { "V", 2, -1, false } };
    auto paint = [&] (const dp::ThemeDef& theme) {
        juce::Image img (juce::Image::ARGB, 300, 44, true);
        {
            juce::Graphics g (img);
            dp::ui::paintPartMarks (g, marks, room, 30.0f, theme);
        }
        return img;
    };
    const auto simple = dp::ThemeDef::defaultDark();
    const auto metal = dp::ThemeDef::graphite();
    const auto boxes = dp::ui::layoutPartMarks (marks, room, 30.0f, 16.0f);
    const auto accent = dp::theme::toColour (metal.accentRgba());
    const auto img = paint (metal);

    // The lit dot is the third of the four under the C, in the accent; the others are not.
    const auto at = [&] (juce::Point<float> p) {
        return img.getPixelAt (juce::roundToInt (p.x), juce::roundToInt (p.y));
    };
    const auto lit = at (boxes[1].dots[2].centre);
    CHECK (lit.getBlue() > lit.getRed() + 60); // blue: the Graphite accent
    for (const int other : { 0, 1, 3 }) // the three other dots of that part
    {
        const auto c = at (boxes[1].dots[(std::size_t) other].centre);
        CHECK (c.getBrightness() < lit.getBrightness() + 0.01f);
        CHECK (std::abs (c.getBlue() - c.getRed()) < 40); // grey, not the accent
    }
    // The dots of a part that does not play are all unlit.
    for (const auto& d : boxes[2].dots) CHECK (std::abs (at (d.centre).getBlue() - at (d.centre).getRed()) < 40);

    // The playing letter takes the accent: the most saturated bright pixel in its box is blue.
    auto bluest = [&] (const juce::Image& i, juce::Rectangle<float> box) {
        int best = -255;
        for (int y = (int) box.getY(); y < (int) box.getBottom(); ++y)
            for (int x = (int) box.getX(); x < (int) box.getRight(); ++x)
                best = juce::jmax (best, (int) i.getPixelAt (x, y).getBlue() - (int) i.getPixelAt (x, y).getRed());
        return best;
    };
    CHECK (bluest (img, boxes[1].letter) > 60);
    CHECK (bluest (img, boxes[0].letter) < 40); // another part's letter keeps the ink colour

    // The glow: round the lit letter the Metal theme tints the air; a Simple theme leaves it clear.
    const auto around = boxes[1].letter.expanded (7.0f, 4.0f);
    const auto airOf = [&] (const juce::Image& i) {
        // A pixel just left of the letter's box, inside the glow's reach.
        return i.getPixelAt (juce::roundToInt (around.getX()) + 1, juce::roundToInt (around.getCentreY()));
    };
    CHECK (airOf (img).getAlpha() > 0);
    CHECK (airOf (img).getBlue() > airOf (img).getRed());
    CHECK (airOf (paint (simple)).getAlpha() == 0);
    (void) accent;
}

TEST_CASE ("the folded Parts bar follows the playback: the part, and the repeat it is on", "[ui][sections]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        editor.setSize (1100, 900);
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        auto* parts = buttonWithId (editor, "section.parts");
        REQUIRE (ed != nullptr);
        REQUIRE (parts != nullptr);
        parts->setToggleState (false, juce::sendNotificationSync);
        auto pump = [] {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        };
        pump();

        const auto& structure = proc.structure_.parts();
        std::size_t repeated = structure.size();
        for (std::size_t i = 0; i < structure.size(); ++i)
            if (structure[i].reps >= 2) repeated = i;
        REQUIRE (repeated < structure.size()); // the default arrangement repeats some part
        const auto marks = ed->partMarksForTest();
        REQUIRE (marks.size() == structure.size());
        for (std::size_t i = 0; i < marks.size(); ++i) CHECK (marks[i].reps == (int) structure[i].reps);
        for (const auto& m : marks) CHECK_FALSE (m.playing); // stopped: nothing lit

        // Playing the second repeat of that part: the part is lit, on its second dot.
        const auto start = *proc.structure_.barStartOf (repeated);
        proc.playing_.store (true);
        proc.currentBar_.store (start + structure[repeated].bars); // one pass further
        pump();
        const auto playing = ed->partMarksForTest();
        for (std::size_t i = 0; i < playing.size(); ++i) CHECK (playing[i].playing == (i == repeated));
        CHECK (playing[repeated].rep == 1);
        // Back on the first repeat: the lit dot moves back, and the bar was redrawn (its marks changed).
        proc.currentBar_.store (start);
        pump();
        CHECK (ed->partMarksForTest()[repeated].rep == 0);
        proc.playing_.store (false);
        pump();
        for (const auto& m : ed->partMarksForTest()) CHECK_FALSE (m.playing);
    });
}

TEST_CASE ("snapshot: the folded Parts bar in each theme, mid-playback (written only when asked)",
           "[ui][sections][snapshot]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (dir.isEmpty()) SKIP ("DP_UI_SNAPSHOT_DIR is not set");
    for (const char* themeName : { "Dark", "Graphite", "Aluminum", "Cyber Analog" })
    {
        Proc proc;
        proc.themeName_ = themeName;
        auto* editor = proc.createEditorAndMakeActive();
        REQUIRE (editor != nullptr);
        editor->setSize (1100, 700);
        auto* ed = dynamic_cast<DrumPersonaEditor*> (editor);
        buttonWithId (*editor, "section.parts")->setToggleState (false, juce::sendNotificationSync);
        const auto& structure = proc.structure_.parts();
        std::size_t repeated = 0;
        for (std::size_t i = 0; i < structure.size(); ++i)
            if (structure[i].reps >= 2) repeated = i;
        proc.setPartReps (repeated, 25); // a long run: the dots scroll by row
        proc.playing_.store (true);
        proc.currentBar_.store (*proc.structure_.barStartOf (repeated) + proc.structure_.parts()[repeated].bars * 8u);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        const auto bar = ed->partsSummaryAreaForTest().withX (0).withWidth (editor->getWidth());
        const auto img = editor->createComponentSnapshot (bar.expanded (0, 6), true, 2.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (juce::File (dir).getChildFile (juce::String ("parts-") + themeName + ".png"));
        if (out.openedOk()) png.writeImageToStream (img, out);
        proc.playing_.store (false);
        editor->removeFromDesktop();
        proc.editorBeingDeleted (editor);
        delete editor;
    }
}

TEST_CASE ("snapshot: the header and the first card in each theme (written only when asked)", "[ui][themes][snapshot]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (dir.isEmpty()) SKIP ("DP_UI_SNAPSHOT_DIR is not set");
    for (const char* themeName : { "Dark", "Graphite", "Aluminum", "Cyber Analog" })
    {
        Proc proc;
        proc.themeName_ = themeName;
        auto* editor = proc.createEditorAndMakeActive();
        REQUIRE (editor != nullptr);
        editor->setSize (700, 420);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        const auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.5f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (juce::File (dir).getChildFile (juce::String ("header-") + themeName + ".png"));
        if (out.openedOk()) png.writeImageToStream (img, out);
        editor->removeFromDesktop();
        proc.editorBeingDeleted (editor);
        delete editor;
    }
}

TEST_CASE ("the parts' marks: a letter, its repeats as dots in rows of eight, three rows at most, centred",
           "[ui][sections]")
{
    using dp::ui::PartMark;
    const juce::Rectangle<float> room (0.0f, 0.0f, 600.0f, 60.0f);
    const std::vector<PartMark> marks{ { "I", 1, -1, false }, { "V", 2, -1, false },  { "C", 4, -1, false },
                                       { "B", 8, -1, false }, { "O", 14, -1, false }, { "S", 33, -1, false } };
    const auto boxes = dp::ui::layoutPartMarks (marks, room, 30.0f, 16.0f);
    REQUIRE (boxes.size() == marks.size());
    CHECK (boxes[0].dots.size() == 1);
    CHECK (boxes[1].dots.size() == 2);
    CHECK (boxes[2].dots.size() == 4);
    CHECK (boxes[3].dots.size() == 8); // a full row
    CHECK (boxes[4].dots.size() == 14); // two rows, 8 then 6
    CHECK (boxes[5].dots.size() == 24); // 33 repeats: three rows are shown, the other nine wait
    CHECK (boxes[5].hiddenAfter == 9);
    CHECK (boxes[4].hiddenAfter == 0);
    for (const auto& b : boxes)
    {
        CHECK (b.letter.getCentreY() < 30.0f); // letters on the title row
        for (const auto& d : b.dots) CHECK (d.centre.y > 30.0f);
    }
    // One row: the dots are centred under the letter. Several rows: a grid, each row from the column's left.
    {
        float sum = 0.0f;
        for (const auto& d : boxes[2].dots) sum += d.centre.x;
        CHECK (sum / 4.0f == Catch::Approx (boxes[2].letter.getCentreX()).margin (0.6f));
        CHECK (boxes[4].dots[0].centre.x == Catch::Approx (boxes[4].dots[8].centre.x)); // first of row 1 and row 2
        CHECK (boxes[4].dots[8].centre.y > boxes[4].dots[0].centre.y + 5.0f); // the second row is lower
        CHECK (boxes[4].letter.getCentreX() == Catch::Approx (boxes[4].column.getCentreX()).margin (0.6f));
    }
    // The rows are one dot-and-a-bit apart, not a line of text apart.
    CHECK (boxes[4].dots[8].centre.y - boxes[4].dots[0].centre.y < 12.0f);
    // Columns do not touch, and all of it is centred on the room.
    for (std::size_t i = 1; i < boxes.size(); ++i)
        CHECK (boxes[i].column.getX() - boxes[i - 1].column.getRight() >= 14.0f);
    CHECK ((boxes.front().column.getX() + boxes.back().column.getRight()) * 0.5f
           == Catch::Approx (room.getCentreX()).margin (1.0f));
    CHECK (dp::ui::layoutPartMarks ({}, room, 30.0f, 16.0f).empty());
    CHECK (dp::ui::layoutPartMarks (marks, { 0.0f, 0.0f, 40.0f, 60.0f }, 30.0f, 16.0f).size() == marks.size());

    // The bar is as tall as its fullest part needs: one row, two, or three at most.
    CHECK (dp::ui::dotRowsNeeded ({}) == 1);
    CHECK (dp::ui::dotRowsNeeded ({ marks[0], marks[1], marks[2], marks[3] }) == 1);
    CHECK (dp::ui::dotRowsNeeded ({ marks[0], marks[4] }) == 2);
    CHECK (dp::ui::dotRowsNeeded (marks) == 3);
}

TEST_CASE ("with many repeats the dots scroll by row: the lit one keeps in view, up to the last row", "[ui][sections]")
{
    using dp::ui::PartMark;
    const juce::Rectangle<float> room (0.0f, 0.0f, 300.0f, 60.0f);
    // 25 repeats: rows 1-8, 9-16, 17-24, 25. The window is three rows.
    auto marksAt = [] (int reps, int rep) {
        return std::vector<PartMark>{ { "C", reps, rep, true } };
    };
    auto shown = [&] (int reps, int rep) {
        return dp::ui::layoutPartMarks (marksAt (reps, rep), room, 30.0f, 16.0f)[0].dots;
    };
    auto litIndex = [&] (int reps, int rep) {
        const auto dots = shown (reps, rep);
        for (std::size_t i = 0; i < dots.size(); ++i)
            if (dots[i].rep == rep) return (int) i;
        return -1;
    };
    // Repeats 1 to 8 (index 0 to 7): the first rows, nothing scrolled.
    for (const int rep : { 0, 7 }) CHECK (shown (25, rep)[0].rep == 0);
    // Repeat 9 (index 8): the first row has gone; the 9th is on the first line and the 25th on the third.
    {
        const auto dots = shown (25, 8);
        CHECK (dots[0].rep == 8);
        CHECK (dots.back().rep == 24);
        CHECK (litIndex (25, 8) == 0);
        CHECK (dots.back().centre.x == Catch::Approx (dots[0].centre.x)); // the 25th: third line, first position
        CHECK (dots.back().centre.y > dots[0].centre.y + 10.0f);
    }
    // Repeat 17 and the last: the window stops at the end, so the last rows stay in view.
    for (const int rep : { 16, 20, 24 })
    {
        const auto dots = shown (25, rep);
        CHECK (dots.back().rep == 24);
        CHECK (dots.size() == 17); // rows 2 and 3 (9 to 24) and the 25th
        CHECK (litIndex (25, rep) >= 0);
    }
    // Always on screen, for any count and any repeat; never more than three rows.
    for (const int reps : { 1, 8, 9, 16, 17, 24, 25, 33, 64 })
        for (int rep = 0; rep < reps; ++rep)
        {
            const auto dots = shown (reps, rep);
            INFO ("reps " << reps << " rep " << rep);
            CHECK (litIndex (reps, rep) >= 0);
            CHECK (dots.size() <= 24);
            CHECK (dots.back().centre.y - dots.front().centre.y
                   <= 2.0f * (dp::ui::kDotDiameter + dp::ui::kRowGap) + 0.1f);
        }
    // The part that does not play shows its first rows, with how many wait out of sight.
    const auto idle = dp::ui::layoutPartMarks ({ { "C", 33, -1, false } }, room, 30.0f, 16.0f)[0];
    CHECK (idle.dots.front().rep == 0);
    CHECK (idle.hiddenAfter == 9);
    // Scrolled to the end: nothing waits.
    CHECK (dp::ui::layoutPartMarks (marksAt (33, 32), room, 30.0f, 16.0f)[0].hiddenAfter == 0);
}

TEST_CASE ("the folded Parts bar grows by a row of dots per eight repeats, to three rows, and follows the repeat",
           "[ui][sections]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        editor.setSize (1100, 900);
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        auto* parts = buttonWithId (editor, "section.parts");
        REQUIRE (ed != nullptr);
        auto pump = [] {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        };
        auto barHeight = [&] {
            parts->setToggleState (false, juce::sendNotificationSync);
            pump();
            const int h = ed->partsSummaryAreaForTest().getHeight();
            parts->setToggleState (true, juce::sendNotificationSync);
            pump();
            return h;
        };
        proc.setPartReps (0, 4);
        const int oneRow = barHeight();
        proc.setPartReps (0, 14);
        const int twoRows = barHeight();
        proc.setPartReps (0, 25);
        const int threeRows = barHeight();
        proc.setPartReps (0, 33);
        const int still3 = barHeight();
        CHECK (twoRows > oneRow);
        CHECK (threeRows > twoRows);
        CHECK (still3 == threeRows); // never more than three rows, whatever the count
        CHECK (threeRows - oneRow == 2 * juce::roundToInt (dp::ui::kDotDiameter + dp::ui::kRowGap));

        // Folded, playing the 9th repeat of the 25: the first row is gone, the 25th shows.
        proc.setPartReps (0, 25);
        parts->setToggleState (false, juce::sendNotificationSync);
        pump();
        const int folded25 = ed->partsSummaryAreaForTest().getHeight();
        CHECK (folded25 == threeRows);
        // An arrangement changed under the folded bar (a restore): the bar follows by itself.
        proc.setPartReps (0, 4);
        pump();
        CHECK (ed->partsSummaryAreaForTest().getHeight() == oneRow);
        proc.setPartReps (0, 25);
        pump();
        CHECK (ed->partsSummaryAreaForTest().getHeight() == threeRows);
        proc.playing_.store (true);
        proc.currentBar_.store (proc.structure_.parts()[0].bars * 8u); // the start of the 9th repeat
        pump();
        const auto mark = ed->partMarksForTest()[0];
        CHECK (mark.reps == 25);
        CHECK (mark.rep == 8);
        const auto box = dp::ui::layoutPartMarks ({ mark }, ed->partsSummaryAreaForTest().toFloat(),
                                                  (float) DrumPersonaEditor::kSectionTitleHForTest, 16.0f)[0];
        CHECK (box.dots.front().rep == 8);
        CHECK (box.dots.back().rep == 24);
        proc.playing_.store (false);
    });
}

// ---- The Song wizard ----

namespace
{
constexpr const char* kPopShape = "kn6tahtz"; // Pop song: keeps the song's style and drummer
constexpr const char* kJazzShape = "w6ffabmx"; // Jazz song: Jazz Swing with Wes
constexpr const char* kJazzStyle = "htecyscm";
constexpr const char* kJazzDrummer = "ghhnxejg";

/** @return the kinds of `parts`, in order. */
std::vector<dp::SectionKind> kindsOf (const std::vector<dp::ShapePart>& parts)
{
    std::vector<dp::SectionKind> out;
    for (const auto& p : parts) out.push_back (p.kind);
    return out;
}

/** Forget the shapes picked and starred, and remove the user's shapes, so each test starts clean. */
void clearShapes()
{
    Proc::setShapePicks ({});
    dp::plug::userAssetDir ("shapes").deleteRecursively();
}
} // namespace

TEST_CASE ("under the parts: Add part and its options on the first line; Bar Lab and Song wizard, each with "
           "an icon, on the next, a gap between",
           "[ui][parts][toolbar]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        auto* add = partsButton (editor, "parts.add");
        auto* options = partsButton (editor, "parts.newLink");
        auto* lab = dynamic_cast<dp::ui::IconTextButton*> (partsButton (editor, "parts.barLab"));
        auto* wizard = dynamic_cast<dp::ui::IconTextButton*> (partsButton (editor, "parts.wizard"));
        auto* undo = partsButton (editor, "parts.undo");
        REQUIRE (add != nullptr);
        REQUIRE (options != nullptr);
        REQUIRE (lab != nullptr);
        REQUIRE (wizard != nullptr);
        REQUIRE (undo != nullptr);

        // First line: the two buttons about parts, side by side.
        CHECK (add->getY() == options->getY());
        CHECK (add->getRight() <= options->getX());
        // Next line: Bar Lab, then Song wizard, then the Undo controls on the right.
        CHECK (lab->getY() == wizard->getY());
        CHECK (lab->getRight() <= wizard->getX());
        CHECK (wizard->getRight() <= undo->getX());
        // A gap between the two lines, wider than the rows' own margins.
        CHECK (lab->getY() - add->getBottom() >= 10);
        // Each has its icon, and is wide enough for icon and words.
        CHECK (lab->hasIcon());
        CHECK (wizard->hasIcon());
        CHECK (lab->getWidth() >= lab->preferredWidth());
        CHECK (wizard->getWidth() >= wizard->preferredWidth());
    });
}

TEST_CASE ("snapshot: the buttons under the parts in each theme (written only when asked)",
           "[ui][themes][snapshot][toolbar]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (dir.isEmpty()) SKIP ("DP_UI_SNAPSHOT_DIR is not set");
    for (const char* themeName : { "Dark", "Graphite", "Aluminum", "Cyber Analog" })
    {
        Proc proc;
        proc.themeName_ = themeName;
        auto* editor = proc.createEditorAndMakeActive();
        REQUIRE (editor != nullptr);
        editor->setSize (1060, 1600); // tall: the viewport clips a snapshot to what is visible
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        auto* add = partsButton (*editor, "parts.add");
        auto* wizard = partsButton (*editor, "parts.wizard");
        REQUIRE (add != nullptr);
        REQUIRE (wizard != nullptr);
        const auto area =
            editor->getLocalArea (add->getParentComponent(), add->getBounds().getUnion (wizard->getBounds()))
                .expanded (14, 10)
                .withTrimmedTop (-90)
                .withRight (780);
        const auto img = editor->createComponentSnapshot (area, true, 2.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (juce::File (dir).getChildFile (juce::String ("toolbar-") + themeName + ".png"));
        if (out.openedOk()) png.writeImageToStream (img, out);
        editor->removeFromDesktop();
        proc.editorBeingDeleted (editor);
        delete editor;
    }
}

TEST_CASE ("Song wizard: the button sits beside Bar Lab, greyed while the host plays, and opens the wizard",
           "[ui][wizard]")
{
    clearShapes();
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        auto* wizard = partsButton (editor, "parts.wizard");
        REQUIRE (wizard != nullptr);
        CHECK (wizard->isVisible());
        CHECK (wizard->getTooltip().isNotEmpty());

        proc.playing_.store (true);
        ed->refreshTransportLock();
        CHECK_FALSE (wizard->isEnabled());
        proc.playing_.store (false);
        ed->refreshTransportLock();
        CHECK (wizard->isEnabled());

        wizard->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        juce::DialogWindow* window = nullptr;
        for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
            if (auto* w = dynamic_cast<juce::DialogWindow*> (juce::Desktop::getInstance().getComponent (i)))
                if (! descendants<SongWizardPanel> (*w).empty()) window = w;
        REQUIRE (window != nullptr);
        CHECK (window->getName() == TRANS ("Song wizard"));
        delete window; // launchAsync gave the desktop ownership; closing it here as Cancel would
    });
}

TEST_CASE ("Song wizard: a shape gives its parts, and its style and drummer when it names them", "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    SongWizardPanel w (proc, nullptr);
    // Nothing used yet: the wizard starts from the song as it is.
    CHECK (w.pickedShape().isEmpty());
    CHECK (w.parts().size() == proc.structure_.size());

    const auto style = proc.loadedStyle, drummer = proc.drums().loadedPersona;
    w.pickShape (kPopShape);
    CHECK (w.pickedShape() == kPopShape);
    REQUIRE (w.parts().size() == 10);
    CHECK (w.parts().front().kind == dp::SectionKind::Intro);
    CHECK (w.parts()[8].reps == 2);
    CHECK (w.totalsText().startsWith (
        TRANS ("%1 parts, %2 bars, about %3").upToFirstOccurrenceOf ("%2", false, false).replace ("%1", "10")));
    // The project is not touched before Create the song.
    CHECK (proc.loadedStyle == style);
    CHECK (proc.drums().loadedPersona == drummer);

    w.clearParts();
    CHECK (w.parts().empty());
    CHECK (w.selected() == -1);
}

TEST_CASE ("Song wizard: the palette, the keyboard and the part menu add, move, resize and remove parts",
           "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    SongWizardPanel w (proc, nullptr);
    w.clearParts();
    using K = dp::SectionKind;

    w.addKind (K::Verse);
    w.insertKind (K::Intro, 0);
    CHECK (kindsOf (w.parts()) == std::vector<K>{ K::Intro, K::Verse });
    CHECK (w.parts()[0].bars == dp::kindDefaults (K::Intro).bars);
    CHECK (w.selected() == 0);

    // A letter adds its kind at the end.
    CHECK (w.keyPressed (juce::KeyPress ('c', 0, 'c')));
    CHECK (kindsOf (w.parts()) == std::vector<K>{ K::Intro, K::Verse, K::Chorus });
    CHECK (w.selected() == 2);

    // The arrows move the selected part; a drop between two parts lands there.
    CHECK (w.keyPressed (juce::KeyPress (juce::KeyPress::leftKey)));
    CHECK (kindsOf (w.parts()) == std::vector<K>{ K::Intro, K::Chorus, K::Verse });
    CHECK (w.selected() == 1);
    w.movePart (0, 3); // the Intro to the end
    CHECK (kindsOf (w.parts()) == std::vector<K>{ K::Chorus, K::Verse, K::Intro });
    CHECK (w.selected() == 2);

    // + and - change the bars.
    const auto bars = w.parts()[2].bars;
    CHECK (w.keyPressed (juce::KeyPress ('+', 0, '+')));
    CHECK (w.parts()[2].bars == bars + 1);
    CHECK (w.keyPressed (juce::KeyPress ('-', 0, '-')));
    CHECK (w.parts()[2].bars == bars);

    // The right-click menu moves and removes; the lengths are in the Selected part row.
    using W = SongWizardPanel;
    w.choosePartMenuItem (0, W::kMenuLater);
    CHECK (kindsOf (w.parts()) == std::vector<K>{ K::Verse, K::Chorus, K::Intro });
    const auto menu = w.partMenu (0);
    std::vector<int> ids;
    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
    {
        if (it.getItem().isSeparator) continue;
        ids.push_back (it.getItem().itemID);
        if (it.getItem().itemID == W::kMenuEarlier) CHECK_FALSE (it.getItem().isEnabled); // on the first part
    }
    CHECK (ids == std::vector<int>{ W::kMenuEarlier, W::kMenuLater, W::kMenuRemove });
    w.choosePartMenuItem (0, W::kMenuRemove);
    CHECK (kindsOf (w.parts()) == std::vector<K>{ K::Chorus, K::Intro });

    // Delete removes the selected part.
    w.select (1);
    CHECK (w.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey)));
    CHECK (kindsOf (w.parts()) == std::vector<K>{ K::Chorus });
}

TEST_CASE ("Song wizard: before the host plays, the duration counts in the meter of the style picked in the wizard",
           "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    SongWizardPanel w (proc, nullptr);
    w.pickShape ("cr9q4h85"); // Progressive epic: 93 bars of Prog 7/4
    // 93 bars x 7 quarters at 120 BPM: 325.5 s.
    CHECK (w.totalsText().endsWith ("05:26"));
}

TEST_CASE ("Song wizard: the words on a part and on a kind read on its colour, in every theme",
           "[ui][wizard][contrast]")
{
    Proc proc;
    for (const auto& name : proc.themeNames())
    {
        proc.themeName_ = name;
        const auto theme = proc.currentTheme();
        for (int k = 0; k < dp::kNumSectionKinds; ++k)
        {
            INFO ("theme " << name << ", kind " << k);
            const auto tint = dp::theme::toColour (theme.sectionRgba ((dp::SectionKind) k));
            CHECK (dp::theme::contrastRatio (tint, dp::theme::readableOn (tint)) >= 4.5); // WCAG 1.4.3
        }
    }
}

TEST_CASE ("Song wizard: the Selected part row sets the kind, the bars and the repeats of the part picked",
           "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    SongWizardPanel w (proc, nullptr);
    w.clearParts();
    using K = dp::SectionKind;
    juce::ComboBox* kind = nullptr;
    juce::Slider *bars = nullptr, *reps = nullptr;
    for (auto* c : descendants<juce::ComboBox> (w))
        if (c->getComponentID() == "wizard.sel.kind") kind = c;
    for (auto* s : descendants<juce::Slider> (w))
    {
        if (s->getComponentID() == "wizard.sel.bars") bars = s;
        if (s->getComponentID() == "wizard.sel.reps") reps = s;
    }
    REQUIRE (kind != nullptr);
    REQUIRE (bars != nullptr);
    REQUIRE (reps != nullptr);

    // No part picked: the row is there, greyed.
    CHECK_FALSE (kind->isEnabled());
    CHECK_FALSE (bars->isEnabled());

    w.addKind (K::Intro);
    w.addKind (K::Verse);
    w.select (0);
    CHECK (bars->isEnabled());
    CHECK (kind->getSelectedId() == (int) K::Intro + 1);
    CHECK ((int) bars->getValue() == dp::kindDefaults (K::Intro).bars);

    // 2 to 8 bars in one step: type it.
    bars->setValue (8, juce::sendNotificationSync);
    CHECK (w.parts()[0].bars == 8);
    reps->setValue (3, juce::sendNotificationSync);
    CHECK (w.parts()[0].reps == 3);
    CHECK (w.parts()[1].bars == dp::kindDefaults (K::Verse).bars); // the other part is untouched

    // Another kind: the bars you set stay; bars left as the old kind set them take the new kind's.
    kind->setSelectedId ((int) K::Transition + 1, juce::sendNotificationSync);
    CHECK (w.parts()[0].kind == K::Transition);
    CHECK (w.parts()[0].bars == 8);
    w.select (1);
    CHECK ((int) bars->getValue() == dp::kindDefaults (K::Verse).bars); // the row follows the selection
    kind->setSelectedId ((int) K::Transition + 1, juce::sendNotificationSync);
    CHECK (w.parts()[1].bars == dp::kindDefaults (K::Transition).bars);

    w.clearParts();
    CHECK_FALSE (bars->isEnabled());
}

TEST_CASE ("Song wizard: each part's tooltip says what it is, its bars and when it starts", "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    SongWizardPanel w (proc, nullptr);
    w.pickShape (kPopShape);
    // Part 2, the Verse: after the 2 bars of the Intro.
    const auto tip = w.partTip (1);
    CHECK (tip.startsWith (PartRow::kindLabel (dp::SectionKind::Verse)));
    CHECK (tip.contains (TRANS ("part %1 of %2").replace ("%1", "2").replace ("%2", "10")));
    CHECK (tip.contains (TRANS ("Bars %1 to %2 (%3 bars), at %4")
                             .replace ("%1", "3")
                             .replace ("%2", "10")
                             .replace ("%3", "8")
                             .upToFirstOccurrenceOf ("%4", false, false)));
    CHECK (w.partTip (99).isEmpty());
}

TEST_CASE ("Song wizard: Create replaces the song or adds at the end; one Undo brings back parts, style and drummer",
           "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    const auto before = dp::serializeStructure (proc.structure_);
    const auto style = proc.loadedStyle, drummer = proc.drums().loadedPersona;
    const auto oldCount = proc.structure_.size();
    REQUIRE (style != kJazzStyle);

    {
        SongWizardPanel w (proc, nullptr);
        w.pickShape (kJazzShape);
        w.create();
    }
    REQUIRE (proc.structure_.size() == 6);
    CHECK (proc.structure_.at (1)->kind == dp::SectionKind::Verse);
    CHECK (proc.structure_.at (1)->reps == 4);
    CHECK (proc.structure_.at (4)->linkedTo == 1); // the second Verse follows the first (Same settings)
    CHECK (proc.loadedStyle == kJazzStyle);
    CHECK (proc.drums().loadedPersona == kJazzDrummer);
    CHECK (Proc::shapePicks().lastUsed == kJazzShape);

    CHECK (proc.undoParts());
    CHECK (dp::serializeStructure (proc.structure_) == before);
    CHECK (proc.loadedStyle == style);
    CHECK (proc.drums().loadedPersona == drummer);

    // Add at the end: the old parts stay first.
    {
        SongWizardPanel w (proc, nullptr);
        CHECK (w.pickedShape() == kJazzShape); // the last used, with its style
        w.startFromSong(); // the song's own style and drummer instead
        w.clearParts();
        w.addKind (dp::SectionKind::Chorus);
        for (auto* b : descendants<juce::Button> (w))
            if (b->getComponentID() == "wizard.append") b->setToggleState (true, juce::sendNotification);
        w.create();
    }
    REQUIRE (proc.structure_.size() == oldCount + 1);
    CHECK (proc.structure_.at (oldCount)->kind == dp::SectionKind::Chorus);
    CHECK (proc.loadedStyle == style); // no shape named a style
}

TEST_CASE ("Song wizard: the song in the project, and how many parts each choice leaves", "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    const int n = (int) proc.structure_.size();
    SongWizardPanel w (proc, nullptr);
    w.addKind (dp::SectionKind::Chorus);
    w.addKind (dp::SectionKind::Outro);
    const int mine = (int) w.parts().size();
    REQUIRE (mine == n + 2);
    juce::Button *replace = nullptr, *append = nullptr;
    juce::Label* project = nullptr;
    for (auto* b : descendants<juce::Button> (w))
    {
        if (b->getComponentID() == "wizard.replace") replace = b;
        if (b->getComponentID() == "wizard.append") append = b;
    }
    for (auto* l : descendants<juce::Label> (w))
        if (l->getComponentID() == "wizard.project") project = l;
    REQUIRE (replace != nullptr);
    REQUIRE (append != nullptr);
    REQUIRE (project != nullptr);
    CHECK (
        project->getText().startsWith (TRANS ("The song in the project: %1 parts").replace ("%1", juce::String (n))));
    CHECK (replace->getButtonText() == TRANS ("Replace them: %1 parts").replace ("%1", juce::String (mine)));
    CHECK (append->getButtonText() == TRANS ("Add at the end: %1 parts").replace ("%1", juce::String (n + mine)));
}

TEST_CASE ("Song wizard: the last shape used is picked when it opens", "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    {
        SongWizardPanel w (proc, nullptr);
        w.pickShape (kPopShape);
        w.create();
    }
    SongWizardPanel again (proc, nullptr);
    CHECK (again.pickedShape() == kPopShape);
    CHECK (again.parts().size() == 10);
}

TEST_CASE ("Song wizard: shapes of yours are saved, starred, renamed and deleted; the examples stay as shipped",
           "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    SongWizardPanel w (proc, nullptr);
    w.pickShape (kPopShape);
    w.removePart (0);
    const auto id = w.saveAs ("My pop");
    REQUIRE (id.isNotEmpty());
    CHECK (id != kPopShape);
    CHECK (w.pickedShape() == id);
    CHECK_FALSE (Proc::isShippedShape (id));
    REQUIRE (Proc::loadShape (id));
    CHECK (Proc::loadShape (id)->parts.size() == 9);
    CHECK (Proc::loadShape (kPopShape)->parts.size() == 10); // the example is untouched
    CHECK (Proc::shapeIds().indexOf (id) == 0); // yours come first

    w.toggleStar();
    const auto starred = Proc::shapePicks().starred;
    CHECK (std::find (starred.begin(), starred.end(), id.toStdString()) != starred.end());
    w.toggleStar();
    CHECK (Proc::shapePicks().starred.empty());

    CHECK (Proc::renameShape (id, "Short pop"));
    CHECK (Proc::loadShape (id)->name == "Short pop");
    CHECK_FALSE (Proc::renameShape (kPopShape, "Mine now"));
    CHECK_FALSE (Proc::deleteShape (kPopShape));
    CHECK (Proc::deleteShape (id));
    CHECK_FALSE (Proc::loadShape (id));
    CHECK (Proc::loadShape (kPopShape));
}

TEST_CASE ("snapshot: the Song wizard on the Progressive epic, in a dark and a light theme (written only when asked)",
           "[ui][wizard][snapshot]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (dir.isEmpty()) SKIP ("DP_UI_SNAPSHOT_DIR is not set");
    clearShapes();
    for (const char* themeName : { "Dark", "Aluminum" })
    {
        Proc proc;
        proc.themeName_ = themeName;
        dp::theme::ThemedDialogContent content (std::make_unique<SongWizardPanel> (proc, nullptr), proc.currentTheme());
        auto* w = descendants<SongWizardPanel> (content).front();
        w->pickShape ("cr9q4h85"); // Progressive epic: many parts, two rows
        w->select (3);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        const auto img = content.createComponentSnapshot (content.getLocalBounds(), true, 1.5f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (juce::File (dir).getChildFile (juce::String ("wizard-") + themeName + ".png"));
        if (out.openedOk()) png.writeImageToStream (img, out);
    }
}

TEST_CASE ("a dpRadio toggle draws as a round radio: a ring, and the accent dot only when chosen",
           "[ui][themes][radio]")
{
    const auto theme = dp::ThemeDef::lightTheme();
    dp::theme::DpLookAndFeel lnf (theme);
    juce::ToggleButton b ("Pick me");
    b.getProperties().set ("dpRadio", true);
    b.setLookAndFeel (&lnf);
    b.setBounds (0, 0, 200, 24);
    const auto accent = dp::theme::toColour (theme.accentRgba());
    // The control's centre, as LookAndFeel_V4::drawToggleButton places it.
    const float side = juce::jmin (15.0f, 24.0f * 0.75f) * 1.1f;
    const int cx = juce::roundToInt (4.0f + side * 0.5f), cy = 12;
    const auto centre = [&] {
        const auto img = b.createComponentSnapshot (b.getLocalBounds(), true, 1.0f);
        return img.getPixelAt (cx, cy);
    };
    const auto near = [] (juce::Colour a, juce::Colour c) {
        return std::abs (a.getRed() - c.getRed()) < 24 && std::abs (a.getGreen() - c.getGreen()) < 24
            && std::abs (a.getBlue() - c.getBlue()) < 24;
    };
    b.setToggleState (false, juce::dontSendNotification);
    CHECK_FALSE (near (centre(), accent));
    b.setToggleState (true, juce::dontSendNotification);
    CHECK (near (centre(), accent));
    // The corners of its square stay empty: a circle, not JUCE's rounded tick box.
    const auto img = b.createComponentSnapshot (b.getLocalBounds(), true, 1.0f);
    const int x0 = 4, y0 = juce::roundToInt ((24.0f - side) * 0.5f);
    CHECK (img.getPixelAt (x0, y0).getAlpha() == 0);
    b.setLookAndFeel (nullptr);
}

TEST_CASE ("Song wizard: the link and replace choices are round radios; what each does is in its tooltip",
           "[ui][wizard][radio]")
{
    clearShapes();
    Proc proc;
    SongWizardPanel w (proc, nullptr);
    const juce::StringArray ids{ "wizard.links.settings", "wizard.links.notes", "wizard.links.none", "wizard.replace",
                                 "wizard.append" };
    for (const auto& id : ids)
    {
        INFO (id);
        juce::ToggleButton* radio = nullptr;
        for (auto* t : descendants<juce::ToggleButton> (w))
            if (t->getComponentID() == id) radio = t;
        REQUIRE (radio != nullptr);
        CHECK ((bool) radio->getProperties()["dpRadio"]);
        CHECK (radio->getRadioGroupId() != 0);
        CHECK (radio->getTooltip().isNotEmpty());
        // No second line of text under the radio: the explanation is the tooltip.
        for (auto* l : descendants<juce::Label> (w)) CHECK (l->getComponentID() != id + ".note");
    }
}

TEST_CASE ("Song wizard: no subtitle, the parts heading is a title, and the how-to is in tooltips", "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    SongWizardPanel w (proc, nullptr);
    for (auto* l : descendants<juce::Label> (w))
    {
        CHECK (l->getText() != TRANS ("Pick a shape, then add, move or remove parts."));
        CHECK_FALSE (l->getText().contains (TRANS ("drag to reorder")));
    }
    bool partsTitle = false;
    for (auto* l : descendants<juce::Label> (w))
        if (l->getText() == TRANS ("The parts"))
        {
            partsTitle = true;
            CHECK (l->getTooltip().isNotEmpty()); // drag, arrows: said on hover
        }
    CHECK (partsTitle);
}

TEST_CASE ("Prefs: where the preferences are kept is a pair of round radios", "[ui][prefs][radio]")
{
    Proc proc;
    dp::ui::PrefsPanel prefs (proc, nullptr);
    int radios = 0;
    for (auto* t : descendants<juce::ToggleButton> (prefs))
        if (t->getRadioGroupId() != 0)
        {
            CHECK ((bool) t->getProperties()["dpRadio"]);
            ++radios;
        }
    CHECK (radios == 2);
}

TEST_CASE ("Song wizard: with two rows of parts, every control fits in the window, the buttons at full height",
           "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    SongWizardPanel w (proc, nullptr);
    w.pickShape ("cr9q4h85"); // 15 parts: two rows
    for (auto* b : descendants<juce::TextButton> (w))
        if (b->getButtonText() == TRANS ("Create the song") || b->getButtonText() == TRANS ("Cancel"))
            CHECK (b->getHeight() == 32);
    for (auto* c : w.getChildren())
        if (c->isVisible())
        {
            INFO (c->getComponentID() << " " << c->getBounds().toString());
            CHECK (c->getBottom() <= w.getHeight() - 8);
        }
}

TEST_CASE ("a dialog carries its own HoverTip: the wizard shows a control's tooltip after the mouse rests on it",
           "[ui][wizard][tooltip][dialog]")
{
    // juce::TooltipWindow stays inert inside a host's plug-in window (HoverTip.h): a dialog, a
    // window of its own, needs its own overlay, fed by its own mouse events.
    clearShapes();
    Proc proc;
    {
        dp::theme::ThemedDialogContent prefs (std::make_unique<dp::ui::PrefsPanel> (proc, nullptr),
                                              proc.currentTheme());
        CHECK (descendants<HoverTip> (prefs).size() == 1);
    }
    dp::theme::ThemedDialogContent content (std::make_unique<SongWizardPanel> (proc, nullptr), proc.currentTheme());
    auto& w = *descendants<SongWizardPanel> (content).front();
    const auto tips = descendants<HoverTip> (content);
    REQUIRE (tips.size() == 1);
    juce::ToggleButton* notes = nullptr;
    for (auto* t : descendants<juce::ToggleButton> (w))
        if (t->getComponentID() == "wizard.links.notes") notes = t;
    REQUIRE (notes != nullptr);

    // The mouse rests on Same notes: the event reaches the overlay as the wizard's listener would pass it.
    const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), { 10.0f, 10.0f }, {}, 0.0f, 0.0f, 0.0f,
                              0.0f, 0.0f, notes, notes, juce::Time (1000), {}, juce::Time (1000), 0, false);
    static_cast<juce::Component&> (*tips.front()).mouseMove (e);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (1300); // past its 1 s delay
    CHECK (tips.front()->isVisible());
    CHECK (tips.front()->getWidth() > 0);
    CHECK (content.getLocalBounds().contains (tips.front()->getBounds())); // drawn inside the dialog
}

TEST_CASE ("Song wizard: a part block's two lines sit in its middle, as much room above as below", "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    proc.themeName_ = "Aluminum";
    SongWizardPanel w (proc, nullptr);
    w.clearParts();
    w.addKind (dp::SectionKind::Intro);
    w.select (-1); // no accent frame drawn over the text rows
    juce::Component* block = nullptr;
    for (auto* c : descendants<juce::Component> (w))
        if (c->getComponentID() == "wizard.part.0") block = c;
    REQUIRE (block != nullptr);
    const auto img = block->createComponentSnapshot (block->getLocalBounds(), false, 1.0f);
    const auto tint = img.getPixelAt (img.getWidth() / 2, img.getHeight() / 2 + 1);
    // Rows holding text: a pixel far from the tint, left of the part number (top right).
    int first = -1, last = -1;
    for (int y = 3; y < img.getHeight() - 3; ++y)
        for (int x = 4; x < img.getWidth() * 2 / 3; ++x)
        {
            const auto p = img.getPixelAt (x, y);
            if (std::abs (p.getBrightness() - tint.getBrightness()) > 0.35f)
            {
                if (first < 0) first = y;
                last = y;
                break;
            }
        }
    REQUIRE (first >= 0);
    const int above = first, below = img.getHeight() - 1 - last;
    INFO ("text rows " << first << ".." << last << " in " << img.getHeight());
    CHECK (std::abs (above - below) <= 3);
}

TEST_CASE ("Song wizard: the part blocks sit in the middle of their area, as much room above as below", "[ui][wizard]")
{
    clearShapes();
    Proc proc;
    SongWizardPanel w (proc, nullptr);
    for (const int n : { 2, 9 }) // one row, then two
    {
        INFO (n << " parts");
        w.clearParts();
        for (int i = 0; i < n; ++i) w.addKind (dp::SectionKind::Verse);
        juce::Component *area = nullptr, *first = nullptr, *last = nullptr;
        for (auto* c : descendants<juce::Component> (w))
        {
            if (c->getComponentID() == "wizard.part.0") first = c;
            if (c->getComponentID() == "wizard.part." + juce::String (n - 1)) last = c;
        }
        REQUIRE (first != nullptr);
        REQUIRE (last != nullptr);
        area = first->getParentComponent();
        const int above = first->getY(), below = area->getHeight() - last->getBottom();
        CHECK (above == below);
        CHECK (above == first->getX()); // the same room on the left as above
    }
}

TEST_CASE ("a tooltip stands out from the window behind it and its text reads, in every theme",
           "[ui][themes][tooltip][contrast]")
{
    Proc proc;
    for (const auto& name : proc.themeNames())
    {
        INFO ("theme " << name);
        proc.themeName_ = name;
        const auto theme = proc.currentTheme();
        dp::theme::DpLookAndFeel lnf (theme);
        const auto panel = dp::theme::toColour (theme.panelBgRgba());
        const auto window = dp::theme::toColour (theme.windowBgRgba());
        const auto back = lnf.findColour (juce::TooltipWindow::backgroundColourId);
        const auto text = lnf.findColour (juce::TooltipWindow::textColourId);
        const auto outline = lnf.findColour (juce::TooltipWindow::outlineColourId);
        CHECK (dp::theme::contrastRatio (back, text) >= 7.0); // WCAG 1.4.6 (AAA): small text on a tip
        // Its edge is seen on the panel and on the window background (WCAG 1.4.11, 3:1).
        CHECK (dp::theme::contrastRatio (outline, panel) >= 3.0);
        CHECK (dp::theme::contrastRatio (outline, window) >= 3.0);
        CHECK (back != panel);
    }
}

TEST_CASE ("snapshot: the Song wizard with a tooltip shown, in a light and a dark theme (written only when asked)",
           "[ui][wizard][snapshot]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (dir.isEmpty()) SKIP ("DP_UI_SNAPSHOT_DIR is not set");
    clearShapes();
    const auto lang = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_LANG", "en");
    dp::i18n::applyLanguage (lang);
    for (const char* themeName : { "Light", "Aluminum", "Dark" })
    {
        Proc proc;
        proc.themeName_ = themeName;
        dp::theme::ThemedDialogContent content (std::make_unique<SongWizardPanel> (proc, nullptr), proc.currentTheme());
        auto& w = *descendants<SongWizardPanel> (content).front();
        w.clearParts();
        w.addKind (dp::SectionKind::Intro);
        w.addKind (dp::SectionKind::Verse);
        w.select (-1);
        juce::ToggleButton* notes = nullptr;
        for (auto* t : descendants<juce::ToggleButton> (w))
            if (t->getComponentID() == "wizard.links.notes") notes = t;
        const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), { 40.0f, 10.0f }, {}, 0.0f, 0.0f,
                                  0.0f, 0.0f, 0.0f, notes, notes, juce::Time (1000), {}, juce::Time (1000), 0, false);
        static_cast<juce::Component&> (*descendants<HoverTip> (content).front()).mouseMove (e);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1300);
        const auto img = content.createComponentSnapshot (content.getLocalBounds(), true, 1.5f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (
            juce::File (dir).getChildFile ("wizard-tip-" + lang + "-" + juce::String (themeName) + ".png"));
        if (out.openedOk()) png.writeImageToStream (img, out);
    }
    dp::i18n::applyLanguage ("en");
}

TEST_CASE ("Song wizard: every one-line label fits its place, never squeezed, in English, French and Spanish",
           "[ui][wizard][i18n]")
{
    clearShapes();
    for (const char* lang : { "en", "fr", "es" })
    {
        dp::i18n::applyLanguage (lang);
        Proc proc;
        for (const auto& theme : proc.themeNames())
        {
            proc.themeName_ = theme;
            // As the dialog draws it: its LookAndFeel picks the label font (never below the theme's size).
            dp::theme::ThemedDialogContent content (std::make_unique<SongWizardPanel> (proc, nullptr),
                                                    proc.currentTheme());
            auto& w = *descendants<SongWizardPanel> (content).front();
            for (const int pick : { -1, 0 }) // nothing selected, then a part
            {
                w.select (pick);
                for (auto* l : descendants<juce::Label> (w))
                {
                    if (! l->isVisible() || l->getText().isEmpty()) continue;
                    auto& lnf = l->getLookAndFeel();
                    const auto font = lnf.getLabelFont (*l);
                    if ((float) l->getHeight() > font.getHeight() * 1.8f) continue; // a wrapped paragraph
                    const auto room = lnf.getLabelBorderSize (*l).subtractedFrom (l->getLocalBounds()).getWidth();
                    const auto need = juce::GlyphArrangement::getStringWidth (font, l->getText());
                    INFO (lang << ", " << theme << ": \"" << l->getText() << "\" needs " << need << " px, has "
                               << room);
                    CHECK (need <= (float) room);
                }
                // A button's words, with the margins LookAndFeel_V2::drawButtonText leaves.
                for (auto* b : descendants<juce::TextButton> (w))
                {
                    if (! b->isVisible() || b->getButtonText().isEmpty()) continue;
                    auto& lnf = b->getLookAndFeel();
                    const auto font = lnf.getTextButtonFont (*b, b->getHeight());
                    const int corner = juce::jmin (b->getHeight(), b->getWidth()) / 2;
                    const int fh = juce::roundToInt (font.getHeight() * 0.6f);
                    const int left = juce::jmin (fh, 2 + corner / (b->isConnectedOnLeft() ? 4 : 2));
                    const int right = juce::jmin (fh, 2 + corner / (b->isConnectedOnRight() ? 4 : 2));
                    const auto need = juce::GlyphArrangement::getStringWidth (font, b->getButtonText());
                    INFO (lang << ", " << theme << ": button \"" << b->getButtonText() << "\" needs " << need
                               << " px, has " << b->getWidth() - left - right);
                    CHECK (need <= (float) (b->getWidth() - left - right));
                }
            }
        }
    }
    dp::i18n::applyLanguage ("en");
}

TEST_CASE ("Song wizard: each choice's tooltip holds on one line, in English, French and Spanish",
           "[ui][wizard][tooltip][i18n]")
{
    clearShapes();
    for (const char* lang : { "en", "fr", "es" })
    {
        dp::i18n::applyLanguage (lang);
        Proc proc;
        dp::theme::DpLookAndFeel lnf (proc.currentTheme());
        SongWizardPanel w (proc, nullptr);
        for (auto* t : descendants<juce::ToggleButton> (w))
        {
            if (t->getRadioGroupId() == 0) continue;
            // As JUCE lays a tip out (juce_LookAndFeelHelpers.h layoutTooltipText): 13 pt bold, 400 px wide.
            juce::AttributedString s;
            s.setWordWrap (juce::AttributedString::WordWrap::byChar);
            s.append (t->getTooltip(),
                      juce::FontOptions (13.0f, juce::Font::bold).withMetricsKind (lnf.getDefaultMetricsKind()));
            juce::TextLayout tl;
            tl.createLayoutWithBalancedLineLengths (s, 400.0f);
            INFO (lang << ": \"" << t->getTooltip() << "\"");
            CHECK (tl.getNumLines() == 1);
        }
    }
    dp::i18n::applyLanguage ("en");
}

TEST_CASE ("Power at the end: under Part power, it follows it until set, and a ramp is stored only when it differs",
           "[ui][parts][partpower][ramp]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        auto* start = sliderWithId (editor, "part.power");
        auto* end = sliderWithId (editor, "part.powerEnd");
        REQUIRE (start != nullptr);
        REQUIRE (end != nullptr);
        CHECK (end->getY() > start->getBottom()); // under Part power
        juce::Label* caption = nullptr;
        for (auto* l : descendants<juce::Label> (editor))
            if (l->getText() == TRANS ("Power at the end")) caption = l;
        REQUIRE (caption != nullptr);
        CHECK (caption->getBottom() <= end->getY());
        CHECK (end->getTooltip().isNotEmpty());
        const auto head = [&proc] {
            return proc.structure_.at (proc.structure_.groupHead (0));
        };
        REQUIRE_FALSE (head()->powerOffsetEnd);

        // Unset, it shows Part power and follows it.
        start->setValue (-20.0, juce::sendNotificationSync);
        CHECK (end->getValue() == Catch::Approx (-20.0));
        CHECK_FALSE (head()->powerOffsetEnd);
        CHECK (end->getDoubleClickReturnValue() == Catch::Approx (-20.0)); // double-click: no ramp

        // Set apart from it: a ramp; Part power moving afterwards leaves the end where it is.
        end->setValue (30.0, juce::sendNotificationSync);
        REQUIRE (head()->powerOffsetEnd);
        CHECK (*head()->powerOffsetEnd == Catch::Approx (0.3f));
        start->setValue (-10.0, juce::sendNotificationSync);
        CHECK (end->getValue() == Catch::Approx (30.0));
        // Brought back to Part power: no ramp stored.
        end->setValue (-10.0, juce::sendNotificationSync);
        CHECK_FALSE (head()->powerOffsetEnd);

        // Another part shows its own (selected as a click on its row does).
        const auto select = [&editor] (int i) {
            for (auto* r : descendants<PartRow> (editor))
                if (r->getComponentID() == "part.row." + juce::String (i) && r->onSelectPart)
                    r->onSelectPart ((std::size_t) i);
        };
        REQUIRE (proc.structure_.groupHead (1) != proc.structure_.groupHead (0));
        proc.setPartPowerEnd (1, 0.25f);
        select (1);
        CHECK (ed->selectedPart() == 1);
        CHECK (end->getValue() == Catch::Approx (25.0));
        select (0);
        CHECK (end->getValue() == Catch::Approx (-10.0));
    });
}

TEST_CASE ("setPartPowerEnd writes the link group's head, bounds the value, and leaves a locked part alone",
           "[processor][partpower][ramp]")
{
    Proc proc;
    const auto part = [] (dp::SectionKind kind, std::uint16_t bars) {
        dp::Part p;
        p.kind = kind;
        p.bars = bars;
        return p;
    };
    proc.structure_ = dp::SongStructure (
        { part (dp::SectionKind::Chorus, 4), part (dp::SectionKind::Verse, 2), part (dp::SectionKind::Chorus, 4) });
    proc.structure_.at (2)->linkedTo = 0;
    proc.setPartPowerEnd (2, 0.2f); // a linked part: its head's
    REQUIRE (proc.structure_.at (0)->powerOffsetEnd);
    CHECK (*proc.structure_.at (0)->powerOffsetEnd == Catch::Approx (0.2f));
    CHECK_FALSE (proc.structure_.at (2)->powerOffsetEnd);
    proc.setPartPowerEnd (0, 9.0f);
    CHECK (*proc.structure_.at (0)->powerOffsetEnd == Catch::Approx (0.5f));
    proc.setPartPowerEnd (0, 0.0f); // the same as its Part power: no ramp
    CHECK_FALSE (proc.structure_.at (0)->powerOffsetEnd);
    proc.structure_.at (1)->locked = true;
    proc.structure_.at (1)->frozen.resize (2);
    proc.setPartPowerEnd (1, 0.4f);
    CHECK_FALSE (proc.structure_.at (1)->powerOffsetEnd);
}

namespace
{
// A host playing 4/4 at 120 BPM from ppq 0.
struct FourFourHost : juce::AudioPlayHead
{
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (true);
        p.setPpqPosition (ppq);
        p.setBpm (120.0);
        p.setTimeSignature (TimeSignature{ 4, 4 });
        p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        return p;
    }
};

/**
 * Play two bars offline (a bounce: the worker never lags) and collect the note-on velocities sent.
 * @param power the Power, 0..1.
 * @param lo Power min, 0..1.
 * @param hi Power max, 0..1.
 * @return the velocities, in the order they were sent.
 */
std::vector<int> playedVelocities (float power, float lo, float hi)
{
    Proc proc;
    for (const auto& [id, v] : { std::pair{ "power", power }, { "powerMin", lo }, { "powerMax", hi } })
        proc.apvts.getParameter (id)->setValueNotifyingHost (proc.apvts.getParameterRange (id).convertTo0to1 (v));
    FourFourHost host;
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    proc.setPlayHead (&host);
    proc.setNonRealtime (true);
    proc.prepareToPlay (sr, block);
    juce::AudioBuffer<float> audio (std::max (1, proc.getTotalNumOutputChannels()), block);
    std::vector<int> out;
    while (host.ppq < 8.0)
    {
        juce::MidiBuffer midi;
        audio.clear();
        proc.processBlock (audio, midi);
        for (const auto m : midi)
            if (const auto msg = m.getMessage(); msg.isNoteOn()) out.push_back (msg.getVelocity());
        host.ppq += block * 120.0 / 60.0 / sr;
    }
    proc.releaseResources();
    return out;
}
} // namespace

TEST_CASE ("Velocity min and max are host parameters that reach what plays: the same notes, louder or softer",
           "[processor][powerbounds]")
{
    Proc proc;
    for (const char* id : { "powerMin", "powerMax" })
    {
        INFO (id);
        auto* p = dynamic_cast<juce::AudioParameterFloat*> (proc.apvts.getParameter (id));
        REQUIRE (p != nullptr); // automatable by the host, as Power is
        CHECK (p->isAutomatable());
        CHECK (p->getName (64).startsWith ("Velocity")); // the host's lane says what it does: the mixer's name
    }
    CHECK (proc.apvts.getRawParameterValue ("powerMin")->load() == Catch::Approx (0.0f)); // no bound by default
    CHECK (proc.apvts.getRawParameterValue ("powerMax")->load() == Catch::Approx (1.0f));

    const auto plain = playedVelocities (0.2f, 0.0f, 1.0f);
    const auto floored = playedVelocities (0.2f, 0.6f, 1.0f);
    REQUIRE (plain.size() > 10);
    CHECK (floored.size() == plain.size()); // the drummer plays the same notes
    long a = 0, b = 0;
    for (const int v : plain) a += v;
    for (const int v : floored) b += v;
    CHECK (b > a); // louder: never softer than at 60 %
    const auto capped = playedVelocities (0.9f, 0.0f, 0.4f);
    const auto loud = playedVelocities (0.9f, 0.0f, 1.0f);
    REQUIRE (capped.size() == loud.size());
    long c = 0, d = 0;
    for (const int v : loud) c += v;
    for (const int v : capped) d += v;
    CHECK (d < c); // softer: never louder than at 40 %
}

TEST_CASE ("Velocity min and max: two sliders in the mixer's master strip, named, keyboard-ready, with tooltips",
           "[ui][mixer][powerbounds]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        juce::Slider* power = nullptr;
        for (auto* s : descendants<juce::Slider> (editor))
            if (s->getTooltip().startsWith ("Power:")) power = s;
        REQUIRE (power != nullptr);
        auto* lo = sliderWithId (editor, "master.velocityMin");
        auto* hi = sliderWithId (editor, "master.velocityMax");
        REQUIRE (lo != nullptr);
        REQUIRE (hi != nullptr);
        CHECK (lo->getSliderStyle() != juce::Slider::TwoValueHorizontal); // one value each: JUCE reads both
        // In the mixer's master strip, not by the Power dial: a matter of sound, not of playing.
        const auto strips = descendants<dp::ui::MasterStrip> (editor);
        REQUIRE (strips.size() == 1);
        for (auto* s : { lo, hi })
        {
            CHECK (strips[0]->isParentOf (s));
            CHECK (s->getWantsKeyboardFocus()); // the arrows move it
            CHECK (s->getTooltip().isNotEmpty()); // what a screen reader says too
        }
        CHECK (hi->getX() > lo->getX());
        CHECK (lo->getTitle() == TRANS ("Velocity min"));
        CHECK (hi->getTitle() == TRANS ("Velocity max"));
        // No Min / Max left by the dial: the dial row is as before.
        juce::Slider* perc = nullptr;
        for (auto* s : descendants<juce::Slider> (editor))
            if (s->getTooltip().startsWith ("Percussion:")) perc = s;
        REQUIRE (perc != nullptr);
        CHECK (power->getWidth() == perc->getWidth());
        // Shown with the mixer, each with its caption, inside the strip.
        click (*buttonWithId (editor, "mode.mixer"));
        // Visible up to the editor (isShowing needs a window on screen, which this test has not).
        const auto shown = [&editor] (juce::Component* c) {
            for (; c != nullptr && c != &editor; c = c->getParentComponent())
                if (! c->isVisible()) return false;
            return c == &editor;
        };
        for (auto* s : { lo, hi })
        {
            CHECK (shown (s));
            CHECK (strips[0]->getLocalBounds().contains (
                strips[0]->getLocalArea (s->getParentComponent(), s->getBounds())));
        }
        for (const auto& name : { TRANS ("Velocity min"), TRANS ("Velocity max") })
        {
            bool found = false;
            for (auto* l : descendants<juce::Label> (*strips[0])) found = found || (l->getText() == name && shown (l));
            CHECK (found);
        }
        // Attached: the slider moves the host parameter, which a project or the host sets back.
        lo->setValue (0.3, juce::sendNotificationSync);
        CHECK (proc.apvts.getRawParameterValue ("powerMin")->load() == Catch::Approx (0.3f));
        hi->setValue (0.8, juce::sendNotificationSync);
        CHECK (proc.apvts.getRawParameterValue ("powerMax")->load() == Catch::Approx (0.8f));
        // "No effect" leaves the effects to the host; the velocities still follow these.
        auto* noEffect = buttonWithId (editor, "master.noEffect");
        REQUIRE (noEffect != nullptr);
        noEffect->setToggleState (true, juce::sendNotificationSync);
        CHECK (lo->isEnabled());
        CHECK (hi->isEnabled());
        noEffect->setToggleState (false, juce::sendNotificationSync);
    });
}

TEST_CASE ("snapshot: the mixer's master strip and its first cards in each theme (written only when asked)",
           "[ui][themes][snapshot][mixer]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (dir.isEmpty()) SKIP ("DP_UI_SNAPSHOT_DIR is not set");
    for (const char* themeName : { "Dark", "Aluminum", "Light" })
    {
        Proc proc;
        proc.themeName_ = themeName;
        auto* editor = proc.createEditorAndMakeActive();
        REQUIRE (editor != nullptr);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        click (*buttonWithId (*editor, "mode.mixer"));
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        auto* mixer = descendants<dp::ui::MixerPanel> (*editor).front();
        const auto area = editor->getLocalArea (mixer->getParentComponent(), mixer->getBounds());
        const auto img =
            editor->createComponentSnapshot (area.withHeight (juce::jmin (area.getHeight(), 260)), true, 1.5f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (juce::File (dir).getChildFile (juce::String ("mixer-") + themeName + ".png"));
        if (out.openedOk()) png.writeImageToStream (img, out);
        editor->removeFromDesktop();
        proc.editorBeingDeleted (editor);
        delete editor;
    }
}

TEST_CASE ("a linear slider's track is the theme's: seen on the panel, filled in the accent like a dial",
           "[ui][themes][contrast][powerbounds]")
{
    Proc proc;
    for (const auto& name : proc.themeNames())
    {
        INFO ("theme " << name);
        proc.themeName_ = name;
        const auto theme = proc.currentTheme();
        dp::theme::DpLookAndFeel lnf (theme);
        const auto panel = dp::theme::toColour (theme.panelBgRgba());
        const auto empty = lnf.findColour (juce::Slider::backgroundColourId);
        CHECK (dp::theme::contrastRatio (empty, panel) >= 3.0); // WCAG 1.4.11: the control is seen
        CHECK (empty == lnf.findColour (juce::Slider::rotarySliderOutlineColourId));
        CHECK (lnf.findColour (juce::Slider::trackColourId) == lnf.findColour (juce::Slider::rotarySliderFillColourId));
    }
}

TEST_CASE (
    "snapshot: the Part panel's tabs (their linear sliders) in a dark and a light theme (written only when asked)",
    "[ui][themes][snapshot]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (dir.isEmpty()) SKIP ("DP_UI_SNAPSHOT_DIR is not set");
    for (const char* themeName : { "Dark", "Light" })
    {
        Proc proc;
        proc.themeName_ = themeName;
        auto* editor = proc.createEditorAndMakeActive();
        REQUIRE (editor != nullptr);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        auto* tabs = descendants<juce::TabbedComponent> (*editor).front();
        for (int t = 0; t < tabs->getNumTabs(); ++t)
        {
            tabs->setCurrentTabIndex (t);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            const auto area = editor->getLocalArea (tabs->getParentComponent(), tabs->getBounds());
            const auto img =
                editor->createComponentSnapshot (area.withHeight (juce::jmin (area.getHeight(), 420)), true, 1.0f);
            juce::PNGImageFormat png;
            juce::FileOutputStream out (
                juce::File (dir).getChildFile (juce::String ("tab-") + themeName + "-" + juce::String (t) + ".png"));
            if (out.openedOk()) png.writeImageToStream (img, out);
        }
        editor->removeFromDesktop();
        proc.editorBeingDeleted (editor);
        delete editor;
    }
}

namespace
{
/** The component of `root` whose id is `id`, as a T (nullptr when absent or another type). */
template <typename T> T* withId (juce::Component& root, const juce::String& id)
{
    for (auto* c : descendants<T> (root))
        if (c->getComponentID() == id) return c;
    return nullptr;
}
} // namespace

TEST_CASE ("the choke groups window builds a group, sets its fade and self-cut, and deletes it", "[ui][kit][choke]")
{
    Proc proc;
    const auto groups = [&] {
        return proc.effectiveKit().chokeGroups;
    };
    int edits = 0;
    dp::ui::ChokeGroupsPanel panel (
        proc, [] (dp::Piece p) { return juce::String (std::string (dp::toString (p))); }, [&] { ++edits; });
    panel.setSize (560, 360);
    CHECK (withId<juce::Label> (panel, "choke.none") != nullptr); // no group yet: says what a group does

    panel.addGroupWith (dp::Piece::OpenHat);
    panel.setMember (0, dp::Piece::PedalHat, true);
    REQUIRE (groups().size() == 1);
    CHECK (groups()[0].pieces == std::vector<dp::Piece>{ dp::Piece::OpenHat, dp::Piece::PedalHat });
    CHECK (proc.kitModified());

    auto* fade = withId<juce::Slider> (panel, "choke.0.fade");
    auto* self = withId<juce::ToggleButton> (panel, "choke.0.self");
    auto* pads = withId<juce::Button> (panel, "choke.0.pads");
    REQUIRE (fade != nullptr);
    REQUIRE (self != nullptr);
    REQUIRE (pads != nullptr);
    CHECK (pads->getButtonText().contains ("OpenHat"));
    CHECK (pads->getButtonText().contains ("PedalHat"));

    auto* cutBy = withId<juce::Button> (panel, "choke.0.cutBy");
    REQUIRE (cutBy != nullptr);
    CHECK (cutBy->getButtonText().contains (TRANS ("Cut by: any pad of the group")));
    panel.setCutter (0, dp::Piece::ClosedHat, true);
    CHECK (groups()[0].cutBy == std::vector<dp::Piece>{ dp::Piece::ClosedHat });
    cutBy = withId<juce::Button> (panel, "choke.0.cutBy"); // the rows are made again
    REQUIRE (cutBy != nullptr);
    CHECK (cutBy->getButtonText().contains ("ClosedHat"));
    panel.setCutters (0, {});
    CHECK (groups()[0].cutBy.empty());
    CHECK (fade->getTooltip().isNotEmpty());
    CHECK (self->getTooltip().isNotEmpty());

    fade->setValue (40.0, juce::sendNotificationSync);
    CHECK (groups()[0].fadeMs == Catch::Approx (40.0f));
    self->setToggleState (true, juce::sendNotificationSync);
    CHECK (groups()[0].cutsItself);

    const auto outDir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
    if (outDir.isNotEmpty()) // the window as a user sees it, themed, for review
    {
        dp::theme::ThemedDialogContent shown (
            std::make_unique<dp::ui::ChokeGroupsPanel> (
                proc, [] (dp::Piece p) { return juce::String (std::string (dp::toString (p))); }, nullptr),
            proc.currentTheme());
        // On the dialog window's own background (the content paints none; launchAsync's window does).
        juce::Image img (juce::Image::ARGB, shown.getWidth(), shown.getHeight(), true);
        {
            juce::Graphics g (img);
            g.fillAll (dp::theme::toColour (proc.currentTheme().panelBgRgba()));
            g.drawImageAt (shown.createComponentSnapshot (shown.getLocalBounds(), true, 1.0f), 0, 0);
        }
        const auto file = juce::File (outDir).getChildFile ("choke-groups.png");
        juce::File (outDir).createDirectory();
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat png;
        CHECK ((out.openedOk() && png.writeImageToStream (img, out)));
    }

    auto* remove = withId<juce::Button> (panel, "choke.0.remove");
    REQUIRE (remove != nullptr);
    remove->triggerClick();
    pumpUntil ([&] { return groups().empty(); });
    CHECK (groups().empty());
    CHECK (edits >= 4);
}

TEST_CASE ("Global controls: a column per layer, each folds to a strip that keeps Mute, Solo and the link",
           "[ui][layers]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        using LayerId = Proc::LayerId;
        const auto byId = [&editor] (const juce::String& id) -> juce::Component* {
            for (auto* c : descendants<juce::Component> (editor))
                if (c->getComponentID() == id) return c;
            return nullptr;
        };
        const auto click = [] (juce::Component* c) {
            REQUIRE (c != nullptr);
            auto* b = dynamic_cast<juce::Button*> (c);
            REQUIRE (b != nullptr);
            b->triggerClick();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        };
        const auto snap = [&editor] (const juce::String& name) { // for review, when DP_UI_SNAPSHOT_DIR is set
            const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {});
            if (dir.isEmpty()) return;
            juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
            const auto img = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
            juce::File (dir).createDirectory();
            const auto file = juce::File (dir).getChildFile ("layers-" + name + ".png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat png;
            CHECK ((out.openedOk() && png.writeImageToStream (img, out)));
        };
        auto* drumsMute = byId ("drums.mute");
        auto* percFold = byId ("perc.fold");
        REQUIRE (drumsMute != nullptr);
        REQUIRE (percFold != nullptr);
        auto* percColumn = percFold->getParentComponent()->getParentComponent();
        // A new project: the drums take the width, the percussion is a strip with "+" and no player.
        CHECK (percColumn->getWidth() <= 44);
        CHECK (byId ("perc.add")->isVisible());
        CHECK_FALSE (byId ("perc.mute")->isVisible());
        snap ("1-new");
        auto* accents = dynamic_cast<juce::Slider*> (byId ("perc.accents"));
        REQUIRE (accents != nullptr);
        CHECK (accents->getValue() == Catch::Approx (1.0)); // as written, like the drums'
        // The percussion's dials in its own colour, the theme's percussion accent.
        auto* density = dynamic_cast<juce::Slider*> (byId ("perc.density"));
        REQUIRE (density != nullptr);
        INFO (density->findColour (juce::Slider::rotarySliderFillColourId).toDisplayString (true)
              << " vs " << dp::theme::toColour (proc.currentTheme().percussionAccentRgba()).toDisplayString (true));
        CHECK (density->findColour (juce::Slider::rotarySliderFillColourId)
               == dp::theme::toColour (proc.currentTheme().percussionAccentRgba()));

        // A percussionist: its strip keeps M, S and the link; opened, the two columns share the width.
        auto* player = dynamic_cast<juce::ComboBox*> (byId ("perc.persona"));
        REQUIRE (player != nullptr);
        int teo = 0;
        for (int i = 0; i < player->getNumItems(); ++i)
            if (player->getItemText (i).startsWith ("Teo")) teo = player->getItemId (i);
        REQUIRE (teo > 0);
        player->setSelectedId (teo, juce::sendNotificationSync);
        REQUIRE (proc.hasLayer (LayerId::Percussion));
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150); // the editor's timer
        CHECK (byId ("perc.mute")->isVisible());
        CHECK (byId ("perc.link")->isVisible());
        click (percFold);
        CHECK (proc.percOpen_);
        const int half = percColumn->getWidth();
        CHECK (half > 300);
        CHECK (half < editor.getWidth() / 2 + 10);
        snap ("2-both");

        // The pads show the edited layer: Perc shows the percussion's kit, Drums the drums' again.
        const auto lit = [&byId] (const char* id) {
            auto* b = dynamic_cast<juce::Button*> (byId (id));
            return b != nullptr && b->getToggleState();
        };
        click (byId ("pads.perc"));
        CHECK (proc.editedLayer() == LayerId::Percussion);
        CHECK (proc.effectiveKit().id == proc.layer (LayerId::Percussion).baseKit_.id);
        CHECK (lit ("pads.perc")); // one of the two lit, never both
        CHECK_FALSE (lit ("pads.drums"));
        CHECK (lit ("dock.perc"));
        CHECK_FALSE (lit ("dock.drums"));
        click (byId ("pads.drums"));
        CHECK (proc.editedLayer() == LayerId::Drums);
        CHECK (lit ("pads.drums"));
        CHECK_FALSE (lit ("pads.perc"));
        CHECK (lit ("dock.drums"));
        CHECK_FALSE (lit ("dock.perc"));

        // Two layers, pads or mixer, wide or at the narrowest: no control of the pads' title bar or of
        // the bar under it on another, each inside the editor.
        const auto laidOut = [&] (int expected) {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            juce::Array<juce::Component*> shown;
            for (const auto* id : { "pads.rhythm", "kit.edit", "mode.pads", "mode.mixer", "pads.showPercussion",
                                    "pads.drums", "pads.perc", "mixer.resetAll", "mixer.outputs", "mixer.internalSound",
                                    "mixer.midiOnly" }) // the last two: one or the other
                if (auto* c = byId (id); c != nullptr && c->isVisible()) shown.add (c);
            CHECK (shown.size() == expected);
            for (int i = 0; i < shown.size(); ++i)
            {
                INFO (shown[i]->getComponentID() << " " << shown[i]->getBounds().toString());
                CHECK (shown[i]->getRight() <= editor.getWidth());
                for (int j = i + 1; j < shown.size(); ++j)
                {
                    INFO (shown[j]->getComponentID() << " " << shown[j]->getBounds().toString());
                    CHECK_FALSE (shown[i]->getBounds().intersects (shown[j]->getBounds()));
                }
            }
        };
        const int wide = editor.getWidth();
        laidOut (7);
        click (byId ("mode.mixer"));
        CHECK (lit ("mode.mixer"));
        CHECK_FALSE (lit ("mode.pads"));
        laidOut (10);
        editor.setSize (640, editor.getHeight());
        laidOut (10);
        click (byId ("mode.pads"));
        CHECK (lit ("mode.pads"));
        CHECK_FALSE (lit ("mode.mixer"));
        laidOut (7);
        editor.setSize (wide, editor.getHeight());

        // A part's PERC dot: its percussion settings in the tabs.
        REQUIRE (byId ("part.perc.1") != nullptr);
        CHECK (byId ("part.perc.1")->isVisible());
        click (byId ("part.perc.1"));
        CHECK (proc.editedLayer() == LayerId::Percussion);
        click (byId ("dock.drums"));
        CHECK (proc.editedLayer() == LayerId::Drums);

        // The Part setup tab: whether the percussion plays in the selected part (the one the dot chose).
        click (byId ("part.percPlays"));
        CHECK_FALSE (proc.structure_.parts()[1].percussion.plays);

        click (drumsMute);
        CHECK (proc.layerMuted (LayerId::Drums));
        click (byId ("perc.link"));
        CHECK_FALSE (proc.powerLinked());

        // The drums folded: the percussion takes the width; folding it too folds Global controls.
        click (byId ("drums.fold"));
        CHECK_FALSE (proc.drumsOpen_);
        CHECK (percColumn->getWidth() > half);
        snap ("3-drumsfold");
        click (percFold);
        CHECK_FALSE (proc.sectionsOpen_[0]);
        CHECK (proc.percOpen_); // it opens again with Global controls
    });
}

TEST_CASE ("the Outputs window shows each output in use, moves a pad, unfolds an output's effects", "[ui][outputs]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        using L = DrumPersonaProcessor::LayerId;
        click (*buttonWithId (editor, "mode.mixer"));
        auto* out = withId<juce::ComboBox> (editor, "mix." + juce::String ((int) dp::Piece::Snare) + ".out");
        REQUIRE (out != nullptr);
        CHECK (out->getSelectedId() == 1); // every pad on output 1 by default
        click (*buttonWithId (editor, "mixer.outputs"));
        REQUIRE (ed->outputsWindow() != nullptr);
        CHECK (ed->outputsWindow()->isVisible());
        auto& panel = ed->outputsWindow()->panel();
        CHECK (panel.rowFor (0) != nullptr);
        CHECK (panel.rowFor (1) == nullptr);

        proc.setLayerLayout (L::Drums, "y0jjasd1"); // Acoustic studio: kick, snare, toms... apart
        panel.rebuild();
        CHECK (panel.rowFor (proc.padRoute (L::Drums, dp::Piece::Snare).output) != nullptr);
        panel.movePad (L::Drums, dp::Piece::Snare, 13);
        CHECK (proc.padRoute (L::Drums, dp::Piece::Snare).output == 13);
        CHECK (panel.rowFor (13) != nullptr);
        CHECK (out->getSelectedId() == 14); // the card follows
        CHECK (proc.layoutModified (L::Drums));

        click (*buttonWithId (panel, "outputs.14.fold"));
        auto* compressor = withId<juce::Slider> (panel, "outputs.14.compressor");
        REQUIRE (compressor != nullptr);
        CHECK (compressor->isShowing());
        compressor->setValue (0.5, juce::sendNotificationSync);
        REQUIRE (dp::layoutOutput (proc.layerLayout (L::Drums), 14) != nullptr);
        CHECK (dp::layoutOutput (proc.layerLayout (L::Drums), 14)->compressor == Catch::Approx (0.5f));
        CHECK (compressor->isShowing()); // no rebuild under the hand
        // Its pads' send to its reverb: the cards' Rev (0 by default: the reverb silent).
        auto* send = withId<juce::Slider> (panel, "outputs.14.send");
        REQUIRE (send != nullptr);
        CHECK (send->getValue() == Catch::Approx (0.0));
        send->setValue (0.8, juce::sendNotificationSync);
        CHECK (proc.padMix().pads[(std::size_t) dp::Piece::Snare].reverbSend == Catch::Approx (0.8f));

        // Laid out: each row's controls inside it, its chips left of its fader, the detail under it.
        for (int o = 0; o < dp::kNumOutputs; ++o)
            if (auto* row = panel.rowFor (o))
            {
                const auto* volume = withId<juce::Slider> (*row, "outputs." + juce::String (o + 1) + ".volume");
                REQUIRE (volume != nullptr);
                for (auto* c : row->getChildren())
                {
                    CHECK (row->getLocalBounds().contains (c->getBounds()));
                    if (c->getComponentID().startsWith ("outputs.chip.")) CHECK (c->getRight() <= volume->getX());
                }
            }
        CHECK (compressor->getParentComponent()->getY() >= panel.rowFor (13)->getBottom());

        auto* mixAll = withId<juce::ToggleButton> (panel, "outputs.mixAll");
        REQUIRE (mixAll != nullptr);
        CHECK (mixAll->getToggleState());
        click (*mixAll);
        CHECK_FALSE (proc.mixAllToOne());

        // The layout's shared room, set from the window: on, then returning on output 6.
        auto* sharedOn = withId<juce::ToggleButton> (panel, "outputs.drums.shared");
        auto* sharedOut = withId<juce::ComboBox> (panel, "outputs.drums.sharedOut");
        REQUIRE (sharedOn != nullptr);
        REQUIRE (sharedOut != nullptr);
        if (sharedOn->getToggleState()) click (*sharedOn); // the shipped layout may have one: start without
        CHECK_FALSE (proc.layerLayout (L::Drums).shared.has_value());
        CHECK_FALSE (sharedOut->isEnabled());
        click (*sharedOn);
        REQUIRE (proc.layerLayout (L::Drums).shared.has_value());
        CHECK (sharedOut->isEnabled());
        sharedOut->setSelectedId (6, juce::sendNotificationSync);
        CHECK (dp::absoluteOutput (proc.layerLayout (L::Drums).shared->output, proc.firstOutput (L::Drums)) == 5);

        // An empty output added (the free line's menu), then removed (its row's menu).
        REQUIRE (panel.rowFor (11) == nullptr);
        panel.addOutput (11);
        CHECK (panel.rowFor (11) != nullptr);
        CHECK (panel.removable (11));
        panel.removeOutput (11);
        CHECK (panel.rowFor (11) == nullptr);

        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("DP_UI_SNAPSHOT_DIR", {}); dir.isNotEmpty())
        {
            click (*buttonWithId (panel, "outputs.2.fold"));
            juce::File (dir).createDirectory();
            juce::PNGImageFormat png;
            juce::FileOutputStream os (juce::File (dir).getChildFile ("outputs.png"));
            os.setPosition (0);
            os.truncate();
            png.writeImageToStream (panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f), os);
        }
        ed->outputsWindow()->closeButtonPressed();
    });
}

TEST_CASE ("the Outputs window keeps working after the song's mood changes", "[ui][outputs]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        using L = DrumPersonaProcessor::LayerId;
        proc.setPersona ("x6kjqsyp"); // Boris
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        click (*buttonWithId (editor, "mode.mixer"));
        click (*buttonWithId (editor, "mixer.outputs"));
        REQUIRE (ed->outputsWindow() != nullptr);
        auto& panel = ed->outputsWindow()->panel();
        click (*buttonWithId (panel, "outputs.1.fold"));
        auto* mood = withId<juce::ComboBox> (editor, "mood.song");
        REQUIRE (mood != nullptr);
        REQUIRE (mood->getNumItems() > 2);
        mood->setSelectedItemIndex (mood->getNumItems() - 1, juce::sendNotificationSync); // a mood
        juce::MessageManager::getInstance()->runDispatchLoopUntil (800);
        mood->setSelectedItemIndex (0, juce::sendNotificationSync); // back to normal
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1500); // the window's timer, a few times
        // Playing, the percussion muted: nothing changes, so the rows are never rebuilt under the hand.
        proc.setLayerMuted (L::Percussion, true);
        proc.prepareToPlay (48000.0, 512);
        FourFourHost host;
        proc.setPlayHead (&host);
        const int before = panel.rebuilds();
        for (int i = 0; i < 60; ++i)
        {
            juce::AudioBuffer<float> audio (2, 512);
            juce::MidiBuffer midi;
            proc.processBlock (audio, midi);
            host.ppq += 512.0 / 24000.0;
            juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
        }
        CHECK (proc.playing_.load());
        CHECK (panel.rebuilds() == before);

        // A real drag on Reverb level, through the window's peer, while the host plays.
        {
            auto* win = ed->outputsWindow();
            auto* slider = withId<juce::Slider> (panel, "outputs.1.level");
            REQUIRE (slider != nullptr);
            win->toFront (true);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
            const auto track = slider->getLocalBounds().withTrimmedRight (slider->getTextBoxWidth() + 4);
            const auto from = win->getLocalPoint (slider, track.getCentre().withX (track.getX() + 6));
            const auto to = win->getLocalPoint (slider, track.getCentre().withX (track.getRight() - 6));
            auto* peer = win->getPeer();
            REQUIRE (peer != nullptr);
            const bool placed = placeForInjection (*win, from);
            if (placed)
            {
                const auto start = slider->getValue();
                const auto t = juce::Time::currentTimeMillis();
                const auto send = [peer] (juce::Point<int> p, juce::ModifierKeys m, juce::int64 at) {
                    peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, p.toFloat(), m, 0.0f, 0.0f,
                                            at);
                };
                send (from, {}, t);
                send (from, juce::ModifierKeys::leftButtonModifier, t + 10);
                for (int i = 1; i <= 10; ++i)
                {
                    juce::AudioBuffer<float> audio (2, 512);
                    juce::MidiBuffer midi;
                    proc.processBlock (audio, midi);
                    host.ppq += 512.0 / 24000.0;
                    send (from + (to - from) * i / 10, juce::ModifierKeys::leftButtonModifier, t + 10 + i * 30);
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
                }
                send (to, {}, t + 400);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
                INFO ("from " << start << " to " << slider->getValue());
                CHECK (slider->getValue() > start + 0.3);
            }
        }
        auto* level = withId<juce::Slider> (panel, "outputs.1.level");
        REQUIRE (level != nullptr);
        CHECK (level->isShowing()); // still unfolded
        CHECK (level->isEnabled());
        level->setValue (0.7, juce::sendNotificationSync);
        REQUIRE (dp::layoutOutput (proc.layerLayout (L::Drums), 1) != nullptr);
        CHECK (dp::layoutOutput (proc.layerLayout (L::Drums), 1)->reverbLevel == Catch::Approx (0.7f));
        proc.setPlayHead (nullptr);
        ed->outputsWindow()->closeButtonPressed();
    });
}

TEST_CASE ("muting a percussion output in the Outputs window leaves the window working", "[ui][outputs]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        auto* ed = dynamic_cast<DrumPersonaEditor*> (&editor);
        REQUIRE (ed != nullptr);
        using L = DrumPersonaProcessor::LayerId;
        proc.setLayerPersona (L::Percussion, "yyt5qm2s"); // Teo
        proc.setLayerKit (L::Percussion, "zfq1qh92");
        REQUIRE (proc.hasLayer (L::Percussion));
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        click (*buttonWithId (editor, "mode.mixer"));
        click (*buttonWithId (editor, "mixer.outputs"));
        auto& panel = ed->outputsWindow()->panel();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        REQUIRE (panel.rowFor (8) != nullptr); // the percussion's output 9
        auto* mute = buttonWithId (panel, "outputs.9.mute");
        REQUIRE (mute != nullptr);
        click (*mute);
        CHECK (proc.outputMuted (8));
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1000);
        mute = buttonWithId (panel, "outputs.9.mute");
        REQUIRE (mute != nullptr);
        CHECK (mute->getToggleState());
        CHECK (mute->isEnabled());
        click (*mute);
        CHECK_FALSE (proc.outputMuted (8));
        click (*buttonWithId (panel, "outputs.1.fold"));
        auto* level = withId<juce::Slider> (panel, "outputs.1.level");
        REQUIRE (level != nullptr);
        CHECK (level->isShowing());
        ed->outputsWindow()->closeButtonPressed();
    });
}

TEST_CASE ("a click anywhere in the drums' column makes the drums the edited layer again", "[ui][layers]")
{
    withEditor ([] (Proc& proc, juce::AudioProcessorEditor& editor) {
        using L = DrumPersonaProcessor::LayerId;
        proc.setLayerPersona (L::Percussion, "yyt5qm2s"); // Teo
        proc.setLayerKit (L::Percussion, "zfq1qh92");
        proc.percOpen_ = true;
        editor.resized();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        click (*buttonWithId (editor, "pads.perc"));
        REQUIRE (proc.editedLayer() == L::Percussion);
        // The Mood label of the drums (no control of its own), through the window's peer as a real click.
        auto* mood = withId<juce::ComboBox> (editor, "mood.song");
        REQUIRE (mood != nullptr);
        editor.setVisible (true);
        editor.addToDesktop (0);
        editor.toFront (true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        const auto at = editor.getLocalPoint (mood, juce::Point<int> (4, -8));
        REQUIRE (editor.getPeer() != nullptr);
        if (! placeForInjection (editor, at)) SKIP ("this desktop cannot take an injected click right now");
        const auto t = juce::Time::currentTimeMillis();
        for (auto [m, dt] : { std::pair{ juce::ModifierKeys(), 0 },
                              { juce::ModifierKeys::leftButtonModifier, 10 },
                              { juce::ModifierKeys(), 40 } })
            editor.getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at.toFloat(), m, 0.0f,
                                                0.0f, t + dt);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        CHECK (proc.editedLayer() == L::Drums);
        editor.removeFromDesktop();
    });
}

TEST_CASE ("the Bar Lab button opens the Bar Lab in its own window", "[ui][barlab]")
{
    withEditor ([] (Proc&, juce::AudioProcessorEditor& editor) {
        juce::Button* open = nullptr;
        for (auto* b : descendants<juce::Button> (editor))
            if (b->getComponentID() == "parts.barLab") open = b;
        REQUIRE (open != nullptr);
        CHECK (open->isVisible());
        open->triggerClick();
        REQUIRE (pumpUntil ([] {
            for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
                if (juce::Desktop::getInstance().getComponent (i)->getName() == TRANS ("Bar Lab")) return true;
            return false;
        }));
    });
}
