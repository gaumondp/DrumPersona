// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/def.hpp"

namespace dp
{

std::string_view toString (KitKind k) noexcept
{
    switch (k)
    {
        case KitKind::DrumPerc:       return "DrumPerc";
        case KitKind::DrumOnly:       return "DrumOnly";
        case KitKind::PercussionOnly: return "PercussionOnly";
    }
    return {};
}

std::optional<KitKind> kitKindFromString (std::string_view s) noexcept
{
    if (s == "DrumPerc") return KitKind::DrumPerc;
    if (s == "DrumOnly") return KitKind::DrumOnly;
    if (s == "PercussionOnly") return KitKind::PercussionOnly;
    return std::nullopt;
}

} // namespace dp
