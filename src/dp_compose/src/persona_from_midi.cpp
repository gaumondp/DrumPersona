// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/persona_from_midi.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace dp
{
namespace
{
// Round to nearest integer (ties away from zero), for grid snapping.
long nearest (double x) { return (long) std::llround (x); }

struct Accum
{
    std::vector<double> offMs;  // timing offsets vs the 16th grid, in ms
    std::vector<int> vel;    // velocities
};
} // namespace

PersonaFromMidiResult personaFromMidi (const std::vector<MidiClip>& clips, const std::string& id,
                                       const std::string& displayName)
{
    PersonaFromMidiResult out;
    out.persona.id = id;
    out.persona.displayName = displayName;
    out.persona.category = Category::Custom;

    std::map<Piece, Accum> byPiece;   // Kick / Snare / ClosedHat tracked
    std::vector<int> allVel;
    std::vector<double> allOffMs;
    int snareTotal = 0, snareGhost = 0;
    int ride = 0, hat = 0;                         // right-hand voices
    int sideStick = 0, rimshot = 0, snareHead = 0; // snare articulations
    // Shuffle estimate: how late the off-beat 16ths (odd cells) sit vs the grid,
    // as a fraction of the swing-to-triplet push (a 16th late by ~1/3 of a cell).
    double shuffleLateMs = 0.0;
    int shuffleN = 0;
    double tripletPushMs = 0.0;
    std::uint32_t drumNotes = 0;
    double totalBeats = 0.0; // sum of (bars*numer) across clips, to gauge density

    for (const auto& clip : clips)
    {
        if (clip.ppq == 0) continue;
        const double cell = (double) clip.ppq / 4.0;              // 16th in ticks
        const double msPerTick = (60000.0 / 120.0) / (double) clip.ppq; // 120bpm ref
        // one 16th cell is 1/4 beat; a full swing push ~ 1/3 of a cell.
        const double cellMs = cell * msPerTick;
        std::uint32_t maxTick = 0;
        for (const auto& [tick, note, vel] : clip.notes)
        {
            auto pl = gmToPiece (note);
            if (! pl) continue;
            ++drumNotes;
            if (tick > maxTick) maxTick = tick;
            const Piece piece = pl->first;
            const double nearestCell = (double) nearest ((double) tick / cell);
            const double offTicks = (double) tick - nearestCell * cell;
            const double offMs = offTicks * msPerTick;
            allVel.push_back (vel);
            allOffMs.push_back (offMs);
            // Right-hand voice tally.
            if (piece == Piece::Ride || piece == Piece::RideBell)
                ++ride;
            else if (piece == Piece::ClosedHat || piece == Piece::OpenHat)
                ++hat;
            // Snare articulations.
            if (piece == Piece::SideStick)
                ++sideStick;
            else if (piece == Piece::SnareRimshot)
                ++rimshot;
            else if (piece == Piece::Snare)
                ++snareHead;
            // Shuffle: the SIGNED lateness of every odd 16th cell (toward the
            // triplet). Early and on-grid off-beats count too, so symmetric
            // human jitter averages out instead of reading as swing.
            if (((long) nearestCell) % 2 == 1)
            {
                shuffleLateMs += offMs;
                ++shuffleN;
                tripletPushMs += cellMs / 3.0;
            }
            // Fold the two GM kicks / snares onto the canonical piece for feel.
            Piece key = piece;
            if (piece == Piece::Kick2) key = Piece::Kick;
            if (piece == Piece::SnareRimshot) key = Piece::Snare;
            if (key == Piece::Kick || key == Piece::Snare || key == Piece::ClosedHat)
            {
                byPiece[key].offMs.push_back (offMs);
                byPiece[key].vel.push_back (vel);
            }
            if (key == Piece::Snare)
            {
                ++snareTotal;
                if (vel < 55) ++snareGhost;
            }
        }
        // bars in this clip ~ maxTick / (ticks per bar); beats = bars*numer.
        const double ticksPerBeat = (double) clip.ppq * 4.0 / (double) (clip.denom ? clip.denom : 4);
        const double ticksPerBar = ticksPerBeat * (double) (clip.numer ? clip.numer : 4);
        if (ticksPerBar > 0) totalBeats += ((double) maxTick / ticksPerBar + 1.0) * clip.numer;
    }

    out.drumNotes = drumNotes;
    if (drumNotes == 0)
    {
        out.error = ImportError::Empty;
        return out;
    }

    auto mean = [] (const std::vector<double>& v) {
        double s = 0;
        for (double x : v) s += x;
        return v.empty() ? 0.0 : s / (double) v.size();
    };
    auto pstdev = [&] (const std::vector<double>& v) {
        if (v.size() < 2) return 0.0;
        const double m = mean (v);
        double s = 0;
        for (double x : v) s += (x - m) * (x - m);
        return std::sqrt (s / (double) v.size());
    };

    // Feel element: per-piece pocket (mean offset) + global timing std + powerVary.
    FeelElement feel;
    for (auto& [piece, acc] : byPiece) feel.pocketMsPerPiece[piece] = (float) mean (acc.offMs);
    feel.timingStdMs = (float) pstdev (allOffMs);
    // powerVary = velocity standard deviation normalised to 0..1.
    std::vector<double> velD (allVel.begin(), allVel.end());
    feel.powerVary = (float) (pstdev (velD) / 127.0);

    Element fe;
    fe.element = feel;
    fe.enabled = true;
    fe.frozen = false;
    out.persona.personality.push_back (fe);

    // Ghost notes: if a meaningful share of snares are soft, add GhostLayer.
    if (snareTotal > 0)
    {
        const float ghost = (float) snareGhost / (float) snareTotal;
        if (ghost > 0.05f)
        {
            GhostLayerElement sg;
            sg.density = ghost;
            sg.syncopation = 0.3f;
            Element e;
            e.element = sg;
            e.enabled = true;
            e.frozen = false;
            out.persona.personality.push_back (e);
        }
    }

    auto addEl = [&] (PersonaElement pe) {
        Element e;
        e.element = std::move (pe);
        e.enabled = true;
        e.frozen = false;
        out.persona.personality.push_back (std::move (e));
    };

    // LeadHand: a ride-heavy right hand means the player moves to the ride at
    // energy. If ride is a real share of the right-hand voices, route to Ride.
    // "At energy" = above the default playing power (0.7): at 0.6 a freshly
    // imported drummer dropped its hi-hat as soon as it loaded (all ride, or an
    // open-hat wash on a style without a ride).
    const int rightHand = ride + hat;
    if (rightHand > 0 && (double) ride / (double) rightHand > 0.2)
    {
        LeadHandElement ph;
        ph.threshold = 0.8f;
        ph.routeTo = Piece::Ride;
        addEl (ph);
    }

    // Snare articulations: lots of side-stick / rimshot vs snare head.
    const int snareVoices = sideStick + rimshot + snareHead;
    if (snareVoices > 0)
    {
        if ((double) sideStick / (double) snareVoices > 0.15)
        {
            AutoCrossStickElement a;
            a.threshold = 0.5f;
            addEl (a);
        }
        if ((double) rimshot / (double) snareVoices > 0.15)
        {
            AutoRimshotElement a;
            a.threshold = 0.5f;
            a.routeTo = Piece::SnareRimshot;
            addEl (a);
        }
    }

    // Shuffle: how far the off-beat 16ths sit toward the triplet (0..1), as the
    // average lateness divided by the average full triplet push.
    if (shuffleN > 0)
    {
        const double avgLate = shuffleLateMs / (double) shuffleN;
        const double avgPush = tripletPushMs / (double) shuffleN;
        out.persona.fillDefaults.shuffle = (float) std::clamp (avgPush > 0 ? avgLate / avgPush : 0.0, 0.0, 1.0);
    }

    // Density: notes per beat vs a ~2-hits-per-beat reference -> densityScale.
    if (totalBeats > 0.0)
    {
        const double perBeat = (double) drumNotes / totalBeats;
        out.persona.fillDefaults.densityScale = (float) std::clamp (perBeat / 2.0, 0.5, 2.0);
    }

    // Quantized detector: near-zero timing spread == programmed, not played.
    out.quantized = feel.timingStdMs < 1.0f;
    return out;
}

} // namespace dp
