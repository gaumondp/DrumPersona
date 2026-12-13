// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Every value control of the editor (dial, fader, stepper) is a ValueSlider: the mouse wheel
// scrolls the panel under the pointer, so moving through a list never changes a value on the
// way. The wheel adjusts the value only with Cmd held (Ctrl on Windows: JUCE's command
// modifier). A drag, the arrow keys and the text box set it as on any juce::Slider.
class ValueSlider : public juce::Slider
{
public:
    using juce::Slider::Slider;

    /**
     * The wheel: Cmd/Ctrl + wheel sets the value (juce::Slider's own wheel step), the bare wheel
     * goes to the parent (Component::mouseWheelMove), which scrolls its viewport.
     * @param e the wheel event.
     * @param wheel how far it turned.
     */
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (e.mods.isCommandDown())
            juce::Slider::mouseWheelMove (e, wheel);
        else
            // NOLINTNEXTLINE(bugprone-parent-virtual-call): past Slider's own wheel, on purpose
            juce::Component::mouseWheelMove (e, wheel);
    }

    /**
     * The control's tip, with the wheel gesture after it (a control with no tip stays without).
     * @return the tip.
     */
    juce::String getTooltip() override
    {
        const auto tip = juce::Slider::getTooltip();
        return tip.isEmpty() ? tip : tip + "\n" + wheelHint();
    }

    /** @return the wheel gesture, as the tip says it on this platform. */
    static juce::String wheelHint()
    {
#if JUCE_MAC
        return TRANS ("Cmd + wheel: adjust");
#else
        return TRANS ("Ctrl + wheel: adjust");
#endif
    }
};
