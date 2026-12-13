// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_rt/bar_cache.hpp"

#include "dp_compose/meter_fit.hpp"
#include "dp_compose/fill.hpp"
#include "dp_compose/intro.hpp"
#include "dp_compose/playability.hpp"
#include "dp_compose/simplify.hpp"
#include "dp_model/io.hpp"
#include "dp_model/kit_edit.hpp" // kitActivePieces
#include "dp_time/time.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <tuple>
#include <map>
#include <cstring>

namespace dp
{

ComposeWorker::ComposeWorker (StyleDef style, PersonaDef persona, std::size_t windowBars)
    : ComposeWorker (std::move (style), std::move (persona), SongStructure{}, windowBars)
{}

ComposeWorker::ComposeWorker (StyleDef style, PersonaDef persona, SongStructure structure, std::size_t windowBars)
    : style_ (std::move (style)), persona_ (std::move (persona)), structure_ (std::move (structure)),
      windowBars_ (windowBars < 1 ? 1 : windowBars)
{
    // Publish an initial window at bar 0 so the audio thread has something to
    // read immediately, before the worker's first wake.
    cache_.publish (composeBars (0, windowBars_, ComposeParams{}));
    writeRequest (Request{}); // a defined request before the worker starts
    thread_ = std::thread ([this] { run(); });
}

ComposeWorker::~ComposeWorker()
{
    {
        std::lock_guard<std::mutex> lk (m_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void ComposeWorker::request (std::uint64_t bar, ComposeParams params) noexcept
{
    if (hasLastReq_ && bar == lastReq_.bar && params == lastReq_.params) return; // nothing changed
    lastReq_.bar = bar;
    lastReq_.params = params;
    hasLastReq_ = true;
    writeRequest (lastReq_);
}

void ComposeWorker::writeRequest (const Request& r) noexcept
{
    // Single writer: odd generation, data, even generation (release).
    std::array<std::uint64_t, kRequestWords> words{};
    std::memcpy (words.data(), &r, sizeof (Request));
    const auto seq = reqSeq_.load (std::memory_order_relaxed);
    reqSeq_.store (seq + 1, std::memory_order_relaxed);
    std::atomic_thread_fence (std::memory_order_release);
    for (std::size_t i = 0; i < kRequestWords; ++i) reqWords_[i].store (words[i], std::memory_order_relaxed);
    reqSeq_.store (seq + 2, std::memory_order_release);
}

std::pair<std::uint64_t, ComposeWorker::Request> ComposeWorker::readRequest() const noexcept
{
    // Retry until a stable (even, unchanged) generation brackets the copy.
    for (;;)
    {
        const auto before = reqSeq_.load (std::memory_order_acquire);
        if (before & 1u)
        {
            std::this_thread::yield();
            continue;
        }
        std::array<std::uint64_t, kRequestWords> words{};
        for (std::size_t i = 0; i < kRequestWords; ++i) words[i] = reqWords_[i].load (std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_acquire);
        if (reqSeq_.load (std::memory_order_relaxed) == before)
        {
            Request r;
            // Request is trivially copyable (static_assert in the header); the void* is GCC's
            // documented way to say so to -Wclass-memaccess, which sees its default values.
            std::memcpy (static_cast<void*> (&r), words.data(), sizeof (Request));
            return { before, r };
        }
    }
}

ComposeParams ComposeWorker::paramsAt (std::uint64_t barIndex, ComposeParams hostParams, const TimeMap* map) noexcept
{
    // A bar the learned meter map knows composes in ITS meter (a song with
    // meter changes); any other bar in the host's current one.
    if (map)
        if (const auto m = map->meterOfBar ((std::int64_t) barIndex))
        {
            hostParams.sigNum = m->numerator;
            hostParams.sigDen = m->denominator;
        }
    return hostParams;
}

std::shared_ptr<const BarCache> ComposeWorker::composeBars (std::uint64_t baseBar, std::size_t count,
                                                            ComposeParams hostParams) const
{ return compose (baseBar, count, hostParams, false); }

std::vector<FrozenBar> ComposeWorker::composePartForLock (std::size_t partIndex, ComposeParams params) const
{
    SongStructure structure;
    {
        std::lock_guard<std::mutex> lk (m_);
        structure = structure_;
    }
    const auto start = structure.barStartOf (partIndex);
    if (! start) return {};
    const auto& part = structure.parts()[partIndex];
    const std::size_t len = (std::size_t) part.bars * part.reps;
    const TimeMap* map = timeMap_.load (std::memory_order_acquire);
    const auto bars = compose (*start, len, params, true);
    std::vector<FrozenBar> out;
    for (std::size_t i = 0; i < bars->bars.size(); ++i)
    {
        const auto p = paramsAt (*start + i, params, map);
        FrozenBar fb;
        fb.sigNum = p.sigNum;
        fb.sigDen = p.sigDen;
        fb.isFill = bars->bars[i].isFill;
        fb.events = bars->bars[i].groove;
        out.push_back (std::move (fb));
    }
    return out;
}

std::shared_ptr<const BarCache> ComposeWorker::compose (std::uint64_t baseBar, std::size_t count,
                                                        ComposeParams hostParams, bool performance) const
{
    // The version is read first: meters learned meanwhile make the next pass recompose.
    const TimeMap* map = timeMap_.load (std::memory_order_acquire);
    const std::size_t meterVersion = map ? map->meterVersion() : 0;
    const auto paramsFor = [&] (std::uint64_t barIndex) {
        return paramsAt (barIndex, hostParams, map);
    };
    // Snapshot the (possibly reconfigured) inputs under the lock, so a UI-thread
    // reconfigure() never races the worker reading style_/persona_/structure_.
    StyleDef style;
    PersonaDef persona;
    std::string songMood;
    SongStructure structure;
    std::map<std::string, StyleDef> ovStyles;
    std::map<std::string, PersonaDef> ovPersonas;
    std::map<std::string, PercussionStyleDef> ovPercussion;
    BarEdits edits;
    std::shared_ptr<const KitDef> kit;
    {
        std::lock_guard<std::mutex> lk (m_);
        style = style_;
        persona = persona_;
        songMood = songMood_;
        structure = structure_;
        ovStyles = overrideStyles_;
        ovPersonas = overridePersonas_;
        ovPercussion = overridePercussion_;
        edits = barEdits_;
        kit = kit_;
        if (percussionStyle_) // a percussionist plays the chosen percussion style, in its own manner
        {
            persona = withPercussionStyle (std::move (persona), *percussionStyle_);
            for (auto& [id, p] : ovPersonas) p = withPercussionStyle (std::move (p), *percussionStyle_);
        }
    }
    auto cache = std::make_shared<BarCache>();
    cache->baseBar = baseBar;
    cache->params = hostParams;
    cache->meterVersion = meterVersion;
    cache->bars.reserve (count);
    // One bar before the limb speed limit: a pure function of its index (and meter).
    // Styles re-laid on a meter that is not their own, once per style and meter
    // in this pass (map nodes are stable: the pointers handed out stay valid).
    std::map<std::tuple<const StyleDef*, std::uint8_t, std::uint8_t>, std::optional<StyleDef>> fitted;
    const auto inMeter = [&fitted] (const StyleDef& s, std::uint8_t num, std::uint8_t den) -> const StyleDef* {
        if (styleSupportsMeter (s, num, den)) return &s;
        auto [it, fresh] = fitted.try_emplace ({ &s, num, den });
        if (fresh) it->second = fitStyleToMeter (s, num, den);
        return it->second ? &*it->second : nullptr;
    };
    // The bar's playback grid (the global style in the bar's meter), and its
    // step in ms at the tempo (0 when the tempo is unknown).
    struct Grid
    {
        std::uint16_t ticks{ 0 }, ticksPerBeat{ 0 };
        float msPerTick{ 0.0f };
    };
    const auto gridOf = [&] (std::uint64_t barIndex) {
        const auto p = paramsFor (barIndex);
        Grid g;
        if (const auto ts = TimeSignature::make (p.sigNum, p.sigDen))
            g.ticks = ts->ticksPerBar (playbackSubdivision (style, p.sigNum, p.sigDen)).value_or (0);
        if (g.ticks > 0 && p.sigNum > 0)
        {
            g.ticksPerBeat = static_cast<std::uint16_t> (g.ticks % p.sigNum == 0 ? g.ticks / p.sigNum : 0);
            if (p.bpm > 0.0f) g.msPerTick = (float) (p.sigNum * 4.0 / p.sigDen * 60000.0 / p.bpm / g.ticks);
        }
        return g;
    };
    // The song's ending: the last part's (its own, else its drummer's), played simpler in a
    // simpler song. A fade softens and thins the last bars of the song, then no final hit.
    const std::size_t lastPart = structure.empty() ? 0 : structure.size() - 1;
    const PersonaDef& lastDrummer = [&]() -> const PersonaDef& {
        if (! structure.empty())
            if (const auto id = structure.resolvePersonaOverride (lastPart); ! id.empty())
                if (auto it = ovPersonas.find (id); it != ovPersonas.end()) return it->second;
        return persona;
    }();
    const Ending songEnding = [&] {
        if (structure.empty()) return endingFor (lastDrummer.outroDefaults.ending, hostParams.simplify, 1.0f);
        const auto chosen = structure.resolveOutroDials (lastPart, lastDrummer.outroDefaults).ending;
        const float density =
            structure
                .resolveFillDials (lastPart, withPartMoods (lastDrummer, structure, lastPart, songMood).fillDefaults)
                .densityScale;
        return endingFor (chosen, structure.resolveSimplify (lastPart).value_or (hostParams.simplify), density);
    }();
    const std::uint32_t totalBars = structure.totalBars();
    // The song's last bars the ending plays in (its Length, within the last part).
    const std::uint32_t endBars = structure.empty()
        ? 0
        : std::min<std::uint32_t> (
              std::clamp<std::uint32_t> (structure.resolveOutroDials (lastPart, lastDrummer.outroDefaults).bars, 1,
                                         kMaxEndingBars),
              (std::uint32_t) structure.parts()[lastPart].bars * structure.parts()[lastPart].reps);
    // 1 on the ending's first bar .. endBars on the song's last one; 0 outside it.
    const auto endingStep = [totalBars, endBars] (std::uint64_t b) -> std::uint32_t {
        if (endBars == 0 || b >= totalBars || b + endBars < totalBars) return 0;
        return (std::uint32_t) (b + endBars + 1 - totalBars);
    };
    const std::uint32_t fadeBars = songEnding == Ending::Fade ? endBars : 0;
    // 0 before the fade, then up to 1 on the song's last bar.
    const auto fadeAt = [totalBars, fadeBars] (std::uint64_t b) {
        if (fadeBars == 0 || b >= totalBars || b + fadeBars < totalBars) return 0.0f;
        return (float) (b + fadeBars + 1 - totalBars) / (float) fadeBars;
    };
    // Simplify keeps the beats the bar is felt in -- a count-in's pulses: quarters in x/4, dotted
    // quarters in 6/8, the groups of 7/8 -- and thins the eighths between before the rest.
    const auto simplifyIn = [&] (std::vector<Event>& events, std::uint64_t barIndex, float amount, bool perc) {
        const auto p = paramsFor (barIndex);
        const std::vector<std::uint8_t>* grp = style.beatGrouping ? &*style.beatGrouping : nullptr;
        const auto pulses = countInPulses (p.sigNum, p.sigDen, playbackSubdivision (style, p.sigNum, p.sigDen), grp);
        const int eighths = p.sigDen > 0 ? p.sigNum * 8 / p.sigDen : 0;
        const std::uint16_t eighth = pulses && eighths > 0 && pulses->ticksPerBar % eighths == 0
            ? (std::uint16_t) (pulses->ticksPerBar / eighths)
            : 0;
        simplifyBar (events, pulses ? pulses->ticks : std::vector<std::uint16_t>{}, eighth, amount,
                     barSeed (structure.seedKey (barIndex)), perc);
    };
    // A part played in waves (its drummer's mood swell="N"): where a bar is in its wave. `rise` goes
    // 0 .. 1 over the wave's bars, its last bar is the hit (one big downbeat, then silence).
    struct Swell
    {
        bool on{ false }, hit{ false };
        float rise{ 0.0f };
    };
    // What each part's drummer plays in its moods that touches every bar (its waves, no cymbal),
    // resolved once per part: resolving moods copies the drummer.
    struct PartMoods
    {
        std::uint8_t swellBars{ 0 };
        bool noCymbals{ false };
    };
    std::vector<std::optional<PartMoods>> partMoods (structure.size());
    const auto partMoodsOf = [&] (std::size_t i) -> PartMoods {
        if (i >= partMoods.size()) return {};
        if (! partMoods[i])
        {
            const PersonaDef* pe = &persona;
            if (const auto id = structure.resolvePersonaOverride (i); ! id.empty())
                if (auto it = ovPersonas.find (id); it != ovPersonas.end()) pe = &it->second;
            const auto moody = withPartMoods (*pe, structure, i, songMood);
            partMoods[i] = PartMoods{ moody.moodSwellBars, moody.moodNoCymbals };
        }
        return *partMoods[i];
    };
    const bool songNoCymbals = structure.empty() && applyMoods (persona, songMood, std::nullopt).moodNoCymbals;
    const auto swellAt = [&] (std::uint64_t barIndex) {
        Swell w;
        const auto pi = structure.partAtNoLoop (static_cast<std::uint32_t> (barIndex));
        if (! pi) return w;
        const std::uint32_t n = partMoodsOf (*pi).swellBars;
        if (n < 2) return w;
        const auto k = (std::uint32_t) (barIndex - structure.barStartOf (*pi).value_or (0)) % n;
        w.on = true;
        w.hit = k + 1 == n;
        w.rise = w.hit ? 1.0f : n > 2 ? (float) k / (float) (n - 2) : 1.0f;
        return w;
    };
    const auto rawBar = [&] (std::uint64_t barIndex) {
        const Swell swell = swellAt (barIndex);
        // The part's power offset (its link group's, ramped over the part when it has a
        // Power at the end) moves the dial for it alone; the final hit takes the last part's.
        const ComposeParams params = [&] {
            auto p = paramsFor (barIndex);
            // A wave rises from 0.4 under the dial to 0.1 over it; its hit lands 0.2 over.
            const float wave = ! swell.on ? 0.0f : swell.hit ? 0.2f : -0.4f + 0.5f * swell.rise;
            p.power =
                std::clamp (p.power + structure.powerOffsetAt (barIndex) - 0.4f * fadeAt (barIndex) + wave, 0.0f, 1.0f);
            return p;
        }();
        // Velocity min / max: the hits are as hard as at the bounded power, while the drummer chooses
        // its notes at the real one. The drummer's notes (groove, fill, pocket) take the gain of their
        // velocity law, x (0.5 + 0.5 power); the hits made here (count-in, roll, its crash, the final
        // hit) are made at the bounded power, each with its own law. A locked bar is not touched: its
        // notes were composed at another power, which the dial does not move either.
        const float hiPower = params.powerMax, loPower = std::min (params.powerMin, hiPower); // crossed: the max wins
        const bool outside = params.power < loPower || params.power > hiPower;
        const float heardPower = std::clamp (params.power, loPower, hiPower);
        // The drummer's notes, right as each composition function returns them.
        const auto bounded = [&] (std::vector<Event>& events) {
            if (! outside) return; // inside the bounds: untouched
            const float gain = (0.5f + 0.5f * heardPower) / (0.5f + 0.5f * params.power);
            for (auto& ev : events)
                ev.velocity = (std::uint8_t) std::clamp (std::lround ((float) ev.velocity * gain), 1L, 127L);
        };
        Bar bar;
        // v1: meter follows the DAW. A style plays in the host's meter, re-laid
        // on it when it is not its own (meter_fit); only a meter it cannot fit
        // falls back to the neutral bar.
        auto meterOr = [&] (const StyleDef& st, auto&& normal) -> Bar {
            if (const StyleDef* fit = inMeter (st, params.sigNum, params.sigDen)) return normal (*fit);
            const std::vector<std::uint8_t>* grp = st.beatGrouping ? &*st.beatGrouping : nullptr;
            return composeNeutralBar (st, params.power, barSeed (structure.seedKey (barIndex)), params.sigNum,
                                      params.sigDen, grp);
        };
        // A locked part plays the notes it had when it was locked -- in the
        // meter they were composed in; another host meter composes it afresh.
        const auto here = structure.partAtNoLoop (static_cast<std::uint32_t> (barIndex));
        const FrozenBar* frozen = nullptr;
        if (here)
        {
            const Part& lp = structure.parts()[*here];
            const auto at = barIndex - structure.barStartOf (*here).value_or (0);
            if (lp.locked && at < lp.frozen.size() && lp.frozen[at].sigNum == params.sigNum
                && lp.frozen[at].sigDen == params.sigDen)
                frozen = &lp.frozen[at];
        }
        if (frozen)
        {
            bar.groove = frozen->events;
            bar.isFill = frozen->isFill;
            bar.frozen = true;
            bar.seed = barSeed (structure.seedKey (barIndex));
        }
        else if (structure.empty())
        {
            bar = meterOr (style, [&] (const StyleDef& st) {
                PersonaDef pe = applyMoods (persona, songMood, std::nullopt); // no parts: no section
                scaleAccents (pe, params.accents);
                auto composed = composeBar (st, pe, params.power, barSeed (structure.seedKey (barIndex)));
                if (pe.moodHalfTime) applyHalfTime (composed.groove, barTicks (st));
                return composed;
            });
            bounded (bar.groove); // no parts: the whole bar is the drummer's
            if (! persona.soundless) simplifyIn (bar.groove, barIndex, params.simplify, persona.percussionist);
        }
        else if (auto pi = structure.partAtNoLoop (static_cast<std::uint32_t> (barIndex)))
        {
            // Per-part override: a part may name its own style/drummer.
            const Part& part = structure.parts()[*pi];
            const StyleDef* st = &style;
            const PersonaDef* pe = &persona;
            // Resolve via the link chain so a LINKED part inherits the head's
            // tuned style/drummer (same model as fill/pocket), not just its own.
            const std::string styleId = structure.resolveStyleOverride (*pi);
            const std::string personaId = structure.resolvePersonaOverride (*pi);
            // One grid per song (swing is the part's shuffle,
            //): playback places every tick on the global style's grid,
            // so an override on another grid is not used.
            if (! styleId.empty())
                if (auto it = ovStyles.find (styleId); it != ovStyles.end() && sameGrid (it->second, style))
                    st = &it->second;
            if (! personaId.empty())
                if (auto it = ovPersonas.find (personaId); it != ovPersonas.end()) pe = &it->second;
            // The part's own percussion style, for its percussionist (a drummer ignores it).
            PersonaDef percussed;
            if (const auto percId = structure.resolvePercussionStyleOverride (*pi); ! percId.empty())
                if (auto it = ovPercussion.find (percId); it != ovPercussion.end())
                {
                    percussed = withPercussionStyle (*pe, it->second);
                    pe = &percussed;
                }
            // Apply the part's per-part persona overrides (1b) onto the resolved
            // persona (a local copy; the shared persona stays untouched).
            // The drummer in its moods first (its section's mood on top), then the part's own
            // settings: the part has the last word.
            PersonaDef peOverridden =
                withPersonaOverrides (withPartMoods (*pe, structure, *pi, songMood), structure, *pi);
            // Accents (complexity): this part's own setting, else the global one.
            scaleAccents (peOverridden, structure.resolveAccents (*pi).value_or (params.accents));
            pe = &peOverridden;
            // The style in the host's meter: its own lanes, or re-laid on it.
            const StyleDef* inHostMeter = inMeter (*st, params.sigNum, params.sigDen);
            const bool meterOk = inHostMeter != nullptr;
            const bool ownGrid = styleSupportsMeter (*st, params.sigNum, params.sigDen); // its own lanes
            const StyleDef* partStyle = st; // as written, before the host's meter
            if (meterOk) st = inHostMeter;

            // Intro: the first Intro bar may be a
            // count-in, the other Intro bars may be a ride intro, the last pulse
            // of the Intro may roll into the song -- and then the next part opens
            // on a crash. A count-in bar or a rolled last bar takes no fill.
            const auto drummerOf = [&] (std::size_t i) -> const PersonaDef& {
                const std::string id = structure.resolvePersonaOverride (i);
                if (! id.empty())
                    if (auto it = ovPersonas.find (id); it != ovPersonas.end()) return it->second;
                return persona;
            };
            const std::uint32_t start = structure.barStartOf (*pi).value_or (0);
            const std::uint32_t pos = static_cast<std::uint32_t> (barIndex) - start;
            const std::uint32_t len = static_cast<std::uint32_t> (part.bars) * part.reps;
            const bool isIntro = part.kind == SectionKind::Intro;
            const IntroDials intro = structure.resolveIntroDials (*pi, pe->introDefaults);
            const bool countInBar = isIntro && pos == 0 && intro.countIn != CountIn::None;
            const bool pickupBar = isIntro && pos + 1 == len && intro.pickup != IntroPickup::None;
            // Simplify: the part's own, else the song's (its automation), at least the fade's.
            const float simplify =
                std::max ({ structure.resolveSimplify (*pi).value_or (params.simplify), 0.8f * fadeAt (barIndex),
                            swell.on && ! swell.hit ? 0.6f * (1.0f - swell.rise) : 0.0f });
            const bool lastBar = barIndex + 1 == totalBars;
            std::uint16_t fillFrom = 0xFFFF; // where a fill took over this bar
            const bool rideBar = isIntro && ! countInBar && intro.body == IntroBody::Ride;
            const bool crashIn = ! isIntro && pos == 0 && *pi > 0
                && structure.parts()[*pi - 1].kind == SectionKind::Intro
                && structure.resolveIntroDials (*pi - 1, drummerOf (*pi - 1).introDefaults).pickup != IntroPickup::None;
            // A big ending's bars: a crash on each downbeat and a tom roll that grows to the end.
            const std::uint32_t bigStep = songEnding == Ending::Big ? endingStep (barIndex) : 0;
            if (! meterOk)
            {
                const std::vector<std::uint8_t>* grp = st->beatGrouping ? &*st->beatGrouping : nullptr;
                bar = composeNeutralBar (*st, params.power, barSeed (structure.seedKey (barIndex)), params.sigNum,
                                         params.sigDen, grp);
                // shortcut: the neutral bar plays 60 + 50 p, not the groove's law: the gain is near, not
                // exact. Only a meter no style fits gets here; give composeNeutralBar heardPower if it matters.
                bounded (bar.groove);
            }
            else
            {
                // A cycling drummer replays its cell: bar `pos` of the part
                // takes the seed of bar pos % N, so the groove repeats.
                std::uint64_t grooveKey = structure.seedKey (barIndex);
                for (const auto& el : pe->personality)
                    if (const auto* cy = std::get_if<CycleElement> (&el.element); cy && el.enabled && cy->bars > 0)
                        grooveKey = structure.seedKey (start + pos % cy->bars);
                const Part& head = structure.parts()[structure.groupHead (*pi)];
                // The part's pattern: the one it names, else one drawn for the whole part (a
                // drummer keeps a groove through a section; another part may draw another).
                const std::string pattern = ! head.stylePattern.empty() ? head.stylePattern
                    : st->patterns.empty()
                    ? std::string()
                    : drawStylePattern (*st,
                                        barSeed (structure.seedKey (
                                            structure.barStartOf (structure.groupHead (*pi)).value_or (start))));
                // Phrase over the bar (shared by the link group): the groove runs in its own meter
                // across the host's bars, one cell after the other from the part's first bar, so
                // the two realign at their least common multiple. A cell is composed as a bar of
                // that meter on the same grid; one that does not fit the grid plays the bar as usual.
                // The part's own phrase, else the one the drummer's mood plays.
                const auto phrase = head.phrase.first ? head.phrase : pe->moodPhrase;
                const PhraseLimbs phraseLimbs = head.phrase.first ? head.phraseLimbs : pe->moodPhraseLimbs;
                const StyleDef* cellStyle = phrase.first ? inMeter (*partStyle, phrase.first, phrase.second) : nullptr;
                const auto cellSig = phrase.first ? TimeSignature::make (phrase.first, phrase.second) : std::nullopt;
                const std::uint16_t hostTicks = barTicks (*st);
                const std::uint16_t cellTicks = cellStyle && cellSig && cellStyle->subdivision == st->subdivision
                    ? cellSig->ticksPerBar (st->subdivision).value_or (0)
                    : 0;
                if (cellTicks > 0 && barTicks (*cellStyle) == cellTicks && hostTicks > 0)
                {
                    // The cells count from the part's first bar, or from the bar after its latest
                    // fill: a fill closes the phrase, the next bar starts the cell's first beat.
                    std::uint32_t anchor = start;
                    const auto fillEvery = (std::uint32_t) std::max<std::uint8_t> (1, st->fillRules.lengthBars);
                    const Part& fillHead = structure.parts()[structure.groupHead (*pi)];
                    for (std::uint32_t b = start; b < (std::uint32_t) barIndex; ++b)
                        if (structure.fillKindAt (b, fillEvery) == SongStructure::FillAt::Repetition
                            && fillHead.repetitionFill == 1)
                            anchor = b + 1;
                    const std::uint64_t from = (std::uint64_t) ((std::uint32_t) barIndex - anchor) * hostTicks,
                                        to = from + hostTicks;
                    const std::uint64_t partKey = structure.seedKey (start);
                    const auto moved = [limbs = phraseLimbs] (Limb l) {
                        const bool foot = l == Limb::RightFoot || l == Limb::LeftFoot;
                        return limbs == PhraseLimbs::All || (limbs == PhraseLimbs::Feet) == foot;
                    };
                    // The limbs the phrase leaves alone play the host's bar as usual.
                    if (phraseLimbs != PhraseLimbs::All)
                    {
                        bar = composeBarInSection (*st, *pe, params.power, barSeed (grooveKey), pattern);
                        bar.groove.erase (std::remove_if (bar.groove.begin(), bar.groove.end(),
                                                          [&] (const Event& e) { return moved (e.limb); }),
                                          bar.groove.end());
                    }
                    for (std::uint64_t cell = from / cellTicks; cell * cellTicks < to; ++cell)
                    {
                        const auto played =
                            composeBarInSection (*cellStyle, *pe, params.power,
                                                 barSeed (partKey ^ (0x9E3779B97F4A7C15ull * (cell + 1))), pattern);
                        for (auto e : played.groove)
                        {
                            const std::uint64_t at = cell * cellTicks + e.tick;
                            if (at < from || at >= to || ! moved (e.limb)) continue;
                            e.tick = (std::uint16_t) (at - from);
                            bar.groove.push_back (e);
                        }
                    }
                    if (phraseLimbs != PhraseLimbs::All) resolvePlayability (bar.groove);
                    bar.seed = barSeed (grooveKey);
                }
                else
                    bar = composeBarInSection (*st, *pe, params.power, barSeed (grooveKey), pattern);
                // The style options the part turned up (shared by the link group); an option's
                // cells are its own bar's, so they apply only in the style's own grid.
                if (! head.styleOptions.empty() && cellTicks == 0)
                    applyStyleOptions (bar.groove, *st, head.styleOptions, barSeed (grooveKey), ownGrid);
                // Half time, shared by the link group: the groove only,
                // before a fill takes over its beats.
                // A mood may ask for it too.
                if (head.halfTime || pe->moodHalfTime) applyHalfTime (bar.groove, barTicks (*st));
                bounded (bar.groove); // the drummer's groove (its style options included)
                // Stop-time: the band hits each downbeat together and leaves the bar silent; the
                // drummer marks the hit with the kick and a crash. A fill may still close the part.
                if (part.kind == SectionKind::StopTime)
                {
                    const auto vel = (std::uint8_t) std::clamp ((int) std::lround (88.0f + 36.0f * heardPower), 1, 127);
                    bar.groove.clear();
                    // Only the voices the style plays: its crash, else its other crash, else none.
                    const auto cap = styleCapacity (*st);
                    std::vector<std::pair<Piece, Limb>> hit;
                    if (cap.count (Piece::Kick)) hit.emplace_back (Piece::Kick, Limb::RightFoot);
                    for (const Piece c : { Piece::Crash1, Piece::Crash2 })
                        if (cap.count (c))
                        {
                            hit.emplace_back (c, Limb::RightHand);
                            break;
                        }
                    for (const auto& [piece, limb] : hit)
                    {
                        if (pe->soundless) break; // a silent drummer stays silent
                        Event e;
                        e.tick = 0;
                        e.piece = piece;
                        e.limb = limb;
                        e.velocity = vel;
                        e.priority = 9;
                        bar.groove.push_back (e);
                    }
                }
                // Fill at a part boundary, gated by the part's RF/TF flags
                // (0 = inherit style default, 1 = force on, 2 = force off).
                const auto fillLen = (std::uint32_t) std::max<std::uint8_t> (1, st->fillRules.lengthBars);
                const auto fk = structure.fillKindAt (static_cast<std::uint32_t> (barIndex), fillLen);
                auto wants = [] (std::uint8_t flag, bool styleDefault) {
                    return flag == 1 ? true : flag == 2 ? false : styleDefault;
                };
                // Fill flags are shared across a linked group: read them off the
                // group head (0 = inherit style default, 1 = force on, 2 = force off).
                const Part& fh = structure.parts()[structure.groupHead (*pi)];
                const bool doFill = (fk == SongStructure::FillAt::Transition && wants (fh.transitionFill, true))
                    || (fk == SongStructure::FillAt::Repetition && wants (fh.repetitionFill, false));
                // A simpler song keeps its fills simpler, none near the top; the song's last bar
                // takes a one-beat fill before the final hit (none before a fade; a big ending's
                // roll stands for its fills).
                if (doFill && ! countInBar && ! pickupBar && simplify < 0.85f && bigStep == 0
                    && ! (lastBar && songEnding == Ending::Fade))
                {
                    // Resolve the fill dials: drummer defaults -> part override ->
                    // linked head's override.
                    FillDials dials = structure.resolveFillDials (*pi, pe->fillDefaults);
                    // A repetition fill (inside the part) has its own length and type.
                    if (fk == SongStructure::FillAt::Repetition)
                    {
                        dials.lengthBeats = dials.repetitionLengthBeats;
                        dials.fillType = dials.repetitionFillType;
                    }
                    dials.simplify = std::max (dials.simplify, simplify);
                    if (lastBar && ! pe->percussionist) // a percussionist ends on its own figure (a tihai)
                    {
                        dials.lengthBeats = 1;
                        dials.lengthVary = 0.0f;
                    }
                    auto fill = composeFill (*st, *pe, params.power, barSeed (structure.seedKey (barIndex)),
                                             dials.powerProfile, dials);
                    bounded (fill.events); // the drummer's fill: the same velocity law as its groove
                    for (auto& e : fill.events) e.origin = NoteOrigin::Fill;
                    // Its crash lands on the next bar; the song's last bar leaves that to the ending.
                    std::vector<Event> landing;
                    if (fill.landing && ! lastBar) landing.push_back (*fill.landing);
                    bounded (landing);
                    for (auto& e : landing) e.origin = NoteOrigin::Fill;
                    if (! fill.events.empty())
                    {
                        // The fill takes over from its start tick: the groove plays
                        // the beats before it (Length), and a Groove
                        // fill keeps the groove's hi-hat throughout. Then
                        // one stroke per limb per tick, the fill winning a clash
                        // (higher priority).
                        const bool keepHat = dials.fillType == FillType::Groove;
                        const auto hats = familyOf (Piece::ClosedHat); // closed, half open, open, foot
                        const auto isHat = [&hats] (Piece p) {
                            return std::find (hats.begin(), hats.end(), p) != hats.end();
                        };
                        std::vector<Event> merged;
                        // A stop-time bar keeps its downbeat hit: the fill follows it.
                        const bool stopTime = part.kind == SectionKind::StopTime;
                        for (const auto& e : bar.groove)
                            if (e.tick < fill.startTick || (keepHat && isHat (e.piece)) || (stopTime && e.tick == 0))
                                merged.push_back (e);
                        merged.insert (merged.end(), fill.events.begin(), fill.events.end());
                        // The open-hat lead-in: the groove's hi-hat opens into the fill, on its last
                        // stroke before it (Opening 0) up to over the whole beat before it (Opening 1,
                        // half open, then open on the last).
                        // Only where the groove plays its hi-hat there, and the drummer may open it.
                        const auto canPlay = playerCapacity (*st, *pe);
                        if (fill.openHatLead && fill.startTick > 0 && canPlay.count (Piece::OpenHat))
                        {
                            const auto beat = (std::uint16_t) std::max (
                                1, (int) barTicks (*st) / std::max (1, (int) st->timeSignature.first));
                            const auto eighth = (std::uint16_t) std::max (1, beat / 2);
                            const auto span = (std::uint16_t) std::lround (
                                eighth + std::clamp (dials.openHatOpening, 0.0f, 1.0f) * (float) (beat - eighth));
                            const std::uint16_t from = fill.startTick > span ? fill.startTick - span : 0;
                            const auto timeHat = [&] (const Event& e) {
                                return e.tick >= from && e.tick < fill.startTick
                                    && (e.piece == Piece::ClosedHat || e.piece == Piece::HalfOpenHat);
                            };
                            Event* last = nullptr;
                            for (auto& e : merged)
                                if (timeHat (e) && (last == nullptr || e.tick > last->tick)) last = &e;
                            const bool half = canPlay.count (Piece::HalfOpenHat) != 0;
                            for (auto& e : merged)
                                if (timeHat (e))
                                {
                                    if (&e == last)
                                        e.piece = Piece::OpenHat;
                                    else if (half)
                                        e.piece = Piece::HalfOpenHat;
                                }
                        }
                        resolvePlayability (merged);
                        bar.groove = std::move (merged);
                        bar.isFill = true;
                        fillFrom = fill.startTick;
                        if (! landing.empty()) bar.landing = landing.front();
                    }
                }
                // Per-part pocket: resolved feel for THIS part
                // (or its link head), without touching the drummer. Absorbs the old
                // per-row shuffle + timing offset (no duplicate parameters). pocketMs
                // shifts every hit; timing/power vary add seed-deterministic jitter;
                // shuffle delays the off-beats of the grid.
                if (auto pk = structure.resolvePocket (*pi))
                {
                    dp::Rng prng (barSeed (structure.seedKey (barIndex)) ^ 0x90C7E7ULL);
                    for (auto& ev : bar.groove)
                    {
                        ev.microTimingMs += pk->pocketMs;
                        if (pk->timingVary > 0.0f)
                            ev.microTimingMs += prng.range (-1.0f, 1.0f) * pk->timingVary * 20.0f;
                        if (pk->powerVary > 0.0f)
                        {
                            const float d = prng.range (-1.0f, 1.0f) * pk->powerVary * 30.0f;
                            ev.velocity = (std::uint8_t) std::clamp ((float) ev.velocity + d, 1.0f, 127.0f);
                        }
                    }
                }
            } // end meterOk
            // Simplify: fewer notes, never softer -- the groove, not the fill (its dials simplified it).
            // An Intro plays a sober groove: at least half simplified (no ghost, tom or 16th).
            const float grooveSimplify = isIntro ? std::max (simplify, kIntroSimplify) : simplify;
            if (grooveSimplify > 0.0f && ! pe->soundless)
            {
                std::vector<Event> fillNotes;
                for (const auto& e : bar.groove)
                    if (e.tick >= fillFrom) fillNotes.push_back (e);
                bar.groove.erase (std::remove_if (bar.groove.begin(), bar.groove.end(),
                                                  [fillFrom] (const Event& e) { return e.tick >= fillFrom; }),
                                  bar.groove.end());
                simplifyIn (bar.groove, barIndex, grooveSimplify, pe->percussionist);
                bar.groove.insert (bar.groove.end(), fillNotes.begin(), fillNotes.end());
            }

            // A wave's last bar: one big hit on the downbeat (the kick and a crash, else the lowest
            // tom), then silence until the next wave.
            if (swell.hit && ! pe->soundless)
            {
                bar.groove.erase (
                    std::remove_if (bar.groove.begin(), bar.groove.end(), [] (const Event& e) { return e.tick != 0; }),
                    bar.groove.end());
                bar.isFill = false;
                bar.landing.reset();
                const auto cap = gestureCapacity (*st);
                const auto has = [&] (Piece p) {
                    return std::any_of (bar.groove.begin(), bar.groove.end(),
                                        [p] (const Event& e) { return e.piece == p; });
                };
                const auto add = [&] (Piece p, Limb limb, float base, float span) {
                    Event e;
                    e.tick = 0;
                    e.piece = p;
                    e.limb = limb;
                    e.velocity = (std::uint8_t) std::clamp (base + span * heardPower, 1.0f, 127.0f);
                    e.priority = 9;
                    bar.groove.push_back (e);
                };
                if (! has (Piece::Kick) && cap.count (Piece::Kick)) add (Piece::Kick, Limb::RightFoot, 85.0f, 40.0f);
                if (! has (Piece::Crash1) && ! has (Piece::Crash2))
                {
                    if (const auto crash = substitutePiece (Piece::Crash1, cap))
                        add (*crash, Limb::RightHand, 85.0f, 40.0f);
                    else if (const auto tom = substitutePiece (Piece::FloorTom, cap))
                        add (*tom, Limb::RightHand, 85.0f, 40.0f);
                }
                resolvePlayability (bar.groove);
            }
            // A Soundless drummer plays nothing -- no count-in, roll or crash either.
            if ((countInBar || pickupBar || rideBar || crashIn || bigStep > 0) && ! pe->soundless)
            {
                const std::vector<std::uint8_t>* grp = st->beatGrouping ? &*st->beatGrouping : nullptr;
                const auto pulses = countInPulses (params.sigNum, params.sigDen,
                                                   playbackSubdivision (*st, params.sigNum, params.sigDen), grp);
                const auto cap = gestureCapacity (*st); // the landing crash every kit has
                if (rideBar) applyRideBody (bar.groove, cap);
                // A hi-hat count-in in a style with no hi-hat (brushes) counts on the sticks.
                if (countInBar && pulses)
                    bar.groove = countInEvents (*pulses,
                                                intro.countIn == CountIn::Hihat && ! cap.count (Piece::ClosedHat)
                                                    ? CountIn::Sticks
                                                    : intro.countIn,
                                                heardPower);
                if (pickupBar && pulses && ! pulses->ticks.empty())
                {
                    // The drummer's gesture, simpler in a simpler song or with sparse fills.
                    const float density = structure.resolveFillDials (*pi, pe->fillDefaults).densityScale;
                    addPickup (bar.groove, introPickupFor (intro.pickup, simplify, density), pulses->ticks.back(),
                               pulses->ticksPerBar, cap, heardPower);
                }
                if (bigStep > 0 && pulses && pulses->ticks.size() > 1)
                {
                    // The roll covers more of each bar of the ending, the whole bar after its
                    // downbeat on the last one.
                    const auto n = (std::uint32_t) pulses->ticks.size() - 1;
                    const auto covered = std::max<std::uint32_t> (1, (n * bigStep + endBars - 1) / endBars);
                    addPickup (bar.groove, IntroPickup::Toms, pulses->ticks[n + 1 - covered], pulses->ticksPerBar, cap,
                               heardPower);
                }
                if (crashIn || bigStep > 0)
                {
                    // Land the roll (or mark a big ending's bar): a crash (and a kick) on the downbeat.
                    for (const Piece c : { Piece::Crash1, Piece::Crash2 })
                        if (cap.count (c))
                        {
                            Event e;
                            e.tick = 0;
                            e.limb = Limb::RightHand;
                            e.piece = c;
                            e.velocity = (std::uint8_t) std::clamp (80.0f + 40.0f * heardPower, 1.0f, 127.0f);
                            e.priority = basePriority (c);
                            bar.groove.push_back (e);
                            break;
                        }
                    const bool kickOnOne = std::any_of (bar.groove.begin(), bar.groove.end(), [] (const Event& e) {
                        return e.tick == 0 && (e.piece == Piece::Kick || e.piece == Piece::Kick2);
                    });
                    if (! kickOnOne && cap.count (Piece::Kick))
                    {
                        Event k;
                        k.tick = 0;
                        k.limb = Limb::RightFoot;
                        k.piece = Piece::Kick;
                        k.velocity = (std::uint8_t) std::clamp (85.0f + 35.0f * heardPower, 1.0f, 127.0f);
                        k.priority = basePriority (Piece::Kick);
                        bar.groove.push_back (k);
                    }
                    resolvePlayability (bar.groove); // the crash takes the right hand on 1
                }
            }
            // The sticks the hands hold, over the whole bar (its groove, fill, roll and crash).
            applySticks (bar.groove, sticksFor (*st, *pe));
            if (bar.landing)
            {
                std::vector<Event> one{ *bar.landing };
                applySticks (one, sticksFor (*st, *pe));
                bar.landing = one.front();
            }
        }
        else if (barIndex == structure.totalBars())
        {
            // The song ends on a final hit (the Ending part's end
            // crash): kick and crash on the downbeat after the last bar, then
            // silence. In the last part's style and with its drummer; no crash
            // when that part's fill is set never to crash.
            const std::size_t last = structure.size() - 1;
            const StyleDef* st = &style;
            const PersonaDef* pe = &persona;
            if (const auto id = structure.resolveStyleOverride (last); ! id.empty())
                if (auto it = ovStyles.find (id); it != ovStyles.end() && sameGrid (it->second, style))
                    st = &it->second;
            if (const auto id = structure.resolvePersonaOverride (last); ! id.empty())
                if (auto it = ovPersonas.find (id); it != ovPersonas.end()) pe = &it->second;
            if (! pe->soundless)
            {
                const auto cap = gestureCapacity (*st); // the crash every kit has, unless avoided
                const auto hit = [&] (Piece piece, Limb limb, float base, float span) {
                    Event e;
                    e.tick = 0;
                    e.limb = limb;
                    e.piece = piece;
                    e.velocity = (std::uint8_t) std::clamp (base + span * heardPower, 1.0f, 127.0f);
                    e.priority = basePriority (piece);
                    bar.groove.push_back (e);
                };
                // The ending: a kick, with a crash (a big ending's last one too), with the snare (a
                // dry stop); a fade has none.
                if (songEnding != Ending::Fade)
                    if (const auto kick = substitutePiece (Piece::Kick, cap))
                        hit (*kick, Limb::RightFoot, 85.0f, 35.0f);
                if (songEnding == Ending::Crash || songEnding == Ending::Big)
                    if (const auto crash = substitutePiece (Piece::Crash1, cap))
                        hit (*crash, Limb::RightHand, 80.0f, 40.0f);
                if (songEnding == Ending::Stop)
                    if (const auto snare = substitutePiece (Piece::Snare, cap))
                        hit (*snare, Limb::LeftHand, 80.0f, 40.0f);
                // The last part's sticks: a brush ballad ends on a brushed crash.
                applySticks (bar.groove, sticksFor (*st, withPartMoods (*pe, structure, last, songMood)));
            }
        }
        // else: further past the end -> empty bar (silence, no loop).
        // A percussionist leaves the drums to the drummer, in every pass (its fills, intro and
        // final hit too), not only in its groove.
        {
            const auto playerOf = [&] (std::size_t i) -> const PersonaDef& {
                const std::string id = structure.resolvePersonaOverride (i);
                if (! id.empty())
                    if (auto it = ovPersonas.find (id); it != ovPersonas.end()) return it->second;
                return persona;
            };
            const PersonaDef& player = here ? playerOf (*here)
                : structure.empty()         ? persona
                                            : playerOf (structure.size() - 1);
            if (player.percussionist)
                bar.groove.erase (std::remove_if (bar.groove.begin(), bar.groove.end(),
                                                  [] (const Event& e) { return ! isPercussionistPiece (e.piece); }),
                                  bar.groove.end());
            // A mood with no cymbal plays none, in every pass (groove, fill, count-in, roll, ending)
            // and in the crash its fill lands on the next bar; a locked bar keeps what it froze.
            const bool noCymbals =
                structure.empty() ? songNoCymbals : partMoodsOf (here ? *here : structure.size() - 1).noCymbals;
            if (noCymbals && ! bar.frozen && ! player.soundless)
            {
                const std::vector<std::uint8_t>* grp = style.beatGrouping ? &*style.beatGrouping : nullptr;
                const auto pulses = countInPulses (params.sigNum, params.sigDen,
                                                   playbackSubdivision (style, params.sigNum, params.sigDen), grp);
                std::set<Piece> cap = kit ? kitActivePieces (*kit) : gestureCapacity (style);
                if (! kit) cap.insert (Piece::Cowbell); // MIDI out: the sampler has one
                const std::vector<std::uint16_t> ticks = pulses ? pulses->ticks : std::vector<std::uint16_t>{};
                applyNoCymbals (bar.groove, ticks, cap);
                if (bar.landing)
                {
                    std::vector<Event> one{ *bar.landing };
                    applyNoCymbals (one, ticks, cap); // a skin hit on the downbeat (its kick: the bar's)
                    bar.landing.reset();
                    for (const auto& e : one)
                        if (e.limb == Limb::RightHand) bar.landing = e;
                }
            }
        }
        if (performance) return bar; // what a lock freezes: the drummer's bar, before the kit
        // The part's 2nd kick and snare: a choice of drums, like the kit (so a
        // locked part follows it too).
        if (here && structure.parts()[*here].secondKickSnare) applySecondKickSnare (bar.groove, kit.get());
        // The kit: what the drummer wanted becomes what the kit can play.
        if (kit) applyKitRouting (bar.groove, *kit);
        applyPercLimit (bar.groove, params.percLimit);
        // Global Timing slider: shift every hit off the beat by up to
        // +-20 ms. Negative = rushed (ahead), positive = laid back (behind).
        if (params.timing != 0.0f)
        {
            const float off = std::clamp (params.timing, -1.0f, 1.0f) * 20.0f;
            for (auto& ev : bar.groove) ev.microTimingMs += off;
            if (bar.landing) bar.landing->microTimingMs += off;
        }
        if (bar.landing && kit)
        {
            // The landing crash, through the same kit (a kit with no crash plays its stand-in).
            std::vector<Event> one{ *bar.landing };
            applyKitRouting (one, *kit);
            bar.landing = one.empty() ? std::nullopt : std::optional<Event> (one.front());
        }
        // The user's notes: applied again to every recomposed bar, so they stay; after everything
        // else so an edit wins its row, then through the kit and the Timing slider as the rest.
        if (const auto mine = resolveEdits (edits, structure, barIndex); ! mine.empty())
        {
            applyEdits (bar, mine);
            if (kit) applyKitRouting (bar.locked, *kit);
            if (params.timing != 0.0f)
                for (auto& ev : bar.locked) ev.microTimingMs += std::clamp (params.timing, -1.0f, 1.0f) * 20.0f;
        }
        return bar;
    };
    // Feel and pocket vary jitter each event on its own: bound how close it
    // pushes one limb's strokes -- across the bar line too, against the RAW
    // previous bar, so a bar is the same whatever window composed it -- then
    // re-pin grace notes (and drop orphans: an edit can remove a flam's stroke).
    // The grid is playback's: the global style in the bar's meter.
    // A fill's crash lands on the next bar's downbeat, unless that bar already crashes there.
    const auto land = [] (Bar& bar, const Bar& before) {
        // A silent bar (Soundless, past the end) stays so; a locked bar plays what it froze.
        if (! before.landing || bar.groove.empty() || bar.frozen) return;
        if (std::any_of (bar.groove.begin(), bar.groove.end(), [] (const Event& e) {
                return e.tick == 0
                    && (e.piece == Piece::Crash1 || e.piece == Piece::Crash2 || e.piece == Piece::China
                        || e.piece == Piece::Splash);
            }))
            return;
        bar.groove.push_back (*before.landing);
        resolvePlayability (bar.groove); // the crash takes the right hand on 1
    };
    if (performance)
    {
        // shortcut: a lock freezes the crash a bar receives, not the one its last fill sends (FrozenBar
        // keeps no landing): the bar after a locked part's fill does not crash. Store it if it matters.
        Bar previous = baseBar > 0 ? rawBar (baseBar - 1) : Bar{};
        for (std::size_t i = 0; i < count; ++i)
        {
            Bar bar = rawBar (baseBar + i);
            Bar landed = bar;
            land (landed, previous);
            previous = std::move (bar);
            cache->bars.push_back (std::move (landed));
        }
        return cache;
    }
    // The swing of a bar: its part's (the pocket's shuffle), else its style's own. Applied after
    // the limb checks, on playback's grid: the off-beats sit there by design, they are not
    // jitter for the limbs to pull back.
    const auto applySwing = [&] (std::uint64_t barIndex, std::vector<Event>& groove) {
        std::uint8_t mode = 0;
        float depth = 0.0f;
        const StyleDef* st = &style;
        std::optional<PartPocket> pk;
        if (const auto pi = structure.partAtNoLoop (static_cast<std::uint32_t> (barIndex)))
        {
            pk = structure.resolvePocket (*pi);
            if (const auto id = structure.resolveStyleOverride (*pi); ! id.empty())
                if (auto it = ovStyles.find (id); it != ovStyles.end() && sameGrid (it->second, style))
                    st = &it->second;
        }
        if (pk && pk->shuffle != kShuffleFromStyle)
        {
            mode = pk->shuffle;
            depth = pk->shuffleDepth;
        }
        else if (st->swing > 0.0f)
        {
            mode = st->swingNote == 16 ? 2 : 1;
            depth = st->swing;
        }
        if (mode == 0) return;
        const auto p = paramsFor (barIndex);
        const auto g = gridOf (barIndex);
        const unsigned num = p.sigNum, den = p.sigDen;
        if (num == 0 || (g.ticks * den) % (4u * num) != 0) return;
        applyShuffle (groove, (std::uint16_t) (g.ticks * den / (4u * num)), mode, depth, g.msPerTick);
    };
    // At a fast tempo each limb also keeps only what it can sustain (16th hats
    // become 8ths), against the RAW next bar's downbeat across the bar line --
    // a locked part too, at the tempo it is played at (its frozen notes are raw).
    // Each raw bar with the crash the fill before it lands, so the limbs see it across the bar line.
    Bar previous = baseBar > 0 ? rawBar (baseBar - 1) : Bar{};
    Bar raw = rawBar (baseBar);
    if (baseBar > 0) land (raw, previous);
    for (std::size_t i = 0; i < count; ++i)
    {
        Bar next = rawBar (baseBar + i + 1);
        land (next, raw);
        Bar bar = raw;
        const auto g = gridOf (baseBar + i);
        limitToTempo (bar.groove, g.msPerTick, g.ticksPerBeat, &next.groove, g.ticks);
        limitLimbJitter (bar.groove, baseBar + i > 0 ? &previous.groove : nullptr,
                         baseBar + i > 0 ? gridOf (baseBar + i - 1).ticks : 0, g.msPerTick);
        applySwing (baseBar + i, bar.groove);
        // Across the bar line too: a swung last stroke gives way to the next bar's downbeat.
        keepHumanGaps (bar.groove, g.msPerTick, g.ticksPerBeat, &next.groove, g.ticks);
        cache->bars.push_back (std::move (bar));
        previous = std::move (raw);
        raw = std::move (next);
    }
    return cache;
}

void ComposeWorker::reconfigure (StyleDef style, PersonaDef persona)
{
    {
        std::lock_guard<std::mutex> lk (m_);
        style_ = std::move (style);
        persona_ = std::move (persona);
        dirty_ = true;
        forceRecompose_ = true; // recompose even if bar/params are unchanged
    }
    cv_.notify_one();
}

void ComposeWorker::reconfigureStructure (SongStructure structure)
{
    {
        std::lock_guard<std::mutex> lk (m_);
        structure_ = std::move (structure);
        dirty_ = true;
        forceRecompose_ = true;
    }
    cv_.notify_one();
}

void ComposeWorker::setSongMood (std::string id)
{
    {
        std::lock_guard<std::mutex> lk (m_);
        if (songMood_ == id) return;
        songMood_ = std::move (id);
        dirty_ = true;
        forceRecompose_ = true;
    }
    cv_.notify_one();
}

void ComposeWorker::setKit (std::shared_ptr<const KitDef> kit)
{
    {
        std::lock_guard<std::mutex> lk (m_);
        kit_ = std::move (kit);
        dirty_ = true;
        forceRecompose_ = true;
    }
    cv_.notify_one();
}

void ComposeWorker::setPercussionStyle (std::optional<PercussionStyleDef> style)
{
    {
        std::lock_guard<std::mutex> lk (m_);
        percussionStyle_ = std::move (style);
        dirty_ = true;
        forceRecompose_ = true;
    }
    cv_.notify_one();
}

void ComposeWorker::setOverrides (std::map<std::string, StyleDef> styles, std::map<std::string, PersonaDef> personas,
                                  std::map<std::string, PercussionStyleDef> percussion)
{
    {
        std::lock_guard<std::mutex> lk (m_);
        overrideStyles_ = std::move (styles);
        overridePersonas_ = std::move (personas);
        overridePercussion_ = std::move (percussion);
        dirty_ = true;
        forceRecompose_ = true;
    }
    cv_.notify_one();
}

void ComposeWorker::setBarEdits (BarEdits edits)
{
    {
        std::lock_guard<std::mutex> lk (m_);
        barEdits_ = std::move (edits);
        dirty_ = true;
        forceRecompose_ = true;
    }
    cv_.notify_one();
}

void ComposeWorker::run()
{
    std::uint64_t seen = reqSeq_.load (std::memory_order_acquire); // dirty_ starts true: first pass composes
    auto poll = kRequestPoll;
    for (;;)
    {
        bool force = false;
        {
            std::unique_lock<std::mutex> lk (m_);
            // UI changes wake us (notify); audio requests are polled (they never notify).
            const auto due = [&] {
                return stop_ || dirty_ || reqSeq_.load (std::memory_order_acquire) != seen;
            };
            if (! cv_.wait_for (lk, poll, due))
            {
                poll = std::min (poll * 2, kIdlePoll); // nothing new: back off
                continue;
            }
            poll = kRequestPoll;
            if (stop_) return;
            dirty_ = false;
            force = forceRecompose_;
            forceRecompose_ = false;
        }
        const auto [seq, req] = readRequest();
        seen = seq;
        const std::uint64_t bar = req.bar;
        const ComposeParams params = req.params;

        // Skip work if the current cache already covers this request (unless a
        // reconfigure forced a recompose).
        auto cur = cache_.load();
        if (! force && covers (cur.get(), bar, params)) continue;

        // Centre the window a little behind the requested bar so look-ahead
        // covers upcoming bars; clamp at 0.
        const std::uint64_t base = bar > 1 ? bar - 1 : 0;
        // A jump (a locate, a loop, a trigger): the bar being played is not
        // composed at all. Publish the few bars around it first -- quick -- so
        // its downbeat is not lost while the whole window composes.
        // A host meter change is one too: until then the audio thread reads bars of the old meter.
        const bool jumped = ! cur || bar < cur->baseBar || bar + 1 >= cur->baseBar + cur->bars.size()
            || cur->params.sigNum != params.sigNum || cur->params.sigDen != params.sigDen;
        if (jumped && windowBars_ > 3) cache_.publish (composeBars (base, 3, params));
        cache_.publish (composeBars (base, windowBars_, params));
    }
}

bool ComposeWorker::covers (const BarCache* c, std::uint64_t bar, const ComposeParams& params) const
{
    const TimeMap* map = timeMap_.load (std::memory_order_acquire);
    const std::size_t meters = map ? map->meterVersion() : 0;
    return c != nullptr && c->params == params && c->meterVersion == meters && bar >= c->baseBar
        && bar + 1 < c->baseBar + c->bars.size();
}

void ComposeWorker::ensureComposed (std::uint64_t bar, ComposeParams params)
{
    request (bar, params); // the worker then finds it covered
    if (covers (cache_.load().get(), bar, params)) return;
    cache_.publish (composeBars (bar > 1 ? bar - 1 : 0, windowBars_, params));
}

} // namespace dp
