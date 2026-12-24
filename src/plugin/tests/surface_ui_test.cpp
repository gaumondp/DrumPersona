// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "Surfaces.h"
#include "Theme.h"

#include <set>

namespace
{
/** A temporary folder that disappears with the test, set as the user's surfaces folder. */
struct UserSurfaces
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("dp-test-surfaces");
    UserSurfaces()
    {
        dir.deleteRecursively();
        dir.createDirectory();
        dp::theme::SurfaceLibrary::get().setUserFolder (dir);
    }
    ~UserSurfaces()
    {
        dp::theme::SurfaceLibrary::get().setUserFolder ({});
        dir.deleteRecursively();
    }
    /** Write a square picture of dark and light rows, two pixels each, as `name`: streaks along x. */
    void writeRows (const juce::String& name) const
    {
        juce::Image img (juce::Image::RGB, 128, 128, true);
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x)
            {
                const auto v = (juce::uint8) (((y / 2) % 2) != 0 ? 215 : 40);
                img.setPixelAt (x, y, juce::Colour (v, v, v));
            }
        juce::PNGImageFormat png;
        juce::FileOutputStream out (dir.getChildFile (name));
        REQUIRE (out.openedOk());
        png.writeImageToStream (img, out);
    }
    /** Write a grey image of `size` x `size` (a gradient and a line) as `name`. */
    void write (const juce::String& name, int w, int h) const
    {
        juce::Image img (juce::Image::RGB, w, h, true);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const auto v = (juce::uint8) ((x * 255) / juce::jmax (1, w - 1));
                img.setPixelAt (x, y, juce::Colour (v, v, v));
            }
        juce::PNGImageFormat png;
        juce::FileOutputStream out (dir.getChildFile (name));
        REQUIRE (out.openedOk());
        png.writeImageToStream (img, out);
    }
};

/** @return the built-in theme of this name. */
dp::ThemeDef themeNamed (const std::string& name)
{
    for (const auto& t : dp::ThemeDef::builtIns())
        if (t.name == name) return t;
    FAIL ("no built-in theme " << name);
    return {};
}

/** Mean of the signed alpha of a relief image (white positive, black negative), in 0..255 units. */
double signedMean (const juce::Image& relief)
{
    double sum = 0.0;
    for (int y = 0; y < relief.getHeight(); ++y)
        for (int x = 0; x < relief.getWidth(); ++x)
        {
            const auto c = relief.getPixelAt (x, y);
            sum += c.getBrightness() > 0.5f ? c.getAlpha() : -(double) c.getAlpha();
        }
    return sum / ((double) relief.getWidth() * relief.getHeight());
}
} // namespace

TEST_CASE ("the shipped textures load as a relief with no net lightening", "[ui][surface]")
{
    for (const char* id : { "surface-imperfections" })
    {
        INFO (id);
        const auto& relief = dp::theme::SurfaceLibrary::get().relief (id);
        REQUIRE (relief.isValid());
        CHECK (relief.getWidth() == relief.getHeight());
        CHECK (relief.getWidth() >= 512);
        CHECK (std::abs (signedMean (relief)) < 3.0); // of 255: the card keeps the colour the theme gives it
        bool light = false, dark = false;
        for (int y = 0; y < relief.getHeight(); y += 5)
            for (int x = 0; x < relief.getWidth(); x += 5)
            {
                const auto c = relief.getPixelAt (x, y);
                if (c.getAlpha() < 20) continue;
                (c.getBrightness() > 0.5f ? light : dark) = true;
            }
        CHECK (light);
        CHECK (dark);
    }
}

TEST_CASE ("a texture the plug-in does not know, or a name that is not a plain name, gives nothing", "[ui][surface]")
{
    auto& lib = dp::theme::SurfaceLibrary::get();
    CHECK_FALSE (lib.relief ("no-such-texture").isValid());
    CHECK_FALSE (lib.relief ("").isValid());
    CHECK_FALSE (lib.relief ("../surface-imperfections").isValid()); // never a path
    CHECK_FALSE (lib.relief ("surface-imperfections.jpg").isValid());
}

