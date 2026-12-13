// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// How a setting reads on screen. The model keeps fractions (0..1, a density
// multiplier 0..2); people read whole numbers, so a slider shows its value x 100
// -- 0 to 100, or 0 to 200 for a multiplier -- and takes a typed number the same
// way ("42" sets 0.42). The files on disk keep their fractions.

#include <juce_gui_basics/juce_gui_basics.h>

namespace dp::ui
{
/**
 * Show a fractional slider as a whole number (value x 100).
 * @param s the slider (its range stays in model units).
 * @param suffix appended to the number, e.g. "%" for a multiplier (100% = as written).
 */
inline void hundredsReadout (juce::Slider& s, const juce::String& suffix = {})
{
    s.textFromValueFunction = [suffix] (double v) {
        return juce::String (juce::roundToInt (v * 100.0)) + suffix;
    };
    s.valueFromTextFunction = [] (const juce::String& t) {
        return t.retainCharacters ("-0123456789.").getDoubleValue() / 100.0;
    };
    s.updateText(); // the box was written by setRange, before the formatter
}

/**
 * A fraction as people read it, for text (the drummer's habits list).
 * @param v the model value (0..1).
 * @return the whole number, value x 100.
 */
inline juce::String hundreds (float v) { return juce::String (juce::roundToInt (v * 100.0f)); }
} // namespace dp::ui
