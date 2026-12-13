// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include "Localisation.h"
#include "dp_model/kit_edit.hpp" // kKitSubGroupSeparator
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <utility>
#include <vector>

namespace dp::ui
{
/**
 * Fill a picker with one sub-menu per group; item ids are 1-based indices into
 * idTable, labels come from `label` (the private asset id is never shown). A title
 * "Parent" + dp::kKitSubGroupSeparator + "Child" makes a sub-menu inside the sub-menu:
 * consecutive groups of the same parent share it (the kits of each SoundFont file).
 * @param box the picker.
 * @param idTable out: item id - 1 -> asset id.
 * @param groups (section title, ids in display order); the title is translated here (a
 *        sub-group's own name is not: it is a file's).
 * @param current id to select, if present.
 * @param label id -> displayed label.
 * @param extra called with each group's title and sub-menu once its entries are in, to add
 *        items that are not entries (their own ids, outside idTable's range).
 */
inline void fillGroupedPicker (juce::ComboBox& box, juce::StringArray& idTable,
                               const std::vector<std::pair<juce::String, juce::StringArray>>& groups,
                               const juce::String& current,
                               const std::function<juce::String (const juce::String&)>& label,
                               const std::function<void (const juce::String&, juce::PopupMenu&)>& extra = {})
{
    idTable.clear();
    auto* root = box.getRootMenu();
    root->clear();
    int selId = 0;
    juce::String openParent;
    juce::PopupMenu parentMenu;
    const auto closeParent = [&] {
        if (openParent.isNotEmpty()) root->addSubMenu (TRANS (openParent), parentMenu);
        openParent.clear();
        parentMenu = {};
    };
    const juce::String sep (dp::kKitSubGroupSeparator);
    for (const auto& [section, ids] : groups)
    {
        juce::PopupMenu sub;
        for (const auto& id : ids)
        {
            idTable.add (id);
            const int itemId = idTable.size();
            sub.addItem (itemId, label (id));
            if (id == current) selId = itemId;
        }
        if (extra) extra (section, sub); // the caller's own items after the group's (a kit to install)
        if (section.contains (sep))
        {
            const auto parent = section.upToFirstOccurrenceOf (sep, false, false);
            if (parent != openParent)
            {
                closeParent();
                openParent = parent;
            }
            parentMenu.addSubMenu (section.fromFirstOccurrenceOf (sep, false, false), sub);
            continue;
        }
        closeParent();
        root->addSubMenu (TRANS (section), sub);
    }
    closeParent();
    if (selId > 0) box.setSelectedId (selId, juce::dontSendNotification);
}
} // namespace dp::ui
