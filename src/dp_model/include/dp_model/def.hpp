// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Data definitions (Style, Persona, Kit, Bridge). POD-ish structs: optional
// fields are std::optional, tagged unions std::variant. Loading/validation lives in
// io.hpp; these are just the shapes.

#include "dp_model/domain.hpp"
#include "dp_model/tree.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace dp
{

// The schema version this build writes and understands (mute seed of a
// future v1 migration; no migration pre-v1).
inline constexpr std::uint32_t kCurrentSchemaVersion = 1;

// (numerator, denominator)
using TimeSig = std::pair<std::uint8_t, std::uint8_t>;

// --- Fill controls -------------------------------------------
// These are pure DATA (the drummer's fill defaults live on PersonaDef), so they
// belong in the model layer; the compose layer's fill generator consumes them.

// A fill's power profile over its length. Velocity DELTA.
enum class FillPowerProfile
{
    Constant,
    Straight,
    RampDown,
    RampDownHard,
    RampUp,
    Accented
};

// Tom-roll walking direction. Random picks per fill from its seed.
enum class TomDirection
{
    Down,
    Up,
    Random
};

// Fill type: how the fill relates to the groove.
//  FreeForm   — fully independent of the groove (default for transition fills).
//  Groove     — rhythm-like break using only kick/snare/toms, hat keeps playing.
//  GrooveFree — 80% groove, 20% free form.
//  BuildTom / BuildTomKick / BuildSnareTom — progressive 8th-note build-ups
//  that fill the whole bar regardless of length/focus.
enum class FillType
{
    FreeForm,
    Groove,
    GrooveFree,
    BuildTom,
    BuildTomKick,
    BuildSnareTom
};

// Stop mode: where a dramatic silence is inserted.
//  None     — no stop.
//  Downbeat — stop at the fill's start, fill composed after the gap.
//  LastBeat     — fill composed, then silenced from the last beat.
//  LastTwoBeats — silenced from the second-to-last beat.
enum class StopMode
{
    None,
    Downbeat,
    LastBeat,
    LastTwoBeats
};

// HH foot behaviour during the fill.
//  Off     — no pedal hat during the fill.
//  Quarter — a pedal-hat chick on each beat.
//  Eighth  — a pedal-hat chick on each eighth.
//  Backbeat — a chick on the backbeats (2 and 4), the swing drummer's foot.
enum class HihatFoot
{
    Off,
    Quarter,
    Eighth,
    Backbeat
};

// --- Intro -------
// How an Intro part opens the song. A drummer carries its own as
// `PersonaDef::introDefaults`; a part may override; linked parts inherit.

// The first Intro bar: a count-in in the host meter, or the groove.
enum class CountIn
{
    None,   // the first bar plays the groove
    Sticks, // sticks clicked on each pulse
    Hihat   // closed hi-hat on each pulse
};

// What the Intro's other bars play.
enum class IntroBody
{
    Groove, // the style's groove
    Ride    // ride time, no backbeat (hats move to the ride when the style has one)
};

// How the Intro's last pulse leads into the song (that bar takes no fill), then a crash on
// the next part's downbeat. Ranked by how much they play: Roll and Toms, then Flam and
// OpenHat, then Hit; a simpler song plays a gesture of a lower rank (introPickupFor).
enum class IntroPickup
{
    None,   // no gesture, no crash
    Roll,   // a crescendo snare roll
    Hit,    // one snare stroke
    Flam,   // a flam on the snare
    Toms,   // a run down the toms
    OpenHat // the hi-hat opening on the last eighth
};

struct IntroDials
{
    CountIn countIn{ CountIn::Sticks };
    IntroBody body{ IntroBody::Groove };
    IntroPickup pickup{ IntroPickup::Roll };

    bool operator== (const IntroDials& o) const noexcept
    { return countIn == o.countIn && body == o.body && pickup == o.pickup; }
    bool operator!= (const IntroDials& o) const noexcept { return ! (*this == o); }
};

// --- Ending -------
// How the song ends, after the last part. A drummer carries its own as
// `PersonaDef::outroDefaults`; a part may override (the last part's counts); linked parts inherit.
enum class Ending
{
    Hit,   // a kick on the downbeat after the last bar
    Crash, // kick and crash
    Stop,  // kick and snare together, a dry stop
    Big,   // a rock ending: crashes and a tom roll over the last bars, then the final crash
    Fade   // the last bars fade (softer, simpler), no final hit
};

constexpr std::uint8_t kMaxEndingBars = 4;

struct OutroDials
{
    Ending ending{ Ending::Crash };
    // The song's last bars the ending plays in (1..kMaxEndingBars): a big ending's roll grows
    // over them, a fade fades over them. The other endings play the groove and a one-beat fill.
    std::uint8_t bars{ 1 };

    bool operator== (const OutroDials& o) const noexcept { return ending == o.ending && bars == o.bars; }
    bool operator!= (const OutroDials& o) const noexcept { return ! (*this == o); }
};

/** @return the pickup's name in a file ("Roll"). */
inline const char* toString (IntroPickup p) noexcept
{
    constexpr const char* names[] = { "None", "Roll", "Hit", "Flam", "Toms", "OpenHat" };
    return names[(int) p];
}

/** @return the ending's name in a file ("Crash"). */
inline const char* toString (Ending e) noexcept
{
    constexpr const char* names[] = { "Hit", "Crash", "Stop", "Big", "Fade" };
    return names[(int) e];
}

// Fine fill controls, applied on top of the style's fill_rules. A
// drummer carries its own FillDials as `PersonaDef::fillDefaults` (the starting
// point); a part may override; linked parts inherit. 0 means NEVER for every
// additive dial (see fill_test "zero == never").
// The cymbal a fill's end crash lands on: the style's crash (Any), or one the drummer picks.
enum class EndCymbal
{
    Any,
    Crash1,
    Crash2,
    China,
    Splash
};

struct FillDials
{
    float densityScale{ 1.0f };
    float tomFocus{ 0.0f };
    float snareFocus{ 0.0f };
    float ghosts{ 0.0f };
    float stEmph{ 0.0f };
    float shuffle{ 0.0f };
    float uniformity{ 0.0f };
    float snareCrash{ 0.0f };
    float tomRange{ 1.0f };
    TomDirection tomDirection{ TomDirection::Down };
    float stop{ 0.0f };

    // --- Set A -----------------------------------
    std::uint8_t lengthBeats{ 0 };   // keep last N beats; 0 = whole bar
    float lengthVary{ 0.0f };        // +/- one beat jitter on lengthBeats
    float simplify{ 0.0f };            // thin density + collapse voices
    float doubleStrokes{ 0.0f };     // quieter same-hand 32nd echo
    float kickSingles{ 0.0f };       // kicks on empty ticks
    float kickDoubles{ 0.0f };       // 32nd kick double
    float kickCymbal{ 0.0f };        // cymbal atop a kick

    // --- Set B --------------------------
    float startCrash{ 0.0f };        // crash on the fill's first tick
    float endCrash{ 1.0f };          // downbeat crash (default always)
    float chimes{ 0.0f };            // triangle before the bar end
    float hatEnding{ 0.0f };         // open hat an eighth before the end
    float early{ 0.0f };             // end on the 4+
    float openHatIntro{ 0.0f };      // open hat an eighth before the fill

    // --- Set C --------------------------
    FillType fillType{ FillType::FreeForm };
    float modulation{ 0.0f };        // periodic velocity wobble
    StopMode stopMode{ StopMode::None };
    HihatFoot hihatFoot{ HihatFoot::Off };
    bool noGroove{ false };          // consumed by the worker's groove+fill merge
    float styleDrummerBalance{ 0.5f }; // 0 = style, 1 = drummer; biases density
    // Power mode: how loud the fill plays across its length
    // (Constant = the fill +20% over the groove, a ramp, or 8th accents).
    FillPowerProfile powerProfile{ FillPowerProfile::Constant };

    // --- The two kinds of fill ----------
    // lengthBeats and fillType are a TRANSITION fill's (into the next part); a REPETITION fill
    // (inside a part, at its repeats) has its own: shorter, and a groove fill by default.
    std::uint8_t repetitionLengthBeats{ 0 }; // 0 = whole bar; a drummer's file without it: lengthBeats
    FillType repetitionFillType{ FillType::Groove };
    float hatFocus{ 0.0f };       // how much the fill leans on the hi-hat
    float openHatOpening{
        0.0f
    }; // the open-hat lead-in: 0 one stroke an eighth before, 1 the hat opening over the beat
    EndCymbal endCymbal{ EndCymbal::Any }; // the end crash's cymbal
};

// Per-part pocket override (Feel stage). The three
// user-facing feel controls, applied PER PART without touching the drummer
// (that stays the persona module's job). Resolution mirrors FillDials:
// drummer feel -> part override -> linked head. `pocketMs` shifts every hit
// ahead(-)/behind(+) the beat; the two varies add timing/power fluctuation.
/** PartPocket::shuffle: the part plays the style's own swing (StyleDef::swing). */
inline constexpr std::uint8_t kShuffleFromStyle = 3;

struct PartPocket
{
    float pocketMs{ 0.0f };   // -50..+50, ahead(-)/behind(+) the beat (was Part.timingOffsetMs)
    float timingVary{ 0.0f }; // 0..1 extra timing fluctuation
    float powerVary{ 0.0f };  // 0..1 extra power fluctuation
    // 0 straight / 1 eighth / 2 sixteenth / kShuffleFromStyle: the style's own swing (the default).
    std::uint8_t shuffle{ kShuffleFromStyle };
    float shuffleDepth{ 0.0f };  // 0..1 (was Part.shuffleDepth)
};

// One instrument lane of a style: per-tick weights + velocity.
struct Lane
{
    Piece piece{};
    Limb limb{};
    std::vector<float> weights;                 // length == ticks per bar
    std::pair<std::uint8_t, std::uint8_t> velocity{ 0, 0 }; // (min, max)
    std::optional<std::vector<bool>> bias;      // None = all ticks allowed
    // Humanisation. velJitter 0..1: extra random jitter on top of
    // the (min,max) range -- 0 = mechanical (today), 1 = loose. velProfile: a
    // per-cell multiplier over the bar (e.g. downbeats louder); empty = flat.
    float velJitter{ 0.0f };
    std::vector<float> velProfile;
    // Commutable motifs for this voice. Each is a named alternate
    // `weights` with a selection weight; per bar the compose engine picks ONE
    // at random, weighted, deterministically by the bar seed. Empty = use the
    // base `weights` (today's behaviour). A chosen variant replaces `weights`
    // for that bar; velJitter/velProfile/bias still apply on top.
    struct Variant
    {
        std::string name;
        float weight{ 1.0f };
        std::vector<float> weights;
    };
    std::vector<Variant> variants;
    // A percussionist's lane may follow the style's groove instead of its own weights (the
    // reference's "lock to the drummer's kick or snare"): its weight on a cell of the style's grid
    // is the style's kick (snare, hi-hat or ride) weight there, times `amount`; Offbeat plays the
    // off-beat cells of the style's time-keeping where neither kick nor snare is certain. A
    // style's lane never follows.
    enum class Follow
    {
        None,
        Kick,
        Snare,
        Hat,
        Offbeat,
        Accent, // the drummer's sure kick and backbeat strokes (its heavy cells)
        Rest,   // only where the drummer is silent (no kick, backbeat nor time-keeping)
        Lane    // another lane of the part: where it struck followPiece at followMinVel or more
    };
    Follow follow{ Follow::None };
    float amount{ 1.0f };
    Piece followPiece{};             // follow="lane" lane="HandClap": the lane it follows (an earlier lane)
    std::uint8_t followMinVel{ 0 };  // minVel="90": only its strong strokes
    // euclid="k,n[,turn]": the weights are a rule, k strokes spread as evenly as can be over n steps,
    // started `turn` steps in (the euclidean rhythms; 7,12,7 is the 12/8 bembé bell). {0, 0, 0}: none.
    struct Euclid
    { std::uint8_t strokes{ 0 }, steps{ 0 }, turn{ 0 }; } euclid;
};

// Fill generation rules for a style.
struct FillRules
{
    std::uint8_t lengthBars{ 1 };
    float density{ 0.0f };
    std::vector<Piece> pieces;
};

// A musical style definition.
struct StyleDef
{
    std::uint32_t schemaVersion{ kCurrentSchemaVersion };
    std::string id;
    std::string displayName;
    std::string family;
    TimeSig timeSignature{ 4, 4 };
    std::vector<TimeSig> supportedTimeSignatures;
    std::optional<std::vector<std::uint8_t>> beatGrouping; // 7/8 => [2,2,3]
    std::uint16_t subdivision{ 16 };
    // The style's swing: how far its off-beats lean toward the triplet, 0 = straight, 1 = on the
    // triplet; on the eighths (swingNote 8) or the sixteenths (16). A part may play it straight.
    float swing{ 0.0f };
    std::uint8_t swingNote{ 8 };
    // What the hands hold: Single = sticks, Brush = brushes, Mallet = mallets (applySticks).
    Articulation sticks{ Articulation::Single };
    std::vector<Lane> lanes;
    FillRules fillRules;
    // What the genre tolerates BEYOND its lanes and fill pieces: pieces a drummer's
    // habits (accents, fills, tom patterns) may reach for. A jazz style leaves it
    // empty or short; a metal style lists the extra toms, the 2nd kick, the china.
    // Kick2 here means a double pedal is allowed. The kit decides what exists;
    // the reach decides what the style accepts; the drummer decides how much.
    std::vector<Piece> reach;
    // What the genre refuses among the gestures every drummer has on every kit
    // (gestureCapacity: the crash that marks a section, the hi-hat foot): a
    // brush bossa never strikes a stick crash.
    std::vector<Piece> avoid;
    std::vector<std::string> suggestedPersonas;
    // The style's named patterns (a one drop, a rockers): a pattern is the lanes' variants of
    // its name, played together; a lane with none of that name plays its own weights. Each bar
    // draws one by weight, or a part plays the one it names. Empty: each lane draws its own.
    struct Pattern
    {
        std::string name;
        float weight{ 1.0f };
    };
    std::vector<Pattern> patterns;
    // Choices the style offers a part, off until the part turns them up: the strokes of one
    // piece played on another (the hi-hat's time on the floor tom), or left out (`to` empty),
    // on every cell or on `cells` only (ticks of the style's bar). A part sets how much.
    struct Option
    {
        std::string name;
        Piece from{};
        std::optional<Piece> to;
        std::vector<std::uint16_t> cells;
    };
    std::vector<Option> options;
};

// --- Persona elements --------------------------------------------
// Each persona element kind is a struct; the set is a std::variant.

struct FeelElement
{
    std::map<Piece, float> pocketMsPerPiece;
    float timingStdMs{ 0.0f };
    float powerVary{ 0.0f };
    // How far the pocket reaches by the metric strength of the stroke's tick:
    // strong (on a beat), medium (the eighth between), weak (the others). A
    // stroke sits its piece's pocket ms x this factor, so a laid-back drummer
    // drags the off-beats more than the beat. 1,1,1 = the same everywhere.
    std::array<float, 3> strengthFactors{ 1.0f, 1.0f, 1.0f };
    // How much the hand marks the beat: 0 = every stroke of the hi-hat or ride as written, 1 = the
    // eighths between the beats 30 % softer and the sixteenths 50 % softer.
    float accentuation{ 0.0f };
};
struct RedirectionElement
{
    Piece from{};
    Piece to{};
    std::optional<float> whenPowerAbove;
};
struct LeadHandElement
{
    float threshold{ 0.0f };
    Piece routeTo{};
    // What the left foot does on the hi-hat once the hand has left it.
    HihatFoot foot{ HihatFoot::Off };
};
struct AutoCrossStickElement
{ float threshold{ 0.0f }; };
struct AutoRimshotElement
{
    float threshold{ 0.0f };
    Piece routeTo{};
};
struct ReductionElement
{ float curve{ 0.0f }; };
struct GhostLayerElement
{
    float density{ 0.0f };
    float syncopation{ 0.0f };
    float toms{ 0.0f }; // 0..1: ghost notes on the toms too, up to one a beat
};
struct TomPatternElement
{
    // The melodic tom motif woven into the GROOVE: (cell, tom piece) pairs.
    // `pattern` is the default shape. `altPatterns` are named alternate shapes;
    // when non-empty the compose engine picks ONE motif per bar (uniformly over
    // {pattern} + altPatterns), deterministically from the bar seed, so a
    // tom-centric drummer varies its fills-in-the-groove bar to bar instead of
    // repeating one frozen descent. Empty altPatterns = the fixed pattern every
    // bar (backward compatible). This is the persona-side sibling of a style
    // Lane's `variants`: same "commutable motif" idea, but for the drummer's
    // multi-piece tom line (a Lane holds a single piece, so a melodic
    // High->Low->Floor motif has to live here, not in a Lane variant).
    std::vector<std::pair<std::uint16_t, Piece>> pattern;
    struct AltPattern
    {
        std::string name;
        std::vector<std::pair<std::uint16_t, Piece>> pattern;
    };
    std::vector<AltPattern> altPatterns;
    std::uint8_t priority{ 0 };
    // Continuous tom roll woven into the GROOVE (not just the fixed pattern).
    // roll = density 0..1 of extra tom hits across the bar; amount scales their
    // velocity share. 0 = off (pattern-only, backward compatible).
    float roll{ 0.0f };
    float amount{ 0.0f };
};
// Move a groove voice onto a tom at/above a power threshold (e.g. "hats on tom"
// / "snare on tom" -- tribal, floor-tom patterns). from = the source voice.
struct TomRedirectElement
{
    enum class From
    {
        Hat,
        Snare
    } from{ From::Hat };
    Piece toTom{ Piece::FloorTom };
    float threshold{ 0.6f };   // redirect when power >= threshold
};
struct BiasElement
{
    Piece piece{};
    std::vector<bool> allowedTicks;
};
struct RudimentElement
{
    std::vector<RudimentKind> preferred;
    std::pair<Limb, Limb> limbs{ Limb::RightHand, Limb::LeftHand };
};
// Replace strong left-hand snare/tom hits with flams: a soft grace note one
// tick before the main hit (same piece). amount = probability 0..1 on eligible
// (accented) hits; minVel = the velocity above which a hit is "strong".
struct FlamElement
{
    float amount{ 0.5f };
    std::uint8_t minVel{ 100 };
};

// Accents: the drummer's additive ornaments -- what makes a groove "come alive"
// as it repeats (busier and more complex when the doses are higher). Each dose
// is 0..1 at a full-groove power; above it the drummer's `energy` raises it.
// Every accent stays inside the style's vocabulary and the bar.
struct AccentElement
{
    float cymbals{ 0.0f };      // a crash/splash on a strong kick stroke (at most one per bar)
    float openHats{ 0.0f };     // open the hat on off-beats (mostly the last one before the 1)
    float extraKicks{ 0.0f };   // a kick next to a kick (16th pushes / doubles), at most two per bar
    float trailingToms{ 0.0f }; // a short descending tom run after the last backbeat
    float minPower{ 0.4f };     // below this power no accent plays (decoration is for the upper range)
    // The bell comes with the ride; the two after only play what the style's
    // Reach lets in (and the kit has):
    float rideBell{ 0.0f };     // a ride hit on a beat becomes the bell (any style that rides the ride)
    float doubleKick{ 0.0f };   // a run of kicks alternates onto the 2nd kick drum (needs Kick2 in the reach)
    float layers{ 0.0f };       // a tambourine on free off-beats (needs Tambourine in the reach)
    float hatChatter{ 0.0f };   // soft sixteenths slipped between the hi-hat's eighths, some opened
    float gallop{ 0.0f };       // a kick right before a backbeat snare, where the foot is free
    float throwIns{ 0.0f };     // a soft snare and tom pair at the end of a beat, where the hands are free
    float leadingHats{ 0.0f };  // the hat stroke just before a backbeat snare opens (it leads into it)
};

// A piece added, skipped, or kept alone (every other piece skipped) at places the host meter
// defines: its beats (each beat in x/2 and x/4, each group head in x/8 and x/16), every other
// beat from the second (the backbeat), the third beat, the off-beats between the beats, or
// everywhere. Applied after the accents and the linear pass, so it has the last word on the
// groove (never on a fill).
struct PulseElement
{
    enum class Mode
    {
        Add,
        Skip,
        Keep
    };
    enum class Where
    {
        Beats,
        Backbeat,
        Beat3,
        Offbeats,
        All
    };
    Piece piece{ Piece::Kick };
    Mode mode{ Mode::Skip };
    Where where{ Where::All };
    float velocity{ 0.8f }; // an added stroke's velocity, 0..1 of full
};

// Linear playing: the hands leave the ticks the kick and the snare strike, so
// no two voices sound at once (the hat or ride steps aside, never the drums).
struct LinearElement
{
    float amount{ 1.0f }; // 0..1: the share of those doubled strokes that step aside
};

// Cycling: the groove repeats a cell of `bars` bars through each part (the
// fill still closes the part), as a hypnotic or ostinato player does.
struct CycleElement
{
    std::uint8_t bars{ 2 }; // 1..16
};

// Cross rhythm: the time hand (hi-hat or ride) plays `strokes` even strokes per bar against the
// host meter's beats while the kick and the snare keep the meter (six in 4/4 on a triplet grid:
// three against two). On a grid the bar does not divide by `strokes`, it plays a figure of three
// cells from each bar line instead (dotted eighths on sixteenths): a polymeter that restarts on
// every bar. The first stroke is the accent.
struct CrossElement
{
    std::uint8_t strokes{ 6 }; // 2..32
};

using PersonaElement = std::variant<FeelElement, RedirectionElement, LeadHandElement, AutoCrossStickElement,
                                    AutoRimshotElement, ReductionElement, GhostLayerElement, TomPatternElement,
                                    BiasElement, RudimentElement, TomRedirectElement, FlamElement, AccentElement,
                                    LinearElement, CycleElement, PulseElement, CrossElement>;

// Enabled/frozen wrapper around a persona element.
struct Element
{
    PersonaElement element;
    bool enabled{ true };  // default when absent: true
    bool frozen{ false };
};

// A mood: one of the drummer's other ways of playing, kept in the drummer's own file. It names
// only what it changes: each element is the drummer's <Element> with just the attributes it sets
// (its child steps or pockets, when given, replace the drummer's), and `fill` the <FillDefaults>
// attributes it sets. A habit the drummer lacks is added. A section mood (`section`) plays on top
// in every part of that section; a song mood is chosen for the song or a part. Applied by
// dp::withMood / dp::applyMoods (io.hpp), which use the file's own reader, so a patch means
// exactly what the same attribute means on the drummer.
/** Which limbs a phrase over the bar moves: all of them, the feet alone, or the hands alone. */
enum class PhraseLimbs : std::uint8_t
{
    All,
    Feet,
    Hands,
};

struct Mood
{
    std::string id;                    // short unique id (the identity, never the name)
    std::string name;                  // shown, translated when it is a shipped name; may be empty
    std::optional<SectionKind> section; // set: the mood of that section
    float powerBias{ 0.0f };           // added to the song's power
    float densityScale{ 1.0f };        // multiplies the groove's density
    bool halfTime{ false };            // the groove plays in half time, as a part's Half time does
    // cymbals="none": no cymbal at all, the hi-hat and ride time on the skins (the cowbell on the
    // beats), the crashes as a floor tom and kick together, the hi-hat foot a soft cross-stick.
    bool noCymbals{ false };
    // swell="4": the part plays in waves of this many bars (2..16, 0 none): each rises from soft
    // and sparse to full, then its last bar is one big hit on the downbeat and silence.
    std::uint8_t swellBars{ 0 };
    Articulation sticks{ Articulation::Single }; // Brush or Mallet: the hands hold them, over the style's
    // A phrase over the bar, as a part's (phrase="3/4" phraseLimbs="feet"): {0, 0} = none. A
    // part's own phrase wins over the mood's.
    std::pair<std::uint8_t, std::uint8_t> phrase{ 0, 0 };
    PhraseLimbs phraseLimbs{ PhraseLimbs::All };
    std::vector<Tree> elements;        // <Element kind="..." .../> patches
    std::optional<Tree> fill;          // <Fill .../> patch on the fill defaults
    // A percussionist's <Percussion piece=".." scale=".."/>: every groove lane of that piece (its
    // variants and its meters' lanes too, not the fill) has its weights, or its follow share,
    // times `scale`, never past 1 (0 mutes it).
    std::vector<Tree> percussion;
};

// A persona definition.
struct PersonaDef
{
    std::uint32_t schemaVersion{ kCurrentSchemaVersion };
    std::string id;
    std::string displayName;
    Category category{ Category::Generic };
    std::string description;
    std::string menuDesc;                 // default when absent: ""
    std::vector<TimeSig> preferredTimeSignatures;
    std::optional<std::string> recommendedKit;
    // The instruments it is written for, as a kit names its pads (instruments="Darbuka|Riq"): a
    // kit whose pads it plays carry one of these names suits it best (dp::suggestKits).
    std::vector<std::string> instruments;
    std::vector<Element> personality;
    std::vector<Mood> moods; // default when absent: none
    // Where the moods applied to this copy put the power and the density (dp::applyMoods sets
    // them; the drummer as written plays at 0 and 1). Not written to the file.
    float moodPowerBias{ 0.0f };
    float moodDensity{ 1.0f };
    bool moodHalfTime{ false }; // a mood applied plays the groove in half time
    bool moodNoCymbals{ false }; // a mood applied plays no cymbal (Mood::noCymbals)
    std::uint8_t moodSwellBars{ 0 }; // a mood applied plays in waves of this many bars (Mood::swellBars)
    Articulation moodSticks{ Articulation::Single }; // a mood applied hands it brushes or mallets
    // A mood applied phrases the groove over the bar ({0, 0} = none), moving these limbs.
    std::pair<std::uint8_t, std::uint8_t> moodPhrase{ 0, 0 };
    PhraseLimbs moodPhraseLimbs{ PhraseLimbs::All };
    // The drummer's own fill starting point (DRUMMER MODEL in the
    // 20k-feet diagram). A part may override; linked parts inherit. Absent in
    // XML -> neutral defaults.
    FillDials fillDefaults{};
    // How this drummer opens a song (Intro parts). Absent in XML -> a sticks
    // count-in, the groove, and a roll into the song.
    IntroDials introDefaults{};
    // How this drummer ends a song. Absent in XML -> kick and crash.
    OutroDials outroDefaults{};
    // a Soundless persona never produces any note (groove, fill or
    // ornament), whatever the settings -- a mute placeholder / starting point.
    bool soundless{ false };
    // A percussionist (XML role="percussion"; a drummer when absent): its own hand percussion
    // (isExtensivePercussion) plays in any style, not only where the style has those voices
    // -- percussion is a part of its own, apart from the drum set.
    bool percussionist{ false };
    // A percussionist's own playing (<Percussion>): lanes as a style's (weights per step, an
    // optional cell 0 < w < 1 comes in with Power, variants, velocities), authored on a grid of
    // stepsPerBeat steps a beat and laid on the bar's beats; `fill` replaces the lanes from a
    // fill's start. A rhythm that belongs to one meter (a 9/8 karsilama, a 10/8 samai) has its
    // own lanes (<Meter num den>), played instead of `lanes` in that host meter. Only a
    // percussionist has one.
    struct PercussionPart
    {
        struct MeterPart
        {
            std::pair<std::uint8_t, std::uint8_t> sig{ 4, 4 };
            std::vector<Lane> lanes;
        };
        std::uint8_t stepsPerBeat{ 4 };
        std::vector<Lane> lanes;
        std::vector<Lane> fill;
        std::vector<MeterPart> meters;
    } percussion;
    // How far this drummer escalates above a full-groove power (0..1): 0 keeps
    // the same groove and only plays louder; 1 roughly quadruples its accents,
    // ghosts and the style's optional hits at full power. The drummer's
    // character (which accents, which kit) still bounds what can appear.
    float energy{ 0.3f };
};

// A percussion style: the rhythm a percussionist plays (its lanes on the percussion slots and
// pieces, per meter, and its fill), chosen apart from the drum style it plays along with. The
// percussionist (a persona with role="percussion") brings only its manner: its feel, moods and
// fill dials (withPercussionStyle puts the two together).
struct PercussionStyleDef
{
    std::uint32_t schemaVersion{ kCurrentSchemaVersion };
    std::string id;
    std::string displayName;
    std::string family; // the picker's group
    std::string description;
    PersonaDef::PercussionPart part;
    std::vector<std::string> suggestedPersonas; // the percussionists it suits (a star in the picker)
};

/**
 * A percussionist playing a percussion style: its manner, the style's rhythm. A drummer (not a
 * percussionist) is returned as it is.
 * @param persona the player.
 * @param style the percussion style.
 * @return the player with the style's lanes, meters and fill.
 */
PersonaDef withPercussionStyle (PersonaDef persona, const PercussionStyleDef& style);

// --- Kit -------------------------------------------------------------------

// One pad of a kit: the piece it plays, the MIDI note it sends (before the
// bridge) and an optional label the user gave it ("" = the piece's own name).
/** A pad's stroke with another stick (Brush, Mallet): its own note and, maybe, its own sound. */
struct KitArticulation
{
    Articulation articulation{ Articulation::Brush };
    std::uint8_t note{ 0 };
    std::string voicePatch; // "" = MIDI only
};

struct KitPiece
{
    Piece piece{};
    std::uint8_t gmNote{ 0 };
    std::string label;
    std::string voicePatch; // the internal sound of this pad: a patch id; "" = MIDI only
    // The kit's own tuning of the pad over its sound: 0 an octave down, 0.5 as the sound is, 1 an octave
    // up (a kit of deeper toms is the same sounds, tuned down: no sample copied).
    float tune{ 0.5f };
    std::vector<KitArticulation> articulations; // its brush or mallet strokes, when it sounds them apart

    KitPiece() = default;
    KitPiece (Piece p, std::uint8_t note, std::string customLabel = {})
        : piece (p), gmNote (note), label (std::move (customLabel))
    {}
};

// What happens to a piece the kit does not play: it is muted, or its hits move
// to another pad of the kit. A piece with neither (absent from the kit) gets
// the engine's automatic stand-in (no hi-hat: the ride...).
enum class PadRouteMode
{
    Muted,
    Redirect
};

struct PadRoute
{
    Piece piece{};
    PadRouteMode mode{ PadRouteMode::Muted };
    Piece to{}; // the target pad, valid for Redirect only
};

enum class KitKind
{
    DrumPerc,
    DrumOnly,
    PercussionOnly
}; // default DrumPerc

// How long a cut sound takes to fade out: a closed hi-hat stops the open one at once (the
// default), a palm laid on a bayan takes longer.
inline constexpr float kDefaultChokeFadeMs = 5.0f;
inline constexpr float kMinChokeFadeMs = 1.0f;
inline constexpr float kMaxChokeFadeMs = 500.0f;
inline constexpr std::size_t kMaxKitChokeGroups = 32; // the audio thread's fixed table

// Pieces of a kit that cut each other's internal sound, as a hand damps a drum: a hit of one
// fades out the others still ringing. With cutBy, only the hits of those pieces cut the group's
// pieces (an SFZ off_by: the closed hi-hat cuts the open one, never the other way). With
// cutsItself, a hit of a piece also cuts its own ringing hits (a drum struck again stops its last
// stroke). The bridge's choke groups cut too; a kit's group fades at its own speed and wins.
struct KitChokeGroup
{
    std::vector<Piece> pieces;
    bool cutsItself{ false };
    float fadeMs{ kDefaultChokeFadeMs };
    std::vector<Piece> cutBy; // empty: any piece of the group cuts the others
};

struct KitDef
{
    std::uint32_t schemaVersion{ kCurrentSchemaVersion };
    std::string id;
    std::string displayName;
    std::vector<KitPiece> pieces;        // the pads that play
    std::vector<PadRoute> routes;        // muted / redirected pieces (never one of `pieces`)
    std::vector<KitChokeGroup> chokeGroups; // pieces that cut each other's sound
    KitKind kind{ KitKind::DrumPerc };   // default when absent
    std::string genre;                   // the picker sub-menu of a sound kit; "" for a MIDI-only kit

    /** Where a kit installed from the kit catalogue came from; all empty otherwise. */
    struct Origin
    {
        std::string catalogId, author, licence, source;
        std::string sha256; // of the file it was installed from (a newer catalogue file = a new version)
        // The SoundFont file a kit was made from, as the user knows it (the catalogue kit's name,
        // or the imported file's name): the kit picker's sub-menu under SoundFont (.sf2).
        std::string file;
        std::string map; // the catalogue's map it was installed with (catalogMapText), "" if none
    } origin;
    /**
     * Whether any pad has an internal voice. Computed, never stored: a kit is
     * "MIDI only" because none of its pads makes a sound.
     */
    bool hasSound() const
    {
        for (const auto& p : pieces)
            if (! p.voicePatch.empty()) return true;
        return false;
    }
};

std::string_view toString (KitKind) noexcept;
std::optional<KitKind> kitKindFromString (std::string_view) noexcept;

// --- Bridge ----------------------------------------------------------------

// Choke strategy: NoteOff, or ChokeCc(cc). Modelled as a kind + optional cc.
struct ChokeStrategy
{
    enum class Kind
    {
        NoteOff,
        ChokeCc
    } kind{ Kind::NoteOff };
    std::uint8_t cc{ 0 }; // valid only when kind == ChokeCc
};

// A bridge definition: internal GM note -> target product note.
struct BridgeDef
{
    std::uint32_t schemaVersion{ kCurrentSchemaVersion };
    std::string id;
    std::string displayName;
    std::uint8_t channel{ 10 };
    std::map<std::uint8_t, std::uint8_t> noteMap;
    std::map<std::pair<std::uint8_t, Articulation>, std::uint8_t> articulationMap;
    std::vector<std::vector<Piece>> chokeGroups;
    ChokeStrategy chokeStrategy;
    bool hihatUseCc{ false };            // default when absent: false
    std::uint8_t hihatCc{ 4 };           // default when absent: 4
};

} // namespace dp
