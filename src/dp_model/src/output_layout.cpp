// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_model/output_layout.hpp"

#include "dp_model/num.hpp"
#include "dp_model/tree.hpp"

#include <algorithm>
#include <sstream>

namespace dp
{
namespace
{
constexpr const char* kFamilies[] = { "Kick", "Snare", "Toms", "HiHat", "Cymbals", "HandDrums", "Percussion", "Other" };
constexpr const char* kReverbs[] = { "Plate", "Room", "Hall", "Gated" };

std::optional<PieceFamily> familyFrom (const std::string& s)
{
    for (int i = 0; i < (int) std::size (kFamilies); ++i)
        if (s == kFamilies[i]) return (PieceFamily) i;
    return std::nullopt;
}

std::optional<LayoutReverb> reverbFrom (const std::string& s)
{
    for (int i = 0; i < (int) std::size (kReverbs); ++i)
        if (s == kReverbs[i]) return (LayoutReverb) i;
    return std::nullopt;
}

float num (const Tree& t, const char* key, float def, float lo, float hi)
{
    const auto v = t.get (key);
    const auto n = v ? parseNumber (*v) : std::nullopt;
    return n ? std::clamp (*n, lo, hi) : def;
}

int whole (const Tree& t, const char* key, int def, int lo, int hi)
{
    const auto v = t.get (key);
    const auto n = v ? parseInt (*v) : std::nullopt;
    return n ? std::clamp (*n, lo, hi) : def;
}
} // namespace

const char* toString (PieceFamily f) noexcept { return kFamilies[(int) f]; }
const char* toString (LayoutReverb r) noexcept { return kReverbs[(int) r]; }

PieceFamily pieceFamilyOf (Piece p) noexcept
{
    if (handDrumOf (p)) return PieceFamily::HandDrums;
    if (percOf (p)) return PieceFamily::Percussion;
    switch (p)
    {
        case Piece::Kick:
        case Piece::Kick2:        return PieceFamily::Kick;
        case Piece::Snare:
        case Piece::Snare2:
        case Piece::SnareRimshot:
        case Piece::SideStick:
        case Piece::BrushSweep:   return PieceFamily::Snare;
        case Piece::HighTom:
        case Piece::HighMidTom:
        case Piece::LowMidTom:
        case Piece::LowTom:
        case Piece::FloorTom:
        case Piece::LowFloorTom:
        case Piece::Rototom1:
        case Piece::Rototom2:
        case Piece::Rototom3:
        case Piece::Rototom4:     return PieceFamily::Toms;
        case Piece::ClosedHat:
        case Piece::PedalHat:
        case Piece::OpenHat:
        case Piece::HalfOpenHat:  return PieceFamily::HiHat;
        case Piece::Ride:
        case Piece::RideBell:
        case Piece::Ride2:
        case Piece::Crash1:
        case Piece::Crash2:
        case Piece::China:
        case Piece::Splash:       return PieceFamily::Cymbals;
        case Piece::CongaHigh:
        case Piece::CongaLow:
        case Piece::Bongo:
        case Piece::Timbale:      return PieceFamily::HandDrums;
        case Piece::Cowbell:
        case Piece::Tambourine:
        case Piece::Triangle:
        case Piece::Maracas:
        case Piece::Cabasa:
        case Piece::Claves:
        case Piece::Guiro:
        case Piece::Agogo:
        case Piece::WoodBlock:
        case Piece::HandClap:     return PieceFamily::Percussion;
        default:                  return PieceFamily::Other; // the sticks
    }
}

int absoluteOutput (int number, int firstOutput) noexcept
{ return std::clamp (firstOutput + number - 2, 0, kNumOutputs - 1); }

const LayoutOutput* layoutOutput (const OutputLayoutDef& l, int number) noexcept
{
    for (const auto& o : l.outputs)
        if (o.number == number) return &o;
    return nullptr;
}

namespace
{
/**
 * The line that places a pad: its own, else its family's, else Other's.
 * @return it, or nullptr (output 1, no shared send).
 */
const LayoutRoute* lineOf (const OutputLayoutDef& l, Piece p) noexcept
{
    const LayoutRoute* line = nullptr;
    for (const auto& r : l.routes) // its own line first
        if (r.piece == p) line = &r;
    const auto family = pieceFamilyOf (p);
    for (const auto& r : l.routes)
        if (line == nullptr && r.family == family) line = &r;
    for (const auto& r : l.routes)
        if (line == nullptr && r.family == PieceFamily::Other) line = &r;
    return line;
}
} // namespace

OutputRoute routeOf (const OutputLayoutDef& l, Piece p, int firstOutput) noexcept
{
    const auto* line = lineOf (l, p);
    OutputRoute out;
    const int number = line != nullptr ? line->output : 1;
    out.output = absoluteOutput (number, firstOutput);
    const auto* o = layoutOutput (l, number);
    out.shared = (line != nullptr ? line->shared : 0.0f) * (o != nullptr ? o->room : 1.0f);
    out.midiChannel = o != nullptr ? o->midiChannel : 0;
    return out;
}

void setPadOutput (OutputLayoutDef& l, Piece p, int number)
{
    number = std::clamp (number, 1, kNumOutputs);
    for (auto& r : l.routes)
        if (r.piece == p)
        {
            r.output = number;
            return;
        }
    LayoutRoute r;
    r.piece = p;
    r.output = number;
    // It keeps the shared send its family gave it.
    for (const auto& f : l.routes)
        if (f.family == pieceFamilyOf (p)) r.shared = f.shared;
    l.routes.push_back (r);
}

float padShared (const OutputLayoutDef& l, Piece p) noexcept
{
    const auto* line = lineOf (l, p);
    return line != nullptr ? line->shared : 0.0f;
}

void setPadShared (OutputLayoutDef& l, Piece p, float shared)
{
    const auto* line = lineOf (l, p);
    setPadOutput (l, p, line != nullptr ? line->output : 1); // its own line, where it played
    for (auto& r : l.routes)
        if (r.piece == p) r.shared = std::clamp (shared, 0.0f, 1.0f);
}

OutputLayoutDef allOnOneLayout()
{
    OutputLayoutDef l;
    l.id = "allonone"; // never a file: the default when none is chosen
    l.displayName = "All on output 1";
    return l;
}

LoadResult<OutputLayoutDef> loadOutputLayoutXml (const std::string& xml)
{
    auto tree = parseXml (xml);
    if (! tree) return LoadError{ LoadError::Kind::BadStructure, "malformed XML" };
    const Tree& t = *tree;
    if (t.type != "OutputLayoutDef")
        return LoadError{ LoadError::Kind::BadStructure, "expected <OutputLayoutDef>, got <" + t.type + ">" };
    OutputLayoutDef l;
    l.schemaVersion = (std::uint32_t) whole (t, "schemaVersion", 1, 0, 1000000);
    if (l.schemaVersion > 1) return LoadError{ LoadError::Kind::FutureVersion, "made for a newer DrumPersona" };
    l.id = t.get ("id").value_or ("");
    if (l.id.empty()) return LoadError{ LoadError::Kind::MissingField, "no id" };
    l.displayName = t.get ("displayName").value_or (l.id);
    l.description = t.get ("description").value_or ("");
    l.layer = t.get ("layer").value_or ("");
    for (const auto& c : t.children)
    {
        if (c.type == "ForKit")
        {
            if (const auto k = c.get ("catalogId"); k && ! k->empty()) l.forKits.push_back (*k);
        }
        else if (c.type == "Output")
        {
            LayoutOutput o;
            o.number = whole (c, "number", 1, 1, kNumOutputs);
            o.name = c.get ("name").value_or ("");
            o.volumeDb = num (c, "volumeDb", 0.0f, -30.0f, 6.0f);
            o.compressor = num (c, "compressor", 0.0f, 0.0f, 1.0f);
            if (const auto r = c.get ("reverbType")) o.reverbType = reverbFrom (*r).value_or (LayoutReverb::Room);
            o.reverbSize = num (c, "reverbSize", 0.4f, 0.0f, 1.0f);
            o.reverbLevel = num (c, "reverbLevel", 0.0f, 0.0f, 1.0f);
            o.room = num (c, "room", 1.0f, 0.0f, 1.0f);
            o.midiChannel = whole (c, "midiChannel", 0, 0, 16);
            l.outputs.erase (std::remove_if (l.outputs.begin(), l.outputs.end(),
                                             [&o] (const LayoutOutput& x) { return x.number == o.number; }),
                             l.outputs.end()); // one line a number: the last wins
            l.outputs.push_back (o);
        }
        else if (c.type == "SharedReverb")
        {
            SharedReverbDef s;
            if (const auto r = c.get ("type")) s.type = reverbFrom (*r).value_or (LayoutReverb::Room);
            s.size = num (c, "size", 0.6f, 0.0f, 1.0f);
            s.level = num (c, "level", 1.0f, 0.0f, 1.0f);
            s.output = whole (c, "output", 1, 1, kNumOutputs);
            l.shared = s;
        }
        else if (c.type == "Route" || c.type == "Pad")
        {
            LayoutRoute r;
            if (c.type == "Route")
            {
                r.family = familyFrom (c.get ("family").value_or (""));
                if (! r.family) continue; // an unknown family: the line is left out
            }
            else
            {
                r.piece = pieceFromString (c.get ("piece").value_or (""));
                if (! r.piece) continue; // a piece this DrumPersona does not know
            }
            r.output = whole (c, "output", 1, 1, kNumOutputs);
            r.shared = num (c, "shared", 0.0f, 0.0f, 1.0f);
            l.routes.push_back (r);
        }
    }
    return l;
}

std::string outputLayoutToXml (const OutputLayoutDef& l)
{
    const auto f = [] (float v) {
        return formatNumber (v);
    };
    std::ostringstream x;
    x << "<OutputLayoutDef schemaVersion=\"1\" id=\"" << escape (l.id) << "\" displayName=\"" << escape (l.displayName)
      << "\"";
    if (! l.description.empty()) x << " description=\"" << escape (l.description) << "\"";
    if (! l.layer.empty()) x << " layer=\"" << escape (l.layer) << "\"";
    x << ">\n";
    for (const auto& k : l.forKits) x << "  <ForKit catalogId=\"" << escape (k) << "\"/>\n";
    for (const auto& o : l.outputs)
    {
        x << "  <Output number=\"" << o.number << "\" name=\"" << escape (o.name) << "\" volumeDb=\"" << f (o.volumeDb)
          << "\" compressor=\"" << f (o.compressor) << "\" reverbType=\"" << toString (o.reverbType)
          << "\" reverbSize=\"" << f (o.reverbSize) << "\" reverbLevel=\"" << f (o.reverbLevel) << "\" room=\""
          << f (o.room) << "\"";
        if (o.midiChannel > 0) x << " midiChannel=\"" << o.midiChannel << "\"";
        x << "/>\n";
    }
    if (l.shared)
        x << "  <SharedReverb type=\"" << toString (l.shared->type) << "\" size=\"" << f (l.shared->size)
          << "\" level=\"" << f (l.shared->level) << "\" output=\"" << l.shared->output << "\"/>\n";
    for (const auto& r : l.routes)
    {
        if (r.family)
            x << "  <Route family=\"" << toString (*r.family) << "\"";
        else
            x << "  <Pad piece=\"" << toString (*r.piece) << "\"";
        x << " output=\"" << r.output << "\" shared=\"" << f (r.shared) << "\"/>\n";
    }
    x << "</OutputLayoutDef>\n";
    return x.str();
}
} // namespace dp