TEST_CASE ("the user's themes/surfaces folder adds textures, and an unusable image is ignored", "[ui][surface]")
{
    UserSurfaces user;
    auto& lib = dp::theme::SurfaceLibrary::get();

    user.write ("mine.png", 128, 128);
    const auto& mine = lib.relief ("mine");
    REQUIRE (mine.isValid());
    CHECK (mine.getWidth() == 128);
    CHECK (std::abs (signedMean (mine)) < 3.0);

    user.write ("wide.png", 128, 64); // not square: it would not tile the same both ways
    CHECK_FALSE (lib.relief ("wide").isValid());
    user.write ("tiny.png", 16, 16); // too small to be a texture
    CHECK_FALSE (lib.relief ("tiny").isValid());
    user.dir.getChildFile ("broken.png").replaceWithText ("this is not an image");
    CHECK_FALSE (lib.relief ("broken").isValid());

    // A user file of the shipped name replaces the shipped one.
    user.write ("surface-imperfections.png", 64, 64);
    CHECK (lib.relief ("surface-imperfections").getWidth() == 64);
}

TEST_CASE ("a textured surface keeps its colour, shows its relief, and is shaded at its edges", "[ui][surface]")
{
    auto theme = themeNamed ("Marble Blue");
    theme.textureCards = true; // a card carrying the texture, as a theme file may ask
    theme.shade = 0.6f;
    const auto base = juce::Colour (0xff6a6e74); // a mid grey: the shading shows in absolute brightness
    juce::Image img (juce::Image::ARGB, 300, 200, true);
    {
        juce::Graphics g (img);
        dp::theme::paintSurface (g, img.getBounds().toFloat(), base, 8.0f, theme);
    }
    // Well inside the card: away from the shaded edges.
    std::set<juce::uint32> distinct;
    double sum = 0.0;
    int n = 0;
    for (int y = 40; y < 160; ++y)
        for (int x = 40; x < 260; ++x)
        {
            const auto c = img.getPixelAt (x, y);
            distinct.insert (c.getARGB());
            sum += c.getBrightness();
            ++n;
        }
    CHECK (distinct.size() > 40); // not a flat fill
    CHECK (sum / n == Catch::Approx (base.getBrightness()).margin (0.03)); // the colour the theme gave

    // The edges: lit along the top, shaded along the bottom and the right.
    auto rowMean = [&] (int y) {
        double s = 0.0;
        for (int x = 40; x < 260; ++x) s += img.getPixelAt (x, y).getBrightness();
        return s / 220.0;
    };
    auto colMean = [&] (int x) {
        double s = 0.0;
        for (int y = 40; y < 160; ++y) s += img.getPixelAt (x, y).getBrightness();
        return s / 120.0;
    };
    CHECK (rowMean (198) < rowMean (100) - 0.03); // the bottom edge is darker than the middle
    CHECK (rowMean (0) > rowMean (100) + 0.03); // the top edge catches the light
    CHECK (colMean (298) < colMean (150) - 0.015); // the right edge is shaded
    CHECK (rowMean (198) < rowMean (1)); // top lit, bottom dark

    // The same call twice is the same picture: nothing random per paint.
    juce::Image again (juce::Image::ARGB, 300, 200, true);
    {
        juce::Graphics g (again);
        dp::theme::paintSurface (g, again.getBounds().toFloat(), base, 8.0f, theme);
    }
    CHECK (again.getPixelAt (77, 55) == img.getPixelAt (77, 55));
}

TEST_CASE ("a theme without a surface paints one flat colour, with no shading unless it asks", "[ui][surface]")
{
    auto theme = dp::ThemeDef::green();
    theme.shade = 0.0f;
    const auto base = dp::theme::toColour (theme.panelBgRgba());
    juce::Image img (juce::Image::ARGB, 200, 120, true);
    {
        juce::Graphics g (img);
        dp::theme::paintSurface (g, img.getBounds().toFloat(), base, 6.0f, theme);
    }
    std::set<juce::uint32> distinct;
    for (int y = 4; y < 116; ++y)
        for (int x = 4; x < 196; ++x) distinct.insert (img.getPixelAt (x, y).getARGB());
    CHECK (distinct.size() == 1);
    CHECK (img.getPixelAt (100, 60).withAlpha (1.0f) == base);
}

TEST_CASE ("text stays readable on the shipped textures: on nearly every pixel of every built-in theme",
           "[ui][surface][contrast]")
{
    for (const auto& theme : dp::ThemeDef::builtIns())
    {
        if (theme.surfaces.empty()) continue;
        INFO (theme.name);
        const auto text = dp::theme::toColour (theme.textRgba());
        for (const auto& bg : { theme.windowBgRgba(), theme.globalBgRgba(), theme.partsBgRgba(), theme.panelBgRgba() })
        {
            juce::Image img (juce::Image::ARGB, 320, 240, true);
            {
                juce::Graphics g (img);
                dp::theme::paintTexture (g, img.getBounds().toFloat(), dp::theme::toColour (bg), 0.0f, theme.surfaces);
            }
            int below = 0, total = 0;
            for (int y = 0; y < img.getHeight(); ++y)
                for (int x = 0; x < img.getWidth(); ++x, ++total)
                    if (dp::theme::contrastRatio (img.getPixelAt (x, y).withAlpha (1.0f), text) < 4.5) ++below;
            CHECK (below <= total / 100); // at most 1 % of the pixels (a bright scratch) under 4.5:1
        }
    }
}

