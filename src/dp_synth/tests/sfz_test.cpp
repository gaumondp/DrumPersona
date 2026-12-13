// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// Reading an SFZ instrument: its headers and their inheritance, the opcodes a drum kit uses, and
// a report of what DrumPersona does not play (never a silent guess). Pure C++, no file system:
// #include goes through the caller's reader.

#include "dp_synth/sfz.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <clocale>
#include <map>
#include <string>

using dp::synth::parseSfz;
using dp::synth::SfzOffMode;

TEST_CASE ("a region takes the opcodes of its global, master and group, its own winning", "[sfz]")
{
    const auto sfz = parseSfz (R"(
<global> volume=-6 amp_veltrack=50
<master> pan=20
<group> key=38 volume=-3
<region> sample=snare_1.wav hivel=63
<region> sample=snare_2.wav lovel=64
<group> key=36
<region> sample=kick.wav
)");
    REQUIRE (sfz.error.empty());
    REQUIRE (sfz.regions.size() == 3);
    const auto& s1 = sfz.regions[0];
    CHECK (s1.sample == "snare_1.wav");
    CHECK (s1.loKey == 38);
    CHECK (s1.hiKey == 38);
    CHECK (s1.keyCenter == 38); // key= sets the pitch centre too
    CHECK (s1.volume == -3.0f); // the group's, over the global's
    CHECK (s1.ampVeltrack == 50.0f);
    CHECK (s1.pan == 20.0f);
    CHECK (s1.hiVel == 63);
    CHECK (sfz.regions[1].loVel == 64);
    CHECK (sfz.regions[2].sample == "kick.wav");
    CHECK (sfz.regions[2].loKey == 36);
    CHECK (sfz.regions[2].volume == -6.0f); // a new group: the group's opcodes are gone, the global's stay
    CHECK (sfz.regions[2].hiVel == 127);
}

TEST_CASE ("note names, default_path, backslashes, spaces in a path and comments", "[sfz]")
{
    const auto sfz = parseSfz ("// a kit\n"
                               "<control> default_path=Samples\\Kit/ note_offset=0\n"
                               "/* a block\n comment */\n"
                               "<region> key=c#4 sample=Snare Hit 1.flac lovel=1 // the soft one\n"
                               "<region> lokey=a0 hikey=C-1 pitch_keycenter=d4 sample=sub\\tom.wav\n");
    REQUIRE (sfz.regions.size() == 2);
    CHECK (sfz.regions[0].loKey == 61); // c4 = 60
    CHECK (sfz.regions[0].sample == "Samples/Kit/Snare Hit 1.flac");
    CHECK (sfz.regions[1].loKey == 21);
    CHECK (sfz.regions[1].hiKey == 0);
    CHECK (sfz.regions[1].keyCenter == 62);
    CHECK (sfz.regions[1].sample == "Samples/Kit/sub/tom.wav");
}

TEST_CASE ("#define names a value and #include reads another file through the caller", "[sfz]")
{
    std::map<std::string, std::string> files{ { "common/hats.sfz", "<region> key=$HAT sample=hat.wav" } };
    const auto reader = [&files] (const std::string& path) -> std::optional<std::string> {
        const auto it = files.find (path);
        if (it == files.end()) return std::nullopt;
        return it->second;
    };
    const auto sfz = parseSfz ("#define $HAT 42\n#include \"common/hats.sfz\"\n#include \"missing.sfz\"\n", reader);
    REQUIRE (sfz.regions.size() == 1);
    CHECK (sfz.regions[0].loKey == 42);
    REQUIRE (sfz.warnings.size() == 1);
    CHECK (sfz.warnings[0].find ("missing.sfz") != std::string::npos);
}

TEST_CASE ("an #include that includes itself stops, and says so", "[sfz]")
{
    const auto reader = [] (const std::string&) -> std::optional<std::string> {
        return "#include \"self.sfz\"";
    };
    const auto sfz = parseSfz ("#include \"self.sfz\"\n<region> sample=a.wav", reader);
    CHECK (sfz.regions.size() == 1);
    CHECK_FALSE (sfz.warnings.empty());
}

TEST_CASE ("a #define that doubles itself stops at a size, and says so", "[sfz][robust]")
{
    // $b is "xx", $bb is $b$b, $bbb is $bb$bb...: 24 lines name 2^24 characters.
    std::string text = "#define $b xxxxxxxx\n";
    std::string name = "$b";
    for (int i = 0; i < 24; ++i)
    {
        text += "#define " + name + "b " + name + name + "\n";
        name += "b";
    }
    text += "<region> key=36 sample=" + name + ".wav\n";
    const auto sfz = parseSfz (text);
    CHECK_FALSE (sfz.warnings.empty());
    for (const auto& r : sfz.regions) CHECK (r.sample.size() < 5'000'000);
}

