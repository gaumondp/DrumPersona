// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// A small SoundFont 2 file written by the tests, from the format's own layout (RIFF "sfbk":
// INFO, sdta with the samples, pdta with the hydra), so no third-party file is needed:
//  - bank 128 preset 0 "Test drums": key 36 a falling low sine (a kick), key 38 a decaying noise
//    (a snare), each with a 2 s release so a note-off does not cut them; key 41 the snare with a
//    10 ms attack (a real kit's soft layers ramp in); key 40 the kick's sample
//    looping (a sound that never ends by itself, as a sustained cymbal can be);
//  - bank 0 preset 1 "Test melodic": the same instrument, a melodic preset.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <tuple>
#include <vector>

namespace dp::synth::test
{

inline void put16 (std::vector<std::uint8_t>& b, unsigned v)
{
    b.push_back ((std::uint8_t) (v & 0xff));
    b.push_back ((std::uint8_t) ((v >> 8) & 0xff));
}

inline void put32 (std::vector<std::uint8_t>& b, std::uint32_t v)
{
    put16 (b, v & 0xffff);
    put16 (b, v >> 16);
}

inline void putName (std::vector<std::uint8_t>& b, const std::string& name)
{
    for (int i = 0; i < 20; ++i) b.push_back (i < (int) name.size() ? (std::uint8_t) name[(std::size_t) i] : 0);
}

/** A chunk: its id, its size, its data (padded to an even size). */
inline std::vector<std::uint8_t> chunk (const char* id, const std::vector<std::uint8_t>& data)
{
    std::vector<std::uint8_t> c (id, id + 4);
    put32 (c, (std::uint32_t) data.size());
    c.insert (c.end(), data.begin(), data.end());
    if (data.size() % 2) c.push_back (0);
    return c;
}

/** A LIST chunk of a type holding other chunks. */
inline std::vector<std::uint8_t> list (const char* type, const std::vector<std::vector<std::uint8_t>>& chunks)
{
    std::vector<std::uint8_t> body (type, type + 4);
    for (const auto& c : chunks) body.insert (body.end(), c.begin(), c.end());
    return chunk ("LIST", body);
}

/** @return the test SoundFont file. */
inline std::vector<std::uint8_t> testSoundFont()
{
    constexpr int kRate = 48000;
    constexpr double kPi = 3.14159265358979323846;
    // Two samples, each followed by the 46 zero samples the format asks for.
    std::vector<std::int16_t> pcm;
    const std::uint32_t kickStart = 0;
    double phase = 0.0;
    for (int i = 0; i < kRate * 4 / 10; ++i)
    {
        const double t = (double) i / kRate;
        phase += 2.0 * kPi * (50.0 + 100.0 * std::exp (-t / 0.03)) / kRate;
        pcm.push_back ((std::int16_t) (20000.0 * std::sin (phase) * std::exp (-t / 0.12)));
    }
    const std::uint32_t kickEnd = (std::uint32_t) pcm.size();
    pcm.insert (pcm.end(), 46, 0);
    const std::uint32_t snareStart = (std::uint32_t) pcm.size();
    std::uint32_t seed = 7;
    for (int i = 0; i < kRate / 5; ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        const double n = (double) (seed >> 8) / 8388608.0 - 1.0;
        pcm.push_back ((std::int16_t) (16000.0 * n * std::exp (-(double) i / kRate / 0.05)));
    }
    const std::uint32_t snareEnd = (std::uint32_t) pcm.size();
    pcm.insert (pcm.end(), 46, 0);
    std::vector<std::uint8_t> smpl;
    for (const auto s : pcm) put16 (smpl, (std::uint16_t) s);

    // Generators (SoundFont 2.04 numbers).
    enum : unsigned
    {
        kAttack = 34,
        kRelease = 38,
        kInstrument = 41,
        kKeyRange = 43,
        kSampleModes = 54,
        kSampleId = 53,
        kRootKey = 58
    };
    std::vector<std::uint8_t> phdr, pbag, pmod, pgen, inst, ibag, imod, igen, shdr;
    auto gen = [] (std::vector<std::uint8_t>& g, unsigned oper, unsigned amount) {
        put16 (g, oper);
        put16 (g, amount);
    };
    // Presets: two, each one zone pointing at instrument 0.
    auto preset = [&] (const std::string& name, unsigned number, unsigned bank, unsigned bag) {
        putName (phdr, name);
        put16 (phdr, number);
        put16 (phdr, bank);
        put16 (phdr, bag);
        put32 (phdr, 0);
        put32 (phdr, 0);
        put32 (phdr, 0);
    };
    preset ("Test drums", 0, 128, 0);
    preset ("Test melodic", 1, 0, 1);
    preset ("EOP", 0, 0, 2);
    for (unsigned z = 0; z < 2; ++z)
    {
        put16 (pbag, (std::uint16_t) (z * 1));
        put16 (pbag, 0);
        gen (pgen, kInstrument, 0);
    }
    put16 (pbag, 2);
    put16 (pbag, 0);
    gen (pgen, 0, 0); // terminal
    for (int i = 0; i < 10; ++i) pmod.push_back (0);

    // Instrument 0: two zones, the kick on 36 and the snare on 38.
    putName (inst, "Test kit");
    put16 (inst, 0);
    putName (inst, "EOI");
    put16 (inst, 4); // the terminal: its bag index ends the last instrument's zones
    unsigned g = 0;
    for (const auto& [key, sample, mode] :
         { std::tuple<unsigned, unsigned, unsigned>{ 36, 0, 0 }, std::tuple<unsigned, unsigned, unsigned>{ 38, 1, 0 },
           std::tuple<unsigned, unsigned, unsigned>{ 40, 0, 1 }, std::tuple<unsigned, unsigned, unsigned>{ 41, 1, 2 } })
    {
        put16 (ibag, g);
        put16 (ibag, 0);
        gen (igen, kKeyRange, key | (key << 8));
        gen (igen, kRelease, mode == 1 ? 8000u : 1200u); // 2 s: a note-off lets the drum ring out; the loop ~100 s
        // Key 41 is the snare with a 10 ms attack (-7973 timecents), as a real kit's softer layers have.
        gen (igen, kAttack, mode == 2 ? (unsigned) (65536 - 7973) : (unsigned) (65536 - 12000));
        gen (igen, kSampleModes, mode == 1 ? 1u : 0u); // key 40 loops: it outlasts the 10 s cap
        gen (igen, kRootKey, key);
        gen (igen, kSampleId, sample);
        g += 6;
    }
    put16 (ibag, g);
    put16 (ibag, 0);
    gen (igen, 0, 0);
    for (int i = 0; i < 10; ++i) imod.push_back (0);

    auto sample = [&] (const std::string& name, std::uint32_t start, std::uint32_t end, unsigned root, unsigned type) {
        putName (shdr, name);
        put32 (shdr, start);
        put32 (shdr, end);
        put32 (shdr, start);
        put32 (shdr, end);
        put32 (shdr, kRate);
        shdr.push_back ((std::uint8_t) root);
        shdr.push_back (0);
        put16 (shdr, 0);
        put16 (shdr, type);
    };
    sample ("kick", kickStart, kickEnd, 36, 1);
    sample ("snare", snareStart, snareEnd, 38, 1);
    sample ("EOS", 0, 0, 0, 0);

    std::vector<std::uint8_t> ifil;
    put16 (ifil, 2);
    put16 (ifil, 1);
    const std::string engine = "EMU8000", name = "Test";
    const auto info =
        list ("INFO",
              { chunk ("ifil", ifil),
                chunk ("isng", std::vector<std::uint8_t> (engine.c_str(), engine.c_str() + engine.size() + 1)),
                chunk ("INAM", std::vector<std::uint8_t> (name.c_str(), name.c_str() + name.size() + 1)) });
    const auto sdta = list ("sdta", { chunk ("smpl", smpl) });
    const auto pdta = list ("pdta",
                            { chunk ("phdr", phdr), chunk ("pbag", pbag), chunk ("pmod", pmod), chunk ("pgen", pgen),
                              chunk ("inst", inst), chunk ("ibag", ibag), chunk ("imod", imod), chunk ("igen", igen),
                              chunk ("shdr", shdr) });
    std::vector<std::uint8_t> body{ 's', 'f', 'b', 'k' };
    for (const auto* part : { &info, &sdta, &pdta }) body.insert (body.end(), part->begin(), part->end());
    return chunk ("RIFF", body);
}

} // namespace dp::synth::test
