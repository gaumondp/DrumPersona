// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/meter_fit.hpp"

#include "dp_compose/compose.hpp" // playbackSubdivision, barTicks
#include "dp_compose/grid.hpp"    // defaultGrouping

#include <algorithm>
#include <array>

namespace dp
{

std::vector<std::uint8_t> meterGrouping (std::uint8_t num, std::uint8_t den,
                                         const std::vector<std::uint8_t>* styleGrouping)
{
    if (styleGrouping != nullptr && ! styleGrouping->empty())
    {
        int sum = 0;
        for (auto g : *styleGrouping) sum += g;
        if (sum == num) return *styleGrouping;
    }
    if (num == 0) return {};
    const bool pulses = den >= 8; // x/8, x/16: the beats are short pulses, felt in groups
    if (! pulses && (num <= 3 || num % 2 == 0)) return {}; // a plain x/4 or x/2: each beat its own
    if (num <= 3) return { num };
    if (num % 3 == 0) return std::vector<std::uint8_t> ((std::size_t) (num / 3), 3); // compound
    return defaultGrouping (num); // twos, closing with a three
}

namespace
{
// A bar seen as groups of pulses: a pulse is the beat in x/8 and x/16, a half
// (or a third, for a triplet style) of the beat in x/4 and x/2.
struct Layout
{
    std::vector<int> groups; // pulses per group
    int ticksPerPulse{ 0 };
    int ticks{ 0 };
};

// `perQuarter`: straight pulses per quarter in x/4 and x/2 -- 2 (eighths), or 4
// (sixteenths) when laid on an x/16 bar, so its hats keep their speed.
std::optional<Layout> layoutOf (std::uint8_t num, std::uint8_t den, int ticks,
                                const std::vector<std::uint8_t>* styleGrouping, bool triplet, int perQuarter = 2)
{
    if (num == 0 || ticks <= 0 || ticks % num != 0) return std::nullopt;
    const int perBeat = ticks / num;
    Layout l;
    l.ticks = ticks;
    if (den >= 8)
    {
        for (auto g : meterGrouping (num, den, styleGrouping)) l.groups.push_back (g);
        l.ticksPerPulse = perBeat;
        return l;
    }
    // x/4, x/2: each beat is a group of pulses (eighths, or triplet eighths).
    int pulses = (triplet ? 3 : perQuarter) * (4 / std::max<int> (den, 1));
    if (perBeat % pulses != 0) pulses = perBeat % 2 == 0 ? 2 : (perBeat % 3 == 0 ? 3 : 1);
    l.groups.assign (num, pulses);
    l.ticksPerPulse = perBeat / pulses;
    return l;
}

// The role of a group: the bar's first, an odd-numbered one (the backbeat), an even one.
int roleOf (std::size_t group) { return group == 0 ? 0 : (group % 2 == 1 ? 1 : 2); }

// One value per tick, learned by role on `from` and laid on `to`.
class RoleMap
{
public:
    /**
     * @param from The style's own bar.
     * @param to The host bar.
     * @param halfTime The style's backbeat sits on the third beat (role 2): a
     *        two-group host bar puts it on its second group, the bar's half.
     */
    RoleMap (const Layout& from, const Layout& to, bool halfTime) : from_ (from), to_ (to), halfTime_ (halfTime) {}

    /**
     * The mean of a per-tick value over the groups of one role.
     * @param src One value per tick of the style's own bar.
     * @param role 0 first group, 1 odd-numbered, 2 even-numbered.
     * @return The mean, 0 when the bar has no group of that role.
     */
    float meanOf (const std::vector<float>& src, int role) const
    {
        if (src.size() != (std::size_t) from_.ticks) return 0.0f;
        float sum = 0.0f;
        int n = 0, t = 0;
        for (std::size_t g = 0; g < from_.groups.size(); ++g)
            for (int k = 0; k < from_.groups[g] * from_.ticksPerPulse; ++k, ++t)
                if (roleOf (g) == role)
                {
                    sum += src[(std::size_t) t];
                    ++n;
                }
        return n > 0 ? sum / (float) n : 0.0f;
    }