TEST_CASE ("#include files that each include many stop at a count, and say so", "[sfz][robust]")
{
    int reads = 0;
    const auto reader = [&reads] (const std::string& path) -> std::optional<std::string> {
        ++reads;
        const int depth = path[1] - '0'; // "d1.sfz" includes ten "d2.sfz"...
        std::string out;
        for (int i = 0; i < 10 && depth < 6; ++i) out += "#include \"d" + std::to_string (depth + 1) + ".sfz\"\n";
        return out;
    };
    const auto sfz = parseSfz ("#include \"d1.sfz\"\n<region> key=36 sample=a.wav\n", reader);
    CHECK (reads <= 5000);
    CHECK_FALSE (sfz.warnings.empty());
}

TEST_CASE ("a note or a key offset out of any range is a bad value, not an overflow", "[sfz][robust]")
{
    const auto sfz = parseSfz ("<control> octave_offset=300000000 note_offset=9000000000\n"
                               "<region> key=c900000000000000000 sample=a.wav\n<region> key=36 sample=b.wav\n");
    REQUIRE (sfz.regions.size() >= 1);
    CHECK (sfz.regions.back().loKey == 36); // the offsets are not applied
    CHECK (std::count_if (sfz.warnings.begin(), sfz.warnings.end(),
                          [] (const std::string& w) { return w.find ("bad value") != std::string::npos; })
           >= 3);
    CHECK_FALSE (dp::synth::sfzNote ("c900000000000000000").has_value());
    CHECK (dp::synth::sfzNote ("c4") == 60);
}

TEST_CASE ("an SFZ reads its numbers the same whatever the system's language", "[sfz]")
{
    const std::string before = std::setlocale (LC_ALL, nullptr);
    bool comma = false;
    for (const char* name : { "fr_FR.UTF-8", "fr_FR.ISO8859-1", "fr_FR", "de_DE.UTF-8", "French_France.1252" })
        if (std::setlocale (LC_ALL, name) != nullptr)
        {
            comma = true;
            break;
        }
    if (! comma) WARN ("no decimal-comma locale on this system: the locale half is not exercised");
    const auto sfz = parseSfz ("<region> key=36 volume=-3.5 sample=a.wav\n");
    std::setlocale (LC_ALL, before.c_str());
    REQUIRE (sfz.regions.size() == 1);
    CHECK (sfz.regions[0].volume == -3.5f);
    CHECK (sfz.warnings.empty());
}

TEST_CASE ("velocity layers, round robins, chokes and conditions", "[sfz]")
{
    const auto sfz = parseSfz (R"(
<control> set_cc4=127
<group> key=46 group=2 offby=1 off_mode=time off_time=0.04 seq_length=3 locc4=100 hicc4=127
<region> seq_position=2 lorand=0.25 hirand=0.5 sample=oh.wav offset=100 end=4000 ampeg_release=0.3
<region> trigger=release sample=noise.wav
<region> end=-1 sample=*silence
<group> key=42 group=1 off_by=1 off_mode=normal
<region> sample=ch.wav tune=-20 transpose=1 pitch_keytrack=0 amplitude=50 group_volume=-2
)");
    REQUIRE (sfz.regions.size() == 4);
    const auto& oh = sfz.regions[0];
    CHECK (oh.group == 2);
    CHECK (oh.offBy == 1); // offby: the spelling some files use
    CHECK (oh.offMode == SfzOffMode::Time);
    CHECK (oh.offTime == 0.04f);
    CHECK (oh.seqLength == 3);
    CHECK (oh.seqPosition == 2);
    CHECK (oh.loRand == 0.25f);
    CHECK (oh.hiRand == 0.5f);
    CHECK (oh.offset == 100);
    CHECK (oh.end == 4000);
    CHECK (oh.ampegRelease == 0.3f);
    REQUIRE (oh.cc.size() == 1);
    CHECK (oh.cc[0].cc == 4);
    CHECK (oh.cc[0].lo == 100);
    CHECK (oh.cc[0].hi == 127);
    CHECK (sfz.ccDefaults.at (4) == 127);
    CHECK (oh.onAttack);
    CHECK_FALSE (sfz.regions[1].onAttack); // a release sample: not a strike
    CHECK (sfz.regions[2].end == -1);      // plays nothing, still cuts
    CHECK (sfz.regions[2].sample == "*silence");
    const auto& ch = sfz.regions[3];
    CHECK (ch.offMode == SfzOffMode::Normal);
    CHECK (ch.tune == -20.0f);
    CHECK (ch.transpose == 1);
    CHECK (ch.pitchKeytrack == 0.0f);
    CHECK (ch.amplitude == 50.0f);
    CHECK (ch.groupVolume == -2.0f);
    CHECK (oh.offMode == SfzOffMode::Time);
}

