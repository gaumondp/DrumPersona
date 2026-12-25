// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <string>

namespace dp::theme
{

/**
 * The textures a theme can name (`<Surface id="..."/>`). A texture is one grey, tileable, square
 * picture. The library finds it by its id, first as `<id>.png`, `.jpg` or `.jpeg` in the user's
 * `themes/surfaces` folder, then among the pictures shipped inside the plug-in, and keeps it as a
 * "relief": white or black at an alpha, so that painting it over a colour lightens and darkens
 * that colour around its own average (see dp_model/surface.hpp).
 *
 * Message thread only (a paint, a theme change). A picture that cannot be used (missing, not a
 * picture, not square, under 64 or over 2048 pixels, a user file over 4 MB) gives an invalid
 * image, and the surface it was meant for is simply flat.
 */
class SurfaceLibrary : public juce::DeletedAtShutdown
{
public:
    SurfaceLibrary() = default;
    ~SurfaceLibrary() override { clearSingletonInstance(); }

    /** The side, in logical pixels, a texture is laid down at (a 1024 px picture is sharp at 2x). */
    static constexpr int kLogicalSize = 512;

    /** @return the one library (made on first use, deleted with the message manager). */
    static SurfaceLibrary& get() { return *getInstance(); }

    JUCE_DECLARE_SINGLETON (SurfaceLibrary, false)

    /**
     * Where the user's own textures are. Forgets what was loaded, so a picture the user has just
     * added or changed is read again.
     * @param folder the `themes/surfaces` folder (it need not exist), or an empty File for none.
     */
    void setUserFolder (const juce::File& folder);

    /**
     * @param id a texture id (dp::isSurfaceId).
     * @return the texture's relief, or an invalid image when there is none or it is unusable.
     */
    const juce::Image& relief (const std::string& id);

private:
    juce::Image load (const std::string& id) const;

    juce::File user_;
    std::map<std::string, juce::Image> cache_;
};

} // namespace dp::theme