    std::vector<float> map (const std::vector<float>& src) const
    {
        if (src.size() != (std::size_t) from_.ticks) return {};
        // cells[role][pos][sub]: the average over the bar's groups of that role.
        std::array<std::vector<std::vector<float>>, 3> sum, count;
        int t = 0;
        for (std::size_t g = 0; g < from_.groups.size(); ++g)
            for (int k = 0; k < from_.groups[g]; ++k)
                for (int s = 0; s < from_.ticksPerPulse; ++s, ++t)
                {
                    auto& rs = sum[(std::size_t) roleOf (g)];
                    auto& rc = count[(std::size_t) roleOf (g)];
                    if ((int) rs.size() <= k)
                    {
                        rs.resize ((std::size_t) k + 1, std::vector<float> ((std::size_t) from_.ticksPerPulse, 0.0f));
                        rc.resize ((std::size_t) k + 1, std::vector<float> ((std::size_t) from_.ticksPerPulse, 0.0f));
                    }
                    rs[(std::size_t) k][(std::size_t) s] += src[(std::size_t) t];
                    rc[(std::size_t) k][(std::size_t) s] += 1.0f;
                }
        std::vector<float> out ((std::size_t) to_.ticks, 0.0f);
        t = 0;
        for (std::size_t g = 0; g < to_.groups.size(); ++g)
        {
            // A role the source bar lacks (a 2/4 has no third group) takes the backbeat's, then the first's.
            int role = halfTime_ && to_.groups.size() == 2 && g == 1 ? 2 : roleOf (g);
            while (role > 0 && sum[(std::size_t) role].empty()) --role;
            const auto& rs = sum[(std::size_t) role];
            const auto& rc = count[(std::size_t) role];
            for (int k = 0; k < to_.groups[g]; ++k)
            {
                // A longer group repeats its last pulse ("and"): the 3rd eighth of a 3-group.
                const auto pk = (std::size_t) std::min<int> (k, (int) rs.size() - 1);
                for (int s = 0; s < to_.ticksPerPulse; ++s, ++t)
                {
                    if (rs.empty()) continue;
                    // The same place in the pulse, when the source grid has it.
                    const int scaled = s * from_.ticksPerPulse;
                    if (scaled % to_.ticksPerPulse != 0) continue;
                    const auto ps = (std::size_t) (scaled / to_.ticksPerPulse);
                    if (rc[pk][ps] > 0.0f) out[(std::size_t) t] = rs[pk][ps] / rc[pk][ps];
                }
            }
        }
        // A two-group bar has no lift group: the lift's beat (4/4 beat 3, a
        // waltz's third) becomes the pickup on the answer group's last pulse
        // -- 6/8 rock's kick on six, a waltz lilt -- instead of vanishing.
        if (to_.groups.size() == 2 && ! halfTime_ && ! sum[2].empty())
        {
            const int last = (to_.groups[0] + to_.groups[1] - 1) * to_.ticksPerPulse;
            for (int s = 0; s < to_.ticksPerPulse; ++s)
            {
                const int scaled = s * from_.ticksPerPulse;
                if (scaled % to_.ticksPerPulse != 0) continue;
                const auto ps = (std::size_t) (scaled / to_.ticksPerPulse);
                if (count[2][0][ps] > 0.0f)
                {
                    auto& v = out[(std::size_t) last + (std::size_t) s];
                    v = std::max (v, sum[2][0][ps] / count[2][0][ps]);
                }
            }
        }
        return out;
    }

private:
    Layout from_, to_;
    bool halfTime_;
};
} // namespace

std::optional<StyleDef> fitStyleToMeter (const StyleDef& style, std::uint8_t num, std::uint8_t den)
{
    if (style.timeSignature.first == num && style.timeSignature.second == den) return style;
    if (! meterIsSupported (num, den)) return std::nullopt;

    const int srcTicks = barTicks (style);
    const auto srcNum = style.timeSignature.first;
    const int srcPerBeat = srcNum > 0 && srcTicks % srcNum == 0 ? srcTicks / srcNum : 0;
    const bool triplet = style.timeSignature.second <= 4 && srcPerBeat % 2 != 0 && srcPerBeat % 3 == 0;
    const std::vector<std::uint8_t>* own = style.beatGrouping ? &*style.beatGrouping : nullptr;
    const auto from = layoutOf (srcNum, style.timeSignature.second, srcTicks, own, triplet, den >= 16 ? 4 : 2);

    const auto sub = playbackSubdivision (style, num, den);
    if (sub == 0) return std::nullopt;
    const int dstTicks = (int) num * sub / den;
    const auto groups = meterGrouping (num, den, own);
    const auto to = layoutOf (num, den, dstTicks, groups.empty() ? nullptr : &groups, triplet);
    if (! from || ! to) return std::nullopt;

    // Half time: the snare speaks more on the third beat than on the backbeat.
    float backbeat = 0.0f, third = 0.0f;
    const RoleMap probe (*from, *to, false);
    for (const auto& lane : style.lanes)
        if (lane.piece == Piece::Snare || lane.piece == Piece::SnareRimshot || lane.piece == Piece::SideStick)
        {
            backbeat += probe.meanOf (lane.weights, 1);
            third += probe.meanOf (lane.weights, 2);
        }
    const RoleMap roles (*from, *to, third > backbeat);
    StyleDef out = style;
    out.timeSignature = { num, den };
    out.subdivision = sub;
    out.supportedTimeSignatures = { { num, den } };
    out.beatGrouping = groups.empty() ? std::nullopt : std::optional<std::vector<std::uint8_t>> (groups);
    for (auto& lane : out.lanes)
    {
        lane.weights = roles.map (lane.weights);
        if (lane.weights.empty()) lane.weights.assign ((std::size_t) dstTicks, 0.0f); // a malformed lane: silent
        if (! lane.velProfile.empty()) lane.velProfile = roles.map (lane.velProfile);
        if (lane.bias)
        {
            const std::vector<float> b (lane.bias->begin(), lane.bias->end()); // true = 1, false = 0
            const auto m = roles.map (b);
            std::vector<bool> nb (m.size());
            for (std::size_t i = 0; i < m.size(); ++i) nb[i] = m[i] >= 0.5f;
            lane.bias = m.empty() ? std::nullopt : std::optional<std::vector<bool>> (nb);
        }
        for (auto& v : lane.variants)
        {
            v.weights = roles.map (v.weights);
            if (v.weights.empty()) v.weights.assign ((std::size_t) dstTicks, 0.0f);
        }
    }
    // A snare the style plays at home never vanishes in the host meter: when its places have no
    // match there (11/8's snare on each group's third eighth, a 6/8 cross-stick on an off
    // sixteenth laid on x/16 pulses), it takes the host bar's backbeat groups (else its last group).
    for (std::size_t i = 0; i < out.lanes.size(); ++i)
    {
        const auto& src = style.lanes[i];
        auto& lane = out.lanes[i];
        if (src.piece != Piece::Snare && src.piece != Piece::SnareRimshot && src.piece != Piece::SideStick) continue;
        const float strongest = src.weights.empty() ? 0.0f : *std::max_element (src.weights.begin(), src.weights.end());
        if (strongest <= 0.0f
            || std::any_of (lane.weights.begin(), lane.weights.end(), [] (float w) { return w > 0.0f; }))
            continue;
        std::vector<int> starts;
        int t = 0;
        for (std::size_t g = 0; g < to->groups.size(); ++g)
        {
            if (roleOf (g) == 1) starts.push_back (t);
            t += to->groups[g] * to->ticksPerPulse;
        }
        if (starts.empty() && ! to->groups.empty()) starts.push_back (t - to->groups.back() * to->ticksPerPulse);
        const float loudest =
            src.velProfile.empty() ? 1.0f : *std::max_element (src.velProfile.begin(), src.velProfile.end());
        for (const int s : starts)
        {
            const auto k = (std::size_t) s;
            if (s < 0 || k >= lane.weights.size()) continue;
            lane.weights[k] = strongest;
            if (k < lane.velProfile.size()) lane.velProfile[k] = std::max (lane.velProfile[k], loudest);
            if (lane.bias && k < lane.bias->size()) (*lane.bias)[k] = true;
        }
    }
    return out;
}

} // namespace dp