TEST_CASE ("what DrumPersona does not play is reported once per opcode, with its count", "[sfz]")
{
    const auto sfz = parseSfz (R"(
<region> sample=a.wav amp_velcurve_64=0.3 fil_type=lpf_2p cutoff=800
<region> sample=b.wav cutoff=900 key=banana
<curve> curve_index=7 v000=0
<effect> type=fverb
<region> sample=c.wav
)");
    CHECK (sfz.regions.size() == 3); // the curve and the effect are not regions
    std::string all;
    for (const auto& w : sfz.warnings) all += w + "\n";
    CHECK (all.find ("cutoff (2 regions)") != std::string::npos);
    CHECK (all.find ("fil_type (1 region)") != std::string::npos);
    CHECK (all.find ("amp_velcurve_64") != std::string::npos);
    CHECK (all.find ("key=banana") != std::string::npos); // a bad value, named
    CHECK (all.find ("<curve>") != std::string::npos);
    CHECK (all.find ("<effect>") != std::string::npos);
}

TEST_CASE ("a MIDI channel range that holds every channel says nothing; a narrower one is reported", "[sfz]")
{
    CHECK (parseSfz ("<group> lochan=1 hichan=16\n<region> sample=a.wav\n").warnings.empty());
    const auto narrow = parseSfz ("<region> sample=a.wav lochan=10 hichan=10\n");
    REQUIRE (narrow.warnings.size() == 1);
    CHECK (narrow.warnings[0].find ("channel") != std::string::npos);
    CHECK (narrow.regions.size() == 1); // played all the same: the internal sound has no channel
    CHECK_FALSE (parseSfz ("<region> sample=a.wav lochan=0\n").warnings.empty()); // a bad value
}

TEST_CASE ("sample paths are relative to the instrument's folder: tidied, never absolute", "[sfz]")
{
    // "../Samples" (a programs folder beside the samples) is common; the importer decides how far
    // up a kit may reach. An absolute path is never part of a kit.
    const auto sfz = parseSfz ("<region> sample=/abs/x.wav\n<region> sample=C:\\x.wav\n"
                               "<region> sample=ok/./../fine.wav\n<region> sample=..\\Samples\\k.wav\n");
    REQUIRE (sfz.regions.size() == 2);
    CHECK (sfz.regions[0].sample == "fine.wav");
    CHECK (sfz.regions[1].sample == "../Samples/k.wav");
    CHECK (sfz.warnings.size() == 1); // one line for the 2 regions dropped
}

TEST_CASE ("a text that is not SFZ is an error", "[sfz]")
{
    CHECK_FALSE (parseSfz ("").error.empty());
    CHECK_FALSE (parseSfz ("hello world").error.empty());
}

TEST_CASE ("an SFZ file's samples renamed: every other byte kept, comments untouched", "[sfz][rewrite]")
{
    using dp::synth::sfzWithSamples;
    const std::string text = "//Kick ==== sample=not_this.wav\n"
                             "<group> volume=-7 key=35\t// a comment sample=nor_this.wav\n"
                             "<region> sample=OH\\kick 1.wav lorand=0 hirand=0.11\n"
                             "<region>sample=OH\\kick_2.wav\n"
                             "/* sample=nor_in_a_block.wav\n"
                             "   still the block */ <region> sample=last.wav   \n"
                             "<region> lorand=0.5 sample=a b c.wav // tail\r\n";
    std::vector<std::string> seen;
    const auto out = sfzWithSamples (text, [&seen] (const std::string& v) {
        seen.push_back (v);
        return "new/" + v + ".flac";
    });
    CHECK (seen == std::vector<std::string>{ "OH\\kick 1.wav", "OH\\kick_2.wav", "last.wav", "a b c.wav" });
    CHECK (out
           == "//Kick ==== sample=not_this.wav\n"
              "<group> volume=-7 key=35\t// a comment sample=nor_this.wav\n"
              "<region> sample=new/OH\\kick 1.wav.flac lorand=0 hirand=0.11\n"
              "<region>sample=new/OH\\kick_2.wav.flac\n"
              "/* sample=nor_in_a_block.wav\n"
              "   still the block */ <region> sample=new/last.wav.flac   \n"
              "<region> lorand=0.5 sample=new/a b c.wav.flac // tail\r\n");

    // Kept as is: a value the caller returns unchanged, and an opcode that only ends in "sample".
    CHECK (sfzWithSamples ("<region> default_sample=x.wav sample=y.wav\n", [] (const std::string& v) { return v; })
           == "<region> default_sample=x.wav sample=y.wav\n");
}

TEST_CASE ("a trimmed sample's path: the same folders, forward slashes, FLAC", "[sfz][rewrite]")
{
    using dp::synth::sfzPreparedPath;
    CHECK (sfzPreparedPath ("OH\\kick_OH_FF_1.wav") == "OH/kick_OH_FF_1.flac");
    CHECK (sfzPreparedPath ("Samples/sub dir/hat.aiff") == "Samples/sub dir/hat.flac");
    CHECK (sfzPreparedPath ("snare") == "snare.flac");
    CHECK (sfzPreparedPath ("a.b/c") == "a.b/c.flac"); // a dot in a folder is not an extension
}