TEST_CASE ("a texture turned by an angle runs the other way: streaks along x at 0, along y at 90", "[ui][surface]")
{
    // A picture of rows (streaks along x). The mean change from one pixel to the next, along x and
    // along y: small along the streaks, large across them.
    UserSurfaces user;
    user.writeRows ("rows.png");
    auto spread = [] (float angle, int dx, int dy) {
        juce::Image img (juce::Image::ARGB, 200, 200, true);
        {
            juce::Graphics g (img);
            dp::theme::paintTexture (g, img.getBounds().toFloat(), juce::Colour (0xff808080), 0.0f,
                                     { { "rows", 1.0f, angle } });
        }
        double sum = 0.0;
        int n = 0;
        for (int y = 20; y < 170; ++y)
            for (int x = 20; x < 170; ++x, ++n)
                sum +=
                    std::abs (img.getPixelAt (x, y).getBrightness() - img.getPixelAt (x + dx, y + dy).getBrightness());
        return sum / n;
    };
    CHECK (spread (0.0f, 1, 0) < spread (0.0f, 0, 1) * 0.7); // along x: little change
    CHECK (spread (90.0f, 0, 1) < spread (90.0f, 1, 0) * 0.7); // turned: along y now
    // 180 degrees is the same streaks the same way up.
    CHECK (spread (180.0f, 1, 0) < spread (180.0f, 0, 1) * 0.7);
}

TEST_CASE ("a dial casts a shadow under its body: more below than above", "[ui][surface]")
{
    const auto theme = themeNamed ("Blue");
    dp::theme::DpLookAndFeel lnf (theme);
    juce::Slider knob (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
    knob.setLookAndFeel (&lnf);
    knob.setRange (0.0, 100.0);
    knob.setValue (50.0, juce::dontSendNotification);
    knob.setSize (120, 120);
    const auto img = knob.createComponentSnapshot (knob.getLocalBounds(), false, 1.0f);
    knob.setLookAndFeel (nullptr);
    // Between the body (radius 42) and the value ring (inside 49), straight above and straight below.
    // The ring is open at the bottom, so what is painted there is the shadow alone.
    const int below = img.getPixelAt (60, 60 + 45).getAlpha();
    const int above = img.getPixelAt (60, 60 - 45).getAlpha();
    CHECK (below > 40);
    CHECK (below > above + 20);
    CHECK (img.getPixelAt (60, 60 + 45).getBrightness() < 0.2f); // a dark shadow, not a light one
}

TEST_CASE (
    "a theme with textureCards off paints its cards flat, shaded at their edges, and keeps the texture for the frame",
    "[ui][surface]")
{
    const auto theme = themeNamed ("Marble Green");
    const auto base = dp::theme::toColour (theme.globalBgRgba());
    // A card: flat inside, its edges still shaded.
    juce::Image card (juce::Image::ARGB, 300, 200, true);
    {
        juce::Graphics g (card);
        dp::theme::paintSurface (g, card.getBounds().toFloat(), base, 8.0f, theme);
    }
    std::set<juce::uint32> inside;
    for (int y = 40; y < 160; ++y)
        for (int x = 40; x < 260; ++x) inside.insert (card.getPixelAt (x, y).getARGB());
    CHECK (inside.size() == 1);
    CHECK (card.getPixelAt (150, 199).getBrightness() < card.getPixelAt (150, 100).getBrightness()); // shaded below
    // The frame: the window sheet, drawn with the theme's own layers, shows the relief.
    juce::Image frame (juce::Image::ARGB, 300, 200, true);
    {
        juce::Graphics g (frame);
        dp::theme::paintTexture (g, frame.getBounds().toFloat(), base, 0.0f, theme.surfaces);
    }
    std::set<juce::uint32> sheet;
    for (int y = 40; y < 160; ++y)
        for (int x = 40; x < 260; ++x) sheet.insert (frame.getPixelAt (x, y).getARGB());
    CHECK (sheet.size() > 40);
}
