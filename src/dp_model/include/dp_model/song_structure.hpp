// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// The song structure: an ordered list of parts, each a section kind with
// a bar count and repetition count, plus optional per-part style/persona
// override indices.
//
// This C++ model lives on the UI/worker side (NOT the audio thread -- the audio
// thread reads pre-composed bars from dp_rt). It maps an absolute bar index to
// the part/section that plays there, looping past the end so playback never
// falls silent.

#include "dp_model/bar.hpp"
#include "dp_model/domain.hpp"
#include "dp_model/def.hpp" // FillDials

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dp
{

// One bar of a locked part, as it was composed (before the kit, the percussion
// limit and the Timing slider), with the meter it was composed in.
struct FrozenBar
{
    std::uint8_t sigNum{ 4 };
    std::uint8_t sigDen{ 4 };
    bool isFill{ false };
    std::vector<Event> events;
};

/** One take of a part: its number (the seeds it plays) and when it was made (seconds since 1970,
    0 for the part's first). */
struct Take
{
    std::uint32_t take{ 0 };
    std::int64_t made{ 0 };
    bool operator== (const Take& o) const noexcept { return take == o.take && made == o.made; }
};

/** How many takes a part keeps. */
inline constexpr std::size_t kMaxTakes = 10;

/** Part::moodOverride for "the drummer as written, not the song's mood" (never a mood id). */
inline constexpr const char* kNoMood = "-";

/**
 * What the percussion layer plays in one part: the part's percussion settings, beside the drums'
 * (Part's own fields). Shared by a link group (its head's), like the drums'. percussionView turns
 * them into the song the percussion layer composes.
 */
struct PartPercussion
{
    bool plays{ true };          // false: the percussion rests for this part
    std::string personaOverride; // the part's percussionist (an asset id); empty = the song's
    std::string moodOverride;    // a mood of the part's percussionist; empty = the song's, kNoMood
    // The part's own power, read only when the power is unlinked (linked, the drums' plays).
    float powerOffset{ 0.0f };
    std::optional<float> powerOffsetEnd;
    std::optional<PartPocket> pocketOverride;
    std::optional<FillDials> fillOverride;
    std::optional<float> accents;
    std::optional<float> simplify; // the percussion's own Simplify for the part
};

struct Part
{
    SectionKind kind{ SectionKind::Generic };
    std::uint16_t bars{ 1 };
    std::uint16_t reps{ 1 };
    // Per-part overrides: empty = inherit the global style/drummer.
    // Identified by asset id (robust across library reordering), resolved by
    // the plugin which owns the asset library.
    std::string styleOverride;   // empty = use the global style
    std::string personaOverride; // empty = use the global drummer
    // The percussion style this part's percussionist plays (an asset id): empty = the song's.
    // A drummer ignores it. Linked parts follow their head's.
    std::string percussionStyleOverride;
    // The part's mood (a mood id of the part's drummer): empty = the song's mood, kNoMood = the
    // drummer as written. `sectionMood`: the drummer's mood for this part's section plays on top.
    // Linked parts follow their head's.
    std::string moodOverride;
    bool sectionMood{ true };

    // Per-part extras. -1/empty = unset.
    int linkedTo{ -1 };              // index of an earlier same-type part, or -1
    // A linked part that plays its head's notes too, not only its settings (its bars take the
    // head's seeds, looped when it is longer). Ignored on an unlinked part. The part's own.
    bool sameNotes{ false };
    // The part's take: 0 is its first; a new take seeds it anew (dp::newTake). `takes` lists its
    // last kMaxTakes with the time each was made (empty: only take 0), for dp::chooseTake. The
    // part's own, never shared by its group.
    std::uint32_t take{ 0 };
    std::vector<Take> takes;
    std::string colorOverride;        // "#RRGGBB" group colour, or empty = type tint
    int triggerNote{ -1 };           // MIDI note to jump to this part, or -1 = off
    // Per-part fill flags: 0 = inherit style, 1 = force on, 2 = force off.
    std::uint8_t repetitionFill{ 0 };
    std::uint8_t transitionFill{ 0 };
    std::optional<FillDials> fillOverride;
    // Intro shape for this part (Intro parts only), else the drummer's.
    std::optional<IntroDials> introOverride;
    // How the song ends when this part is the last one, else the drummer's.
    std::optional<OutroDials> outroOverride;
    // Per-part pocket override: feel for this part (pocket
    // shift, timing/power vary, shuffle). Absorbs what used to be the per-row
    // timingOffsetMs + shuffle/shuffleDepth (no duplicate parameters). unset =
    // inherit the drummer's feel; linked parts inherit the head's override.
    std::optional<PartPocket> pocketOverride;
    // Per-part persona-element overrides (1b): tweak one persona element on THIS
    // part without making a whole new drummer -- a local, "just this song"
    // adjustment (a reusable personality belongs in a custom drummer instead).
    // Promoted one element at a time (GhostLayer first). unset = inherit the
    // drummer's element; linked parts inherit the head's, like fill/pocket.
    std::optional<GhostLayerElement> ghostLayerOverride;
    // Per-part Tom pattern override (1b): the rolling-tom undercurrent for THIS
    // part (roll density + velocity amount), without a new drummer. Only the
    // roll/amount are per-part; the melodic pattern itself stays a drummer
    // trait (edited in the drummer editor). unset = inherit; linked parts
    // inherit the head's.
    std::optional<TomPatternElement> tomPatternOverride;
    // Per-part "Zone" (the user-facing name for a Bias on the hi-hat line, 1b).
    // A single slider -1..+1: 0 = the hi-hat plays the whole bar; negative pulls
    // it to the FRONT (drops the end of the bar); positive pulls it to the BACK
    // (drops the start). The mask is built at apply time from this value, so it
    // is meter-independent. Empty/0 = no filter; linked parts inherit the head's.
    std::optional<float> zoneHat;   // -1..+1, nullopt = inherit/none
    // More per-part habit overrides (1b). Each is a single value; the rest of
    // the element (Flam minVel, Rimshot routeTo) stays the drummer's default.
    // nullopt = inherit; linked parts inherit the head's.
    std::optional<float> flamAmount;      // 0..1 flam probability
    std::optional<float> crossStickThr;   // 0..1 power threshold for cross-stick
    std::optional<float> rimshotThr;      // 0..1 power threshold for rimshot
    // Accents (complexity) for this part: scales the drummer's accent doses,
    // 0 = none, 1 = the drummer's own, 2 = twice. nullopt = the global Accents
    // setting; linked parts inherit the head's.
    std::optional<float> accents;
    // Simplify for this part, 0..1 (fewer notes, never softer). nullopt = the global Simplify
    // (and its automation); linked parts inherit the head's.
    std::optional<float> simplify;
    // The part's identity, stable across moves, inserts and saves: it seeds the
    // part's bars, so a part you do not touch keeps its notes. 0 = not assigned
    // yet; SongStructure gives every part a unique non-zero one.
    std::uint32_t uid{ 0 };
    // Locked: the part plays `frozen`, the notes it had when it was locked, and
    // no setting re-composes it (the kit, bridge and Timing still apply after).
    bool locked{ false };
    std::vector<FrozenBar> frozen; // one per played bar of the part, reps included
    // Play every kick on the 2nd kick and every snare stroke on the 2nd snare
    // (when the kit has them): a lighter kit for a verse. Per part, not shared
    // by a link group; applied with the kit, so a locked part follows it.
    bool secondKickSnare{ false };
    // Half time: the kick and snare of the bar's first half are
    // stretched over the whole bar, so the backbeat lands on 3. A composition
    // choice, shared by a link group (read off its head); a lock keeps its notes.
    bool halfTime{ false };
    // Phrase over the bar: the groove runs in this meter (num, den) across the host's bars, as
    // a drummer superimposes a 2/4 cell on a 5/4 loop; the two realign at their least common
    // multiple, the host's bar and the part's fill stay where they are. {0, 0} = off. Shared by
    // a link group (its head's).
    std::pair<std::uint8_t, std::uint8_t> phrase{ 0, 0 };
    // The limbs the phrase moves; the others keep the host's bar (a 3/4 kick under 4/4 hands).
    PhraseLimbs phraseLimbs{ PhraseLimbs::All };
    // Power for this part (a preset power per part): added to the
    // Power dial while the part plays, the sum held in 0..1, so a chorus can lift
    // without drawing automation. -0.5..+0.5; shared by a link group (its head's).
    float powerOffset{ 0.0f };
    // Power at the end: when set, the part's power offset goes in a straight line from
    // powerOffset on its first bar to this on its last, repeats included (a build-up, a
    // fade). Unset = powerOffset on every bar. -0.5..+0.5; shared by a link group (its
    // head's), each member over its own bars.
    std::optional<float> powerOffsetEnd;
    // The style pattern this part plays (StyleDef::patterns by name); empty = each bar draws one.
    // Shared by a link group (its head's). A name the style does not have plays as empty.
    std::string stylePattern;
    // The style options this part turned up (StyleDef::options by name), each with its amount
    // 0..1; an option not listed is off. Shared by a link group (its head's).
    std::vector<std::pair<std::string, float>> styleOptions;
    // The percussion layer's settings for this part. Shared by a link group (its head's).
    PartPercussion percussion;
};

class SongStructure
{
public:
    SongStructure() = default;
    explicit SongStructure (std::vector<Part> parts) : parts_ (std::move (parts)) { assignUids(); }

    std::size_t size() const noexcept { return parts_.size(); }
    bool empty() const noexcept { return parts_.empty(); }
    const std::vector<Part>& parts() const noexcept { return parts_; }

    void add (const Part& p) // a Part is copied either way (its move is a copy)
    {
        parts_.push_back (p);
        assignUids();
    }

    /**
     * The key that seeds absolute bar `barIndex`: the part's uid and the bar's
     * place inside the part (reps included), so it does not move when the song
     * around the part changes. Past the arrangement, or with no parts, the bar
     * index itself.
     * @param barIndex the absolute bar.
     * @return the seed key.
     */
    std::uint64_t seedKey (std::uint64_t barIndex) const noexcept
    {
        std::uint64_t pos = barIndex;
        for (std::size_t i = 0; i < parts_.size(); ++i)
        {
            const auto& p = parts_[i];
            const std::uint64_t n = static_cast<std::uint64_t> (p.bars) * p.reps;
            if (pos < n)
            {
                // A same-notes copy takes its head's seeds, looped over the head's length.
                // The part's identity and its take (take 0 leaves the uid as it is).
                const auto ident = [] (const Part& q) {
                    return static_cast<std::uint64_t> (q.uid ^ (q.take * 0x9E3779B1u)) << 32;
                };
                if (p.sameNotes && p.linkedTo >= 0)
                {
                    const auto& h = parts_[groupHead (i)];
                    const std::uint64_t hn = std::max<std::uint64_t> (1, static_cast<std::uint64_t> (h.bars) * h.reps);
                    return ident (h) | (pos % hn);
                }
                return ident (p) | pos;
            }
            pos -= n;
        }
        return barIndex;
    }

    /**
     * The link group of every part, numbered in the order their heads come (the UI shows A, B...);
     * -1 for a part in no group (alone, nothing follows it).
     * @return one entry per part.
     */
    std::vector<int> linkGroups() const
    {
        std::vector<std::size_t> members (parts_.size(), 0);
        for (std::size_t i = 0; i < parts_.size(); ++i) ++members[groupHead (i)];
        std::vector<int> number (parts_.size(), -1), out (parts_.size(), -1);
        int next = 0;
        for (std::size_t i = 0; i < parts_.size(); ++i)
            if (groupHead (i) == i && members[i] > 1) number[i] = next++;
        for (std::size_t i = 0; i < parts_.size(); ++i) out[i] = number[groupHead (i)];
        return out;
    }

    /**
     * The parts part `i` may follow: the earlier parts of its own kind.
     * @param i the part.
     * @return their indices, in order.
     */
    std::vector<std::size_t> linkTargets (std::size_t i) const
    {
        std::vector<std::size_t> out;
        for (std::size_t j = 0; j < i && i < parts_.size(); ++j)
            if (parts_[j].kind == parts_[i].kind) out.push_back (j);
        return out;
    }

    /**
     * After part `i` changed kind: each part that followed it and is of another kind now leaves
     * its group, keeping what it played, and follows the first earlier part of its own kind (if
     * any). Call before re-linking `i` itself.
     * @param i the part that changed kind.
     */
    void releaseFollowers (std::size_t i) noexcept
    {
        for (std::size_t j = i + 1; j < parts_.size(); ++j)
            if (parts_[j].linkedTo == (int) i && parts_[j].kind != parts_[i].kind)
            {
                materializeFromGroup (j);
                autoLinkByKind (j);
            }
    }
    Part* at (std::size_t i) { return i < parts_.size() ? &parts_[i] : nullptr; }
    const Part* at (std::size_t i) const { return i < parts_.size() ? &parts_[i] : nullptr; }

    // Total PLAYED bars across all parts, counting reps (0 if empty).
    std::uint32_t totalBars() const noexcept
    {
        std::uint32_t t = 0;
        for (const auto& p : parts_) t += static_cast<std::uint32_t> (p.bars) * p.reps;
        return t;
    }

    // The absolute bar index where part `i` begins (summing earlier parts), or
    // nullopt if out of range. Used to jump playback to a triggered part.
    std::optional<std::uint32_t> barStartOf (std::size_t i) const noexcept
    {
        if (i >= parts_.size()) return std::nullopt;
        std::uint32_t start = 0;
        for (std::size_t j = 0; j < i; ++j) start += static_cast<std::uint32_t> (parts_[j].bars) * parts_[j].reps;
        return start;
    }

    // The first part whose triggerNote == `note` (>=0), or nullopt. An incoming
    // NoteOn matching this jumps playback to that part at the next bar boundary.
    std::optional<std::size_t> partForTrigger (int note) const noexcept
    {
        if (note < 0) return std::nullopt;
        for (std::size_t i = 0; i < parts_.size(); ++i)
            if (parts_[i].triggerNote == note) return i;
        return std::nullopt;
    }

    // Resolve the effective fill dials for part `i`:
    //   drummerDefaults -> this part's own override -> else the head of its
    //   link chain's override -> else drummerDefaults.
    // A part with its own override always wins; a linked part with none inherits
    // the override of the part it is linked to (following the chain to its head,
    // guarded against cycles). Out of range or empty -> drummerDefaults.
    FillDials resolveFillDials (std::size_t i, const FillDials& drummerDefaults) const noexcept
    {
        if (i >= parts_.size()) return drummerDefaults;
        if (parts_[i].fillOverride) return *parts_[i].fillOverride;
        // Walk the link chain to find the first ancestor that has an override.
        std::size_t cur = i;
        for (int guard = 0; guard < static_cast<int> (parts_.size()); ++guard)
        {
            const int up = parts_[cur].linkedTo;
            if (up < 0 || static_cast<std::size_t> (up) >= parts_.size() || static_cast<std::size_t> (up) == cur) break;
            cur = static_cast<std::size_t> (up);
            if (parts_[cur].fillOverride) return *parts_[cur].fillOverride;
        }
        return drummerDefaults;
    }

    /**
     * The effective intro dials of part `i`: its own override, else the first
     * override up its link chain, else the drummer's. Cycle-guarded.
     * @param i part index.
     * @param drummerDefaults the drummer's IntroDefaults.
     * @return the dials to play.
     */
    IntroDials resolveIntroDials (std::size_t i, const IntroDials& drummerDefaults) const noexcept
    {
        if (i >= parts_.size()) return drummerDefaults;
        if (parts_[i].introOverride) return *parts_[i].introOverride;
        std::size_t cur = i;
        for (int guard = 0; guard < static_cast<int> (parts_.size()); ++guard)
        {
            const int up = parts_[cur].linkedTo;
            if (up < 0 || static_cast<std::size_t> (up) >= parts_.size() || static_cast<std::size_t> (up) == cur) break;
            cur = static_cast<std::size_t> (up);
            if (parts_[cur].introOverride) return *parts_[cur].introOverride;
        }
        return drummerDefaults;
    }

    /**
     * The effective ending dials of part `i`: its own override, else the first up its link
     * chain, else the drummer's. Cycle-guarded.
     * @param i part index.
     * @param drummerDefaults the drummer's OutroDefaults.
     * @return the dials.
     */
    OutroDials resolveOutroDials (std::size_t i, const OutroDials& drummerDefaults) const noexcept
    {
        if (i >= parts_.size()) return drummerDefaults;
        std::size_t cur = i;
        for (int guard = 0; guard <= static_cast<int> (parts_.size()); ++guard)
        {
            if (parts_[cur].outroOverride) return *parts_[cur].outroOverride;
            const int up = parts_[cur].linkedTo;
            if (up < 0 || static_cast<std::size_t> (up) >= parts_.size() || static_cast<std::size_t> (up) == cur) break;
            cur = static_cast<std::size_t> (up);
        }
        return drummerDefaults;
    }

    // Resolve the effective pocket override for part `i`: this part's own, else
    // the head of its link chain's, else nullopt (inherit the drummer's feel).
    // Cycle-guarded, mirrors resolveFillDials.
    std::optional<PartPocket> resolvePocket (std::size_t i) const noexcept
    {
        if (i >= parts_.size()) return std::nullopt;
        if (parts_[i].pocketOverride) return parts_[i].pocketOverride;
        std::size_t cur = i;
        for (int guard = 0; guard < static_cast<int> (parts_.size()); ++guard)
        {
            const int up = parts_[cur].linkedTo;
            if (up < 0 || static_cast<std::size_t> (up) >= parts_.size() || static_cast<std::size_t> (up) == cur) break;
            cur = static_cast<std::size_t> (up);
            if (parts_[cur].pocketOverride) return parts_[cur].pocketOverride;
        }
        return std::nullopt;
    }

    // Resolve the effective snare-ghosts persona override for part `i` (1b): this
    // part's own, else the head of its link chain's, else nullopt (inherit the
    // drummer's own GhostLayer, if any). Cycle-guarded, mirrors resolvePocket.
    std::optional<GhostLayerElement> resolveGhostLayerOverride (std::size_t i) const noexcept
    {
        if (i >= parts_.size()) return std::nullopt;
        if (parts_[i].ghostLayerOverride) return parts_[i].ghostLayerOverride;
        std::size_t cur = i;
        for (int guard = 0; guard < static_cast<int> (parts_.size()); ++guard)
        {
            const int up = parts_[cur].linkedTo;
            if (up < 0 || static_cast<std::size_t> (up) >= parts_.size() || static_cast<std::size_t> (up) == cur) break;
            cur = static_cast<std::size_t> (up);
            if (parts_[cur].ghostLayerOverride) return parts_[cur].ghostLayerOverride;
        }
        return std::nullopt;
    }

    // Per-part Tom pattern override resolver (1b). Cycle-guarded, mirrors
    // resolveGhostLayerOverride.
    std::optional<TomPatternElement> resolveTomPatternOverride (std::size_t i) const noexcept
    {
        if (i >= parts_.size()) return std::nullopt;
        if (parts_[i].tomPatternOverride) return parts_[i].tomPatternOverride;
        std::size_t cur = i;
        for (int guard = 0; guard < static_cast<int> (parts_.size()); ++guard)
        {
            const int up = parts_[cur].linkedTo;
            if (up < 0 || static_cast<std::size_t> (up) >= parts_.size() || static_cast<std::size_t> (up) == cur) break;
            cur = static_cast<std::size_t> (up);
            if (parts_[cur].tomPatternOverride) return parts_[cur].tomPatternOverride;
        }
        return std::nullopt;
    }

    // Per-part single-float habit resolvers (1b). Cycle-guarded via the shared
    // resolveOptFloat helper. nullopt = inherit/none.
    std::optional<float> resolveZoneHat (std::size_t i) const noexcept { return resolveOptFloat (i, &Part::zoneHat); }
    std::optional<float> resolveFlamAmount (std::size_t i) const noexcept
    { return resolveOptFloat (i, &Part::flamAmount); }
    std::optional<float> resolveAccents (std::size_t i) const noexcept { return resolveOptFloat (i, &Part::accents); }
    std::optional<float> resolveSimplify (std::size_t i) const noexcept { return resolveOptFloat (i, &Part::simplify); }
    std::optional<float> resolveCrossStickThr (std::size_t i) const noexcept
    { return resolveOptFloat (i, &Part::crossStickThr); }
    std::optional<float> resolveRimshotThr (std::size_t i) const noexcept
    { return resolveOptFloat (i, &Part::rimshotThr); }

    // Resolve the effective drummer/style override id for part `i`: this part's
    // own if set, else the first set override up its link chain, else empty
    // (use the global drummer/style). Mirrors resolvePocket; cycle-guarded.
    // This is what makes a LINKED part inherit the head's tuned drummer/style.
    std::string resolvePersonaOverride (std::size_t i) const noexcept
    { return resolveOverrideId (i, &Part::personaOverride); }
    std::string resolveStyleOverride (std::size_t i) const noexcept
    { return resolveOverrideId (i, &Part::styleOverride); }
    /** @return part `i`'s percussion style: its own, else its link chain's, else empty (the song's). */
    std::string resolvePercussionStyleOverride (std::size_t i) const noexcept
    { return resolveOverrideId (i, &Part::percussionStyleOverride); }
    /** @return part `i`'s mood: its own, else its link chain's, else empty (the song's mood). */
    std::string resolveMood (std::size_t i) const noexcept { return resolveOverrideId (i, &Part::moodOverride); }
    /** @return whether part `i` plays its section's mood (its link-group head's choice). */
    bool resolveSectionMood (std::size_t i) const noexcept
    {
        const Part* head = at (groupHead (i));
        return head == nullptr || head->sectionMood;
    }

    // The head of part `i`'s link group: walk `linkedTo` to the topmost part
    // (cycle-guarded). A linked group shares ALL per-part settings, stored on
    // the head, so every edit and every read goes through this index.
    std::size_t groupHead (std::size_t i) const noexcept
    {
        if (i >= parts_.size()) return i;
        std::size_t cur = i;
        for (int guard = 0; guard < static_cast<int> (parts_.size()); ++guard)
        {
            const int up = parts_[cur].linkedTo;
            if (up < 0 || static_cast<std::size_t> (up) >= parts_.size() || static_cast<std::size_t> (up) == cur) break;
            cur = static_cast<std::size_t> (up);
        }
        return cur;
    }

    // (Re)compute part `i`'s automatic link: tie it to the FIRST earlier part
    // of the SAME kind (same group default), or clear the link if none exists
    // or the current link points at a different kind. Returns the new linkedTo.
    // Used on add and whenever a part's Kind changes.
    int autoLinkByKind (std::size_t i) noexcept
    {
        if (i >= parts_.size()) { return -1; }
        int target = -1;
        for (std::size_t j = 0; j < i; ++j)
            if (parts_[j].kind == parts_[i].kind)
            {
                target = (int) j;
                break;
            }
        parts_[i].linkedTo = target;
        return target;
    }

    // Copy the linked group's shared performance (held on the head) onto part
    // `i`'s own fields, so it keeps what it was playing when it is unlinked next.
    // No-op if `i` is its own head. Does NOT touch kind/bars/reps/linkedTo.
    void materializeFromGroup (std::size_t i) noexcept
    {
        if (i >= parts_.size()) return;
        const std::size_t h = groupHead (i);
        if (h == i) return;
        copyShared (parts_[h], parts_[i]);
    }

    /**
     * Remove part `i`. Every link group keeps its members: a group whose head
     * is removed gets its first remaining member as head, holding the group's
     * settings; links follow their parts to their new numbers.
     * @param i the part.
     */
    void removePart (std::size_t i)
    {
        if (i >= parts_.size()) return;
        std::vector<std::size_t> order;
        for (std::size_t k = 0; k < parts_.size(); ++k)
            if (k != i) order.push_back (k);
        reorder (order);
    }

    /**
     * Move part `i` one place up (dir < 0) or down. Links follow their parts;
     * a group's head is always its first member, so swapping two linked parts
     * moves the shared settings onto the one now first.
     * @param i the part.
     * @param dir -1 up, +1 down.
     */
    void movePart (std::size_t i, int dir)
    {
        const long j = (long) i + (dir < 0 ? -1 : 1);
        if (i >= parts_.size() || j < 0 || j >= (long) parts_.size()) return;
        std::vector<std::size_t> order (parts_.size());
        for (std::size_t k = 0; k < order.size(); ++k) order[k] = k;
        std::swap (order[i], order[(std::size_t) j]);
        reorder (order);
    }

private:
    /** Copy the settings a link group shares (stored on its head) from `src` to `dst`. */
    static void copyShared (const Part& src, Part& dst) noexcept
    {
        dst.styleOverride = src.styleOverride;
        dst.personaOverride = src.personaOverride;
        dst.percussionStyleOverride = src.percussionStyleOverride;
        dst.moodOverride = src.moodOverride;
        dst.sectionMood = src.sectionMood;
        dst.colorOverride = src.colorOverride;
        dst.triggerNote = src.triggerNote;
        dst.repetitionFill = src.repetitionFill;
        dst.transitionFill = src.transitionFill;
        dst.fillOverride = src.fillOverride;
        dst.introOverride = src.introOverride;
        dst.outroOverride = src.outroOverride;
        dst.pocketOverride = src.pocketOverride;
        dst.ghostLayerOverride = src.ghostLayerOverride;
        dst.tomPatternOverride = src.tomPatternOverride;
        dst.zoneHat = src.zoneHat;
        dst.flamAmount = src.flamAmount;
        dst.crossStickThr = src.crossStickThr;
        dst.rimshotThr = src.rimshotThr;
        dst.accents = src.accents;
        dst.simplify = src.simplify;
        dst.halfTime = src.halfTime;
        dst.phrase = src.phrase;
        dst.phraseLimbs = src.phraseLimbs;
        dst.powerOffset = src.powerOffset;
        dst.powerOffsetEnd = src.powerOffsetEnd;
        dst.stylePattern = src.stylePattern;
        dst.styleOptions = src.styleOptions;
        dst.percussion = src.percussion;
    }

    /**
     * Rebuild the list as old parts `order[0]`, `order[1]`... keeping every link
     * group together: each group's first member in the new order becomes its
     * head (taking the group's settings when it was not the head) and the others
     * link to it.
     * @param order old indices, in their new order (a missing index is dropped).
     */
    void reorder (const std::vector<std::size_t>& order)
    {
        std::vector<std::size_t> oldHead (parts_.size());
        for (std::size_t k = 0; k < parts_.size(); ++k) oldHead[k] = groupHead (k);
        std::vector<Part> next;
        std::vector<std::pair<std::size_t, int>> newHeadOf; // old head -> new index of the group's head
        for (const std::size_t o : order)
        {
            Part p = parts_[o];
            const std::size_t g = oldHead[o];
            const auto it =
                std::find_if (newHeadOf.begin(), newHeadOf.end(), [g] (const auto& e) { return e.first == g; });
            if (it == newHeadOf.end())
            {
                if (o != g) copyShared (parts_[g], p); // the new head holds the group's settings
                p.linkedTo = -1;
                newHeadOf.push_back ({ g, (int) next.size() });
            }
            else
                p.linkedTo = it->second;
            next.push_back (std::move (p));
        }
        parts_ = std::move (next);
    }

public:
    // The part index that absolute bar `barIndex` falls in (looping). nullopt
    // only when empty.
    std::optional<std::size_t> partAt (std::uint32_t barIndex) const noexcept
    {
        const std::uint32_t total = totalBars();
        if (total == 0) return std::nullopt;
        std::uint32_t pos = barIndex % total;
        for (std::size_t i = 0; i < parts_.size(); ++i)
        {
            const std::uint32_t n = static_cast<std::uint32_t> (parts_[i].bars) * parts_[i].reps;
            if (pos < n) return i;
            pos -= n;
        }
        return std::size_t{ 0 };
    }

    /** Where an absolute bar is in the song: its part, its bar in the part, its repeat. */
    struct BarPlace
    {
        std::size_t part{ 0 };
        std::uint16_t barInPart{ 0 }; // 0..bars-1
        std::uint16_t rep{ 0 };       // 0..reps-1
        bool operator== (const BarPlace& o) const noexcept
        { return part == o.part && barInPart == o.barInPart && rep == o.rep; }
    };

    /**
     * Where absolute bar `barIndex` falls (no loop): a part plays its bars, then again for each
     * repeat.
     * @param barIndex an absolute bar.
     * @return its place; nullopt past the song's last bar.
     */
    std::optional<BarPlace> locate (std::uint64_t barIndex) const noexcept
    {
        std::uint64_t pos = barIndex;
        for (std::size_t i = 0; i < parts_.size(); ++i)
        {
            const std::uint64_t bars = parts_[i].bars;
            const std::uint64_t n = bars * parts_[i].reps;
            if (pos < n) // n > 0, so bars > 0
                return BarPlace{ i, (std::uint16_t) (pos % bars), (std::uint16_t) (pos / bars) };
            pos -= n;
        }
        return std::nullopt;
    }

    // Like partAt but does NOT loop: nullopt once playback runs past the last
    // bar of the arrangement (the song ends, it does not restart at the Intro).
    std::optional<std::size_t> partAtNoLoop (std::uint32_t barIndex) const noexcept
    {
        const std::uint32_t total = totalBars();
        if (total == 0 || barIndex >= total) return std::nullopt;
        return partAt (barIndex);
    }

    /**
     * The power offset bar `barIndex` adds to the Power dial: its part's (its link group's)
     * Part power, ramped to the Power at the end over the part's bars when that is set. The
     * final hit, on the bar after the song, takes the last part's last bar.
     * @param barIndex an absolute bar.
     * @return -0.5..+0.5; 0 outside the song.
     */
    float powerOffsetAt (std::uint64_t barIndex) const noexcept
    {
        const std::uint32_t total = totalBars();
        if (total == 0 || barIndex > total) return 0.0f;
        const auto bar = (std::uint32_t) std::min<std::uint64_t> (barIndex, total - 1); // the final hit: the last bar
        const auto i = partAt (bar);
        if (! i) return 0.0f;
        const Part& head = parts_[groupHead (*i)];
        if (! head.powerOffsetEnd) return head.powerOffset;
        const std::uint32_t length = (std::uint32_t) parts_[*i].bars * parts_[*i].reps;
        const std::uint32_t at = bar - barStartOf (*i).value_or (0);
        // The final hit lands where the ramp went, even after a one-bar part. The two ends are
        // the values as set (no float error on the first and the last bar).
        if (barIndex == total || (length > 1 && at == length - 1)) return *head.powerOffsetEnd;
        if (at == 0) return head.powerOffset;
        const float t = (float) at / (float) (length - 1);
        return head.powerOffset + (*head.powerOffsetEnd - head.powerOffset) * t;
    }

    // The section kind at absolute bar `barIndex` (Generic if empty).
    SectionKind sectionAt (std::uint32_t barIndex) const noexcept
    {
        auto p = partAt (barIndex);
        return p ? parts_[*p].kind : SectionKind::Generic;
    }

    // Where a fill falls at absolute `barIndex`, by PART boundary.
    // `fillLen` (>=1, the style's
    // fillRules.lengthBars) makes the LAST `fillLen` bars of a part a Transition
    // (multi-bar fill); an interior 4-bar phrase end is a Repetition; else None.
    enum class FillAt
    {
        None,
        Repetition,
        Transition
    };
    FillAt fillKindAt (std::uint32_t barIndex, std::uint32_t fillLen) const noexcept
    {
        const std::uint32_t total = totalBars();
        if (total == 0) return FillAt::None;
        const std::uint32_t flen = fillLen < 1 ? 1 : fillLen;
        std::uint32_t pos = barIndex % total;
        for (const auto& p : parts_)
        {
            const std::uint32_t n = static_cast<std::uint32_t> (p.bars) * p.reps;
            if (pos < n)
            {
                if (pos + flen >= n) return FillAt::Transition;
                if ((pos + 1) % 4 == 0) return FillAt::Repetition;
                return FillAt::None;
            }
            pos -= n;
        }
        return FillAt::None;
    }

private:
    /** Give a fresh uid to every part without one, or sharing one with an earlier part. */
    void assignUids()
    {
        std::uint32_t next = 1;
        for (const auto& p : parts_) next = std::max (next, p.uid + 1);
        for (std::size_t i = 0; i < parts_.size(); ++i)
        {
            bool taken = parts_[i].uid == 0;
            for (std::size_t j = 0; ! taken && j < i; ++j) taken = parts_[j].uid == parts_[i].uid;
            if (taken) parts_[i].uid = next++;
        }
    }

    // Walk part `i`'s link chain for the first non-empty `field` (its own first,
    // then up the chain). Cycle-guarded like resolveFillDials/resolvePocket.
    // Generic link-chain resolver for an optional<float> per-part field (1b).
    std::optional<float> resolveOptFloat (std::size_t i, std::optional<float> Part::* field) const noexcept
    {
        if (i >= parts_.size()) return std::nullopt;
        if ((parts_[i].*field)) return parts_[i].*field;
        std::size_t cur = i;
        for (int guard = 0; guard < static_cast<int> (parts_.size()); ++guard)
        {
            const int up = parts_[cur].linkedTo;
            if (up < 0 || static_cast<std::size_t> (up) >= parts_.size() || static_cast<std::size_t> (up) == cur) break;
            cur = static_cast<std::size_t> (up);
            if ((parts_[cur].*field)) return parts_[cur].*field;
        }
        return std::nullopt;
    }

    std::string resolveOverrideId (std::size_t i, std::string Part::* field) const noexcept
    {
        if (i >= parts_.size()) return {};
        if (! (parts_[i].*field).empty()) return parts_[i].*field;
        std::size_t cur = i;
        for (int guard = 0; guard < static_cast<int> (parts_.size()); ++guard)
        {
            const int up = parts_[cur].linkedTo;
            if (up < 0 || static_cast<std::size_t> (up) >= parts_.size() || static_cast<std::size_t> (up) == cur) break;
            cur = static_cast<std::size_t> (up);
            if (! (parts_[cur].*field).empty()) return parts_[cur].*field;
        }
        return {};
    }

    std::vector<Part> parts_;
};

// Serialize an arrangement to a flat string: parts joined by ';', each as
// "Kind:bars:reps:styleOverride:personaOverride" (override fields empty when
// inheriting). Pure + round-trippable, so it can live in the DAW state and be
// unit-tested without JUCE. parseStructure is the inverse; it tolerates the
// 3-field legacy form (no overrides) and skips malformed parts.
std::string serializeStructure (const SongStructure& s);
SongStructure parseStructure (const std::string& text);

/**
 * The song as the percussion layer plays it: each part's percussion settings in the place of the
 * drums' (its percussionist, mood, pocket, fill, accents), the part's style kept (the grid its
 * follow lanes read), the drummer's habits and the part's lock left out (a lock freezes the
 * drums). A part whose percussion rests (its head's `plays`) gets the Soundless persona.
 * @param s the song.
 * @param powerLinked true: each part keeps the drums' part power; false: its own.
 * @param soundlessId the id of the Soundless persona.
 * @return the structure the percussion layer's worker composes.
 */
SongStructure percussionView (const SongStructure& s, bool powerLinked, const std::string& soundlessId);

/** The values a part kind starts with: what choosing the kind sets on a part. */
struct KindDefaults
{
    std::uint16_t bars{ 4 };
    bool halfTime{ false };
    float powerOffset{ 0.0f };
};

/**
 * The starting values of a part kind: an Interlude plays in half time and a little softer, a
 * Breakdown softer, a Transition is two bars and a Stop-time one; every other kind is four
 * neutral bars.
 * @param kind the kind.
 * @return its starting values.
 */
KindDefaults kindDefaults (SectionKind kind) noexcept;

/**
 * Give part `p` another kind. Each value the old kind set and the user left as it was takes
 * the new kind's starting value; a value the user changed stays theirs.
 * @param p the part.
 * @param kind its new kind.
 */
void retypePart (Part& p, SectionKind kind) noexcept;

/**
 * Part `p`'s takes, oldest first: its list, or its first take alone when it never took another.
 * @param p the part.
 * @return the takes.
 */
std::vector<Take> takesOf (const Part& p);

/**
 * Give part `p` a new take: other notes with the same settings, a number it never had. It is
 * listed with `now`; past kMaxTakes the oldest goes, never the one playing.
 * @param p the part.
 * @param now when (seconds since 1970).
 */
void newTake (Part& p, std::int64_t now);

/**
 * Play one of part `p`'s listed takes again; a take it does not list changes nothing.
 * @param p the part.
 * @param take the take's number.
 */
void chooseTake (Part& p, std::uint32_t take) noexcept;

// Apply part `i`'s per-part persona overrides (1b) onto a copy of the resolved
// persona, and return it. A per-part GhostLayer override REPLACES the drummer's
// own GhostLayer element if it has one, else it is ADDED. More element types
// join here as they are promoted. No override -> the persona is returned
// unchanged. Pure (model layer), so the compose worker stays thin and this is
// unit-testable without JUCE.
PersonaDef withPersonaOverrides (PersonaDef persona, const SongStructure& s, std::size_t i);

/**
 * The drummer in the moods part `i` plays: the part's mood (Part::moodOverride, kNoMood = none),
 * else the song's; then, when the part keeps it (Part::sectionMood), the drummer's mood for the
 * part's section on top (dp::applyMoods). Playback, the preview and the exports all go through
 * this, so they play the same thing.
 * @param persona the part's drummer (a copy).
 * @param s the song.
 * @param i the part.
 * @param songMood the song's mood id (empty: none).
 * @return the drummer in those moods.
 */
PersonaDef withPartMoods (PersonaDef persona, const SongStructure& s, std::size_t i, const std::string& songMood);

/** Scale every accent dose of a persona (the Accents / complexity setting).
    @param persona the drummer (modified in place)
    @param factor  0 = no accents, 1 = the drummer's own doses, 2 = twice; each
                   dose is clamped to 0..1 */
void scaleAccents (PersonaDef& persona, float factor) noexcept;

} // namespace dp
