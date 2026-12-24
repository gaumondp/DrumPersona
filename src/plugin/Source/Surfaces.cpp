// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "Surfaces.h"

#include "DrumPersonaSurfaces.h"
#include "dp_model/surface.hpp"
#include "dp_model/theme.hpp"

namespace dp::theme
{
namespace
{
constexpr int kMinSide = 64;
constexpr int kMaxSide = 2048;
constexpr juce::int64 kMaxUserBytes = 4 * 1024 * 1024;

/**
 * The relief of a decoded picture.
 * @param picture any picture; its brightness is the texture.
 * @return the relief, or an invalid image when the picture is not a usable texture.
 */
juce::Image reliefOf (const juce::Image& picture)
{
    const int w = picture.getWidth(), h = picture.getHeight();
    if (! picture.isValid() || w != h || w < kMinSide || w > kMaxSide) return {};
    std::vector<std::uint8_t> grey ((std::size_t) w * (std::size_t) h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const auto c = picture.getPixelAt (x, y);
            grey[(std::size_t) y * (std::size_t) w + (std::size_t) x] =
                (std::uint8_t) juce::roundToInt (0.299f * c.getRed() + 0.587f * c.getGreen() + 0.114f * c.getBlue());
        }
    const auto signedAlpha = dp::reliefFromGrey (grey);
    juce::Image out (juce::Image::ARGB, w, h, true);
    juce::Image::BitmapData px (out, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const int a = signedAlpha[(std::size_t) y * (std::size_t) w + (std::size_t) x];
            px.setPixelColour (x, y,
                               a >= 0 ? juce::Colour::fromRGBA (255, 255, 255, (juce::uint8) a)
                                      : juce::Colour::fromRGBA (0, 0, 0, (juce::uint8) -a));
        }
    return out;
}
} // namespace

JUCE_IMPLEMENT_SINGLETON (SurfaceLibrary)

void SurfaceLibrary::setUserFolder (const juce::File& folder)
{
    user_ = folder;
    cache_.clear();
}

const juce::Image& SurfaceLibrary::relief (const std::string& id)
{
    if (const auto it = cache_.find (id); it != cache_.end()) return it->second;
    return cache_.emplace (id, load (id)).first->second;
}

juce::Image SurfaceLibrary::load (const std::string& id) const
{
    if (! dp::isSurfaceId (id)) return {}; // never a path
    if (user_ != juce::File())
        for (const char* ext : { ".png", ".jpg", ".jpeg" })
            if (const auto file = user_.getChildFile (juce::String (id) + ext);
                file.existsAsFile() && file.getSize() <= kMaxUserBytes)
                return reliefOf (juce::ImageFileFormat::loadFrom (file));
    for (int i = 0; i < DrumPersonaSurfaces::namedResourceListSize; ++i)
        if (juce::String (DrumPersonaSurfaces::originalFilenames[i]).upToLastOccurrenceOf (".", false, false)
            == juce::String (id))
        {
            int size = 0;
            const auto* data = DrumPersonaSurfaces::getNamedResource (DrumPersonaSurfaces::namedResourceList[i], size);
            return reliefOf (juce::ImageFileFormat::loadFrom (data, (size_t) size));
        }
    return {};
}

} // namespace dp::theme
