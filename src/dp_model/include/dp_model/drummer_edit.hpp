// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Drummer editor model: build a NEW drummer by cloning an existing one,
// renaming it, giving it a fresh private id, and optionally borrowing another
// drummer's per-section habits and/or per-type personality elements wholesale.
// UI-free and fully testable; the editor UI calls these. The new id is a
// generated short UUID (ids are private, never derived from the name).

#include "dp_model/def.hpp"

#include <map>
#include <string>

namespace dp
{

// A fresh private asset id: 8 chars, Crockford base32 (no i/l/o/u), lowercase.
// Random -- unique across users so shared asset files never collide.
std::string shortUuid();

// The TYPE of a persona element, a stable key for the per-type personality mix
// (there is at most one element of each type per persona across the library).
enum class ElementKind
{
    Feel,
    LeadHand,
    Reduction,
    GhostLayer,
    Rudiment,
    TomPattern,
    AutoCrossStick,
    AutoRimshot,
    Redirection,
    Bias,
    TomRedirect,
    Flam,
    Accent,
    Linear,
    Cycle,
    Pulse,
    Cross
};

// Every element type, in display order, with a human label.
const std::vector<std::pair<ElementKind, const char*>>& elementKindsInOrder();

// Classify a persona element by its type.
ElementKind elementKind (const PersonaElement&) noexcept;

// Build a new drummer from `base`: clone it, set name/desc + a fresh uuid, then
// mix in borrowed habits.
// - borrowSections: SectionKind -> donor persona whose mood for that section is
//   copied in (a donor with no mood for it clears the base's).
// - borrowElements: ElementKind -> donor persona whose element OF THAT TYPE
//   replaces the base's (e.g. Quest's Feel + Kai's Lead hand on one drummer).
// A key absent from a map keeps the base's own.
PersonaDef makeDrummer (const PersonaDef& base, const std::string& newName, const std::string& newMenuDesc,
                        const std::map<SectionKind, PersonaDef>& borrowSections,
                        const std::map<ElementKind, PersonaDef>& borrowElements);

} // namespace dp
