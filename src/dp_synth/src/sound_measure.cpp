// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_synth/sound_measure.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <sstream>

namespace dp::synth
{
namespace
{
constexpr double kPi = 3.14159265358979323846;

/** In-place radix-2 FFT; the size is a power of two. */
void fft (std::vector<std::complex<double>>& a)
{
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i)
    {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * kPi / (double) len;
        const std::complex<double> step (std::cos (ang), std::sin (ang));
        for (std::size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0);
            for (std::size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
}

std::size_t pow2AtLeast (std::size_t n)
{
    std::size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

/**
 * The power spectrum of hit[from, from + count), zero-padded to `size`: Hann-windowed, or with
 * `keepStart` flat over its first half and tapered over the second (a drum starts at its first
 * sample; a Hann window would weigh its attack down to nothing and with it what the attack is).
 */
std::vector<double> powerOf (const std::vector<float>& hit, std::size_t from, std::size_t count, std::size_t size,
                             bool keepStart = false)
{
    std::vector<std::complex<double>> a (size);
    count = std::min (count, hit.size() > from ? hit.size() - from : 0);
    const double last = (double) std::max<std::size_t> (1, count - 1);
    for (std::size_t i = 0; i < count; ++i)
    {
        const double x = (double) i / last;
        const double w = ! keepStart ? 0.5 - 0.5 * std::cos (2.0 * kPi * x)
                                     : (x < 0.5 ? 1.0 : 0.5 + 0.5 * std::cos (2.0 * kPi * (x - 0.5)));
        a[i] = hit[from + i] * w;
    }
    fft (a);
    std::vector<double> p (size / 2);
    for (std::size_t k = 0; k < p.size(); ++k) p[k] = std::norm (a[k]);
    return p;
}

/** The strongest partial from 30 Hz to 1.5 kHz in a stretch of the hit, 0 when the stretch is too short. */
float pitchOf (const std::vector<float>& hit, float rate, float fromSec, float toSec)
{
    const auto from = (std::size_t) (fromSec * rate);
    const auto to = std::min (hit.size(), (std::size_t) (toSec * rate));
    if (to <= from || to - from < (std::size_t) (0.01f * rate)) return 0.0f;
    const std::size_t size = pow2AtLeast ((std::size_t) (16384.0f * rate / 48000.0f));
    const auto p = powerOf (hit, from, to - from, size);
    const double binHz = rate / (double) size;
    const auto lo = (std::size_t) (30.0 / binHz), hi = std::min (p.size() - 2, (std::size_t) (1500.0 / binHz));
    std::size_t best = lo;
    for (std::size_t k = lo; k <= hi; ++k)
        if (p[k] > p[best]) best = k;
    if (p[best] <= 0.0) return 0.0f;
    // A parabola through the peak and its neighbours (on the log power) finds it between bins.
    const double a = std::log (p[best - 1] + 1e-30), b = std::log (p[best] + 1e-30), c = std::log (p[best + 1] + 1e-30);
    const double den = a - 2.0 * b + c;
    const double shift = std::abs (den) > 1e-12 ? 0.5 * (a - c) / den : 0.0;
    return (float) (((double) best + std::clamp (shift, -0.5, 0.5)) * binHz);
}
} // namespace

float strongestPartial (const std::vector<float>& hit, float sampleRate, float fromSec, float toSec)
{ return pitchOf (hit, sampleRate, fromSec, toSec); }

std::vector<Partial> partialsOf (const std::vector<float>& hit, float rate, float fromSec, float toSec, float rangeDb)
{
    std::vector<Partial> out;
    const auto from = (std::size_t) (fromSec * rate);
    const auto to = std::min (hit.size(), (std::size_t) (toSec * rate));
    if (to <= from || to - from < (std::size_t) (0.01f * rate)) return out;
    const std::size_t size = pow2AtLeast ((std::size_t) (32768.0f * rate / 48000.0f));
    const auto p = powerOf (hit, from, to - from, size, fromSec <= 0.0f);
    const double binHz = rate / (double) size;
    const auto lo = std::max<std::size_t> (2, (std::size_t) (30.0 / binHz));
    const auto hi = std::min (p.size() - 3, (std::size_t) (2000.0 / binHz));
    double top = 0.0;
    for (std::size_t k = lo; k <= hi; ++k) top = std::max (top, p[k]);
    if (top <= 0.0) return out;
    const double floor = top * std::pow (10.0, -rangeDb / 10.0);
    for (std::size_t k = lo; k <= hi; ++k)
    {
        // A peak over its two neighbours each side: a window's ripple is not a partial.
        if (p[k] < floor || p[k] < p[k - 1] || p[k] < p[k + 1] || p[k] < p[k - 2] || p[k] < p[k + 2]) continue;
        const double a = std::log (p[k - 1] + 1e-30), b = std::log (p[k] + 1e-30), c = std::log (p[k + 1] + 1e-30);
        const double den = a - 2.0 * b + c;
        const double shift = std::abs (den) > 1e-12 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
        const Partial partial{ (float) (((double) k + shift) * binHz), (float) (10.0 * std::log10 (p[k] / top)) };
        if (! out.empty() && partial.freq < 1.03f * out.back().freq)
        {
            if (partial.db > out.back().db) out.back() = partial; // the same partial, smeared: keep its top
            continue;
        }
        out.push_back (partial);
    }
    return out;
}

std::vector<float> renderHit (const VoiceParams& params, float velocity, float sampleRate, std::uint32_t seed,
                              float maxSeconds)
{
    prepareFmTables (sampleRate);
    Voice v;
    v.start (velocity, sampleRate, seed, params);
    std::vector<float> out;
    const auto limit = (std::size_t) (maxSeconds * sampleRate);
    while (! v.done() && out.size() < limit) out.push_back (v.next());
    return out;
}

SoundMeasure measure (const std::vector<float>& hit, float rate)
{
    SoundMeasure m;
    if (hit.empty() || rate <= 0.0f) return m;
    for (const float s : hit) m.peak = std::max (m.peak, std::abs (s));
    if (m.peak <= 0.0f) return m;

    // Length: the last 5 ms window still within 40 dB of the peak.
    const auto win = std::max<std::size_t> (1, (std::size_t) (0.005f * rate));
    std::size_t last = 0;
    for (std::size_t w = 0; w * win < hit.size(); ++w)
    {
        float e = 0.0f;
        for (std::size_t i = w * win; i < std::min (hit.size(), (w + 1) * win); ++i)
            e = std::max (e, std::abs (hit[i]));
        if (e > 0.01f * m.peak) last = w;
    }
    m.length = (float) ((last + 1) * win) / rate;
    {
        // The energy of the whole sound in the audible band (20 Hz .. 16 kHz, from its whole spectrum; per
        // second of signal, so the same at any rate): steadier than the peak, which a noise or a square
        // moves between samples when it is resampled, and than an average, which a 5 ms step of the
        // length moves on a short sound.
        const std::size_t size = pow2AtLeast (hit.size());
        std::vector<std::complex<double>> a (size);
        for (std::size_t i = 0; i < hit.size(); ++i) a[i] = hit[i];
        fft (a);
        const double binHz = rate / (double) size;
        double sum = 0.0;
        for (std::size_t k = 1; k < size / 2; ++k)
        {
            const double f = (double) k * binHz;
            if (f >= 20.0 && f <= 16000.0) sum += 2.0 * std::norm (a[k]);
        }
        m.rmsDb = (float) (10.0 * std::log10 (sum / (double) size / (double) rate + 1e-20));
    }
    for (std::size_t i = 0; i < hit.size(); ++i)
        if (std::abs (hit[i]) >= 0.9f * m.peak)
        {
            m.attack = (float) i / rate;
            break;
        }

    // Where the energy sits over the first 100 ms.
    {
        const auto count = std::min (hit.size(), (std::size_t) (0.1f * rate));
        const std::size_t size = pow2AtLeast (count);
        const auto p = powerOf (hit, 0, count, size, true);
        const double binHz = rate / (double) size;
        double total = 0, weighted = 0, low = 0, body = 0, high = 0, upper = 0;
        for (std::size_t k = 1; k < p.size(); ++k)
        {
            const double f = (double) k * binHz;
            // The audible band only: what lies over 16 kHz differs with the rate (44.1 kHz cuts it) and is barely heard.
            if (f < 20.0 || f > 16000.0) continue;
            total += p[k];
            weighted += f * p[k];
            if (f < 1000.0) low += p[k];
            if (f >= 100.0 && f < 400.0) body += p[k];
            if (f > 5000.0) high += p[k];
            if (f > 2000.0) upper += p[k];
        }
        m.upperDb = (float) (10.0 * std::log10 (upper / (double) std::max<std::size_t> (1, count) + 1e-20));
        if (total > 0.0)
        {
            m.centroid = (float) (weighted / total);
            m.lowShare = (float) (low / total);
            m.bodyShare = (float) (body / total);
            m.highShare = (float) (high / total);
        }
    }

    // Flatness, as the shipped-sound check has read it since the first FM kits: six frames of
    // 2048 samples at 48 kHz (scaled with the rate), 200 Hz to 16 kHz.
    {
        const std::size_t size = pow2AtLeast ((std::size_t) (2048.0f * rate / 48000.0f));
        std::vector<double> power (size / 2, 0.0);
        int frames = 0;
        for (std::size_t start = 0; start + size <= hit.size() && frames < 6; start += size, ++frames)
        {
            const auto p = powerOf (hit, start, size, size);
            for (std::size_t k = 0; k < p.size(); ++k) power[k] += p[k];
        }
        if (frames > 0)
        {
            const double binHz = rate / (double) size;
            const auto lo = (std::size_t) (200.0 / binHz);
            const auto hi = std::min (power.size(), (std::size_t) (std::min (16000.0, 0.45 * rate) / binHz));
            double logSum = 0.0, sum = 0.0;
            for (std::size_t k = lo; k < hi; ++k)
            {
                logSum += std::log (power[k] + 1e-20);
                sum += power[k];
            }
            const double n = (double) (hi - lo);
            if (n > 0 && sum > 0) m.flatness = (float) (std::exp (logSum / n) / (sum / n));
        }
    }

    // The stick's click: what of the first 10 ms lies over 2 kHz.
    {
        const auto count = std::min (hit.size(), (std::size_t) (0.01f * rate));
        const std::size_t size = pow2AtLeast ((std::size_t) (4096.0f * rate / 48000.0f));
        const auto p = powerOf (hit, 0, count, size, true);
        const double binHz = rate / (double) size;
        double total = 0.0, upper = 0.0;
        for (std::size_t k = 1; k < p.size(); ++k)
        {
            const double f = (double) k * binHz;
            if (f < 20.0 || f > 16000.0) continue;
            total += p[k];
            if (f > 2000.0) upper += p[k];
        }
        if (total > 0.0) m.attackUpperShare = (float) (upper / total);
    }

    m.pitch = pitchOf (hit, rate, 0.02f, 0.12f);
    m.earlyPitch = pitchOf (hit, rate, 0.0f, 0.03f);

    // Bursts: separate rises over the first 60 ms, read on a 1 ms level of the band above 1 kHz
    // (where a clap's noise bursts are; a kick's low cycles would read as bursts of their own).
    {
        const auto ms = std::max<std::size_t> (1, (std::size_t) (0.001f * rate));
        const auto count = std::min (hit.size(), (std::size_t) (0.06f * rate));
        const float hp = 1.0f - (float) (2.0 * kPi * 1000.0 / rate);
        std::vector<float> band (count);
        float in = 0.0f, out = 0.0f;
        for (std::size_t i = 0; i < count; ++i)
        {
            out = hit[i] - in + hp * out;
            in = hit[i];
            band[i] = out;
        }
        std::vector<float> env;
        for (std::size_t i = 0; i < count; i += ms)
        {
            float e = 0.0f;
            for (std::size_t j = i; j < std::min (count, i + ms); ++j) e = std::max (e, std::abs (band[j]));
            env.push_back (e);
        }
        float loudest = 0.0f;
        for (const float e : env) loudest = std::max (loudest, e);
        // A rise must also be loud in the whole sound: a low drum's faint highs do not count.
        const float floor = std::max (0.2f * loudest, 0.1f * m.peak);
        bool armed = true;
        float lowSince = 0.0f, highSince = 0.0f;
        for (const float e : env)
        {
            if (armed)
            {
                lowSince = std::min (lowSince, e);
                if (e > floor && e > 2.0f * lowSince) // 6 dB up from the dip: not a wobble of the noise
                {
                    ++m.bursts;
                    armed = false;
                    highSince = e;
                }
            }
            else
            {
                highSince = std::max (highSince, e);
                if (e < 0.6f * highSince)
                {
                    armed = true;
                    lowSince = e;
                }
            }
        }
    }

    const auto tail = std::max<std::size_t> (1, (std::size_t) (0.001f * rate));
    for (std::size_t i = hit.size() > tail ? hit.size() - tail : 0; i < hit.size(); ++i)
        m.tailEnd = std::max (m.tailEnd, std::abs (hit[i]));
    return m;
}

std::string fingerprintsToText (const std::vector<Fingerprint>& prints)
{
    std::ostringstream out;
    out << "# The shipped sounds as they measure (velocity 1, 48 kHz): written by dp_synth_measure --write,\n"
           "# read by the shipped-sound test. A sound that drifts from its line fails the test; when the\n"
           "# change is meant, write the file again and review the diff.\n"
           "# id\tname\tpeak\tlength\tattack\tcentroid\tlowShare\tbodyShare\thighShare\tflatness\tpitch\tearlyPitch\tbursts\ttailEnd\n";
    char buf[512];
    for (const auto& f : prints)
    {
        const auto& m = f.m;
        std::snprintf (buf, sizeof buf,
                       "%s\t%s\t%.4f\t%.4f\t%.5f\t%.1f\t%.4f\t%.4f\t%.4f\t%.4f\t%.2f\t%.2f\t%d\t%.6f\n", f.id.c_str(),
                       f.name.c_str(), (double) m.peak, (double) m.length, (double) m.attack, (double) m.centroid,
                       (double) m.lowShare, (double) m.bodyShare, (double) m.highShare, (double) m.flatness,
                       (double) m.pitch, (double) m.earlyPitch, m.bursts, (double) m.tailEnd);
        out << buf;
    }
    return out.str();
}

std::vector<Fingerprint> fingerprintsFromText (const std::string& text)
{
    std::vector<Fingerprint> out;
    std::istringstream in (text);
    std::string line;
    while (std::getline (in, line))
    {
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> f;
        std::size_t from = 0;
        for (;;)
        {
            const auto at = line.find ('\t', from);
            f.push_back (line.substr (from, at == std::string::npos ? std::string::npos : at - from));
            if (at == std::string::npos) break;
            from = at + 1;
        }
        if (f.size() != 14) continue;
        Fingerprint p;
        p.id = f[0];
        p.name = f[1];
        try
        {
            auto& m = p.m;
            m.peak = std::stof (f[2]);
            m.length = std::stof (f[3]);
            m.attack = std::stof (f[4]);
            m.centroid = std::stof (f[5]);
            m.lowShare = std::stof (f[6]);
            m.bodyShare = std::stof (f[7]);
            m.highShare = std::stof (f[8]);
            m.flatness = std::stof (f[9]);
            m.pitch = std::stof (f[10]);
            m.earlyPitch = std::stof (f[11]);
            m.bursts = std::stoi (f[12]);
            m.tailEnd = std::stof (f[13]);
        }
        catch (...)
        {
            continue;
        }
        out.push_back (p);
    }
    return out;
}

std::vector<std::string> fingerprintDrift (const SoundMeasure& was, const SoundMeasure& now)
{
    std::vector<std::string> out;
    char buf[160];
    auto relative = [&] (const char* what, float a, float b, float tolerance, float floor) {
        if (std::abs (a - b) > std::max (floor, tolerance * std::max (std::abs (a), std::abs (b))))
        {
            std::snprintf (buf, sizeof buf, "%s %.4g -> %.4g", what, (double) a, (double) b);
            out.emplace_back (buf);
        }
    };
    const auto db = [] (float v) {
        return 20.0f * std::log10 (std::max (v, 1e-6f));
    };
    if (std::abs (db (was.peak) - db (now.peak)) > 1.0f)
    {
        std::snprintf (buf, sizeof buf, "peak %.1f dB -> %.1f dB", (double) db (was.peak), (double) db (now.peak));
        out.emplace_back (buf);
    }
    relative ("length", was.length, now.length, 0.10f, 0.005f);
    relative ("centroid", was.centroid, now.centroid, 0.10f, 20.0f);
    relative ("flatness", was.flatness, now.flatness, 0.0f, 0.05f);
    // A noise has no pitch to keep: its strongest partial wanders with any change. A tonal sound keeps its own.
    if (was.flatness < 0.3f && now.flatness < 0.3f) relative ("pitch", was.pitch, now.pitch, 0.03f, 1.0f);
    if (std::abs (was.bursts - now.bursts) > 1)
    {
        std::snprintf (buf, sizeof buf, "bursts %d -> %d", was.bursts, now.bursts);
        out.emplace_back (buf);
    }
    return out;
}

} // namespace dp::synth
