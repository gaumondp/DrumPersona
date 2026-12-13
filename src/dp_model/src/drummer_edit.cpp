// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/drummer_edit.hpp"

#include "dp_model/io.hpp"

#include <algorithm>

#include <random>
#include <set>

namespace dp
{

std::string shortUuid()
{
    static constexpr char kAlphabet[] = "0123456789abcdefghjkmnpqrstvwxyz"; // Crockford, lowercased
    // thread_local generator seeded once from a real entropy source.
    static thread_local std::mt19937 rng{ std::random_device{}() };
    std::uniform_int_distribution<int> pick (0, 31);
    std::string out (8, '0');
    for (char& c : out) c = kAlphabet[pick (rng)];
    return out;
}

const std::vector<std::pair<ElementKind, const char*>>& elementKindsInOrder()
{
    static const std::vector<std::pair<ElementKind, const char*>> all = {
        { ElementKind::Feel, "Feel" },
        { ElementKind::LeadHand, "Lead hand" },
        { ElementKind::Reduction, "Reduction" },
        { ElementKind::GhostLayer, "Snare ghost notes" },
        { ElementKind::Rudiment, "Rudiment" },
        { ElementKind::TomPattern, "Tom pattern" },
        { ElementKind::AutoCrossStick, "Auto Cross-Stick" },
        { ElementKind::AutoRimshot, "Auto Rimshot" },
        { ElementKind::Redirection, "Redirection" },
        { ElementKind::TomRedirect, "Hat/Snare on Tom" },
        { ElementKind::Flam, "Flamming" },
        { ElementKind::Accent, "Accents" },
        { ElementKind::Linear, "Linear" },
        { ElementKind::Cycle, "Cycle" },
        { ElementKind::Bias, "Zone" }, // user-facing label; internal type stays BiasElement
        { ElementKind::Pulse, "Pulse" },
        { ElementKind::Cross, "Cross rhythm" },
    };
    return all;
}

ElementKind elementKind (const PersonaElement& e) noexcept
{
    if (std::holds_alternative<FeelElement> (e)) return ElementKind::Feel;
    if (std::holds_alternative<LeadHandElement> (e)) return ElementKind::LeadHand;
    if (std::holds_alternative<ReductionElement> (e)) return ElementKind::Reduction;
    if (std::holds_alternative<GhostLayerElement> (e)) return ElementKind::GhostLayer;
    if (std::holds_alternative<RudimentElement> (e)) return ElementKind::Rudiment;
    if (std::holds_alternative<TomPatternElement> (e)) return ElementKind::TomPattern;
    if (std::holds_alternative<AutoCrossStickElement> (e)) return ElementKind::AutoCrossStick;
    if (std::holds_alternative<AutoRimshotElement> (e)) return ElementKind::AutoRimshot;
    if (std::holds_alternative<RedirectionElement> (e)) return ElementKind::Redirection;
    if (std::holds_alternative<TomRedirectElement> (e)) return ElementKind::TomRedirect;
    if (std::holds_alternative<FlamElement> (e)) return ElementKind::Flam;
    if (std::holds_alternative<AccentElement> (e)) return ElementKind::Accent;
    if (std::holds_alternative<LinearElement> (e)) return ElementKind::Linear;
    if (std::holds_alternative<CycleElement> (e)) return ElementKind::Cycle;
    if (std::holds_alternative<PulseElement> (e)) return ElementKind::Pulse;
    if (std::holds_alternative<CrossElement> (e)) return ElementKind::Cross;
    return ElementKind::Bias;
}

static std::string trimmed (const std::string& s)
{
    const auto b = s.find_first_not_of (" \t\n\r");
    if (b == std::string::npos) return {};
    const auto e = s.find_last_not_of (" \t\n\r");
    return s.substr (b, e - b + 1);
}

PersonaDef makeDrummer (const PersonaDef& base, const std::string& newName, const std::string& newMenuDesc,
                        const std::map<SectionKind, PersonaDef>& borrowSections,
                        const std::map<ElementKind, PersonaDef>& borrowElements)
{
    PersonaDef p = base;
    p.id = shortUuid();                 // fresh private id (not derived from name)
    p.displayName = trimmed (newName);
    p.menuDesc = trimmed (newMenuDesc);
    p.category = Category::Custom;       // a user-made drummer

    // Per-section habits mix: take the donor's mood for that section, or clear
    // ours if the donor plays it as it plays everywhere.
    for (const auto& [section, donor] : borrowSections)
    {
        p.moods.erase (
            std::remove_if (p.moods.begin(), p.moods.end(), [s = section] (const Mood& m) { return m.section == s; }),
            p.moods.end());
        if (const Mood* m = sectionMood (donor, section))
        {
            Mood copy = *m;
            if (findMood (p, copy.id) != nullptr) copy.id = shortUuid(); // ids stay unique in one drummer
            p.moods.push_back (std::move (copy));
        }
    }

    // Per-type personality mix: drop the base's element of each borrowed type,
    // then append the donor's element of that type (if it has one). Untouched
    // base elements stay first, borrowed ones are appended.
    if (! borrowElements.empty())
    {
        std::set<ElementKind> borrowed;
        for (const auto& [k, _] : borrowElements) borrowed.insert (k);

        std::vector<Element> kept;
        for (const auto& el : p.personality)
            if (borrowed.find (elementKind (el.element)) == borrowed.end()) kept.push_back (el);

        for (const auto& [kind, donor] : borrowElements)
            for (const auto& el : donor.personality)
                if (elementKind (el.element) == kind)
                {
                    kept.push_back (el);
                    break;
                }

        p.personality = std::move (kept);
    }

    return p;
}

} // namespace dp
