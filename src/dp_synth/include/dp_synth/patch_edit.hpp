// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Editing a patch, whatever its engine: the parameters an editor shows (one
// table per engine, never written by hand in the UI), reading and setting one,
// and the copy a shipped sound becomes when it is first touched (SE-17).
// Pure model, no JUCE.

#include "dp_model/patch.hpp"

#include <string>
#include <vector>

namespace dp::synth
{

/** One parameter an editor shows: its name in the patch, its range and default. */
struct ParamSpec
{
    std::string name; // the engine's name ("op1_eg_r1"), or "macro_tune" etc. for the macros
    float min{ 0.0f }, max{ 1.0f }, def{ 0.5f };
    bool whole{ false }; // only whole numbers (the DX7's 0..99 and the like)
};

/**
 * Every parameter of a patch's engine and model: the four sound macros (level, tune, decay,
 * tone; the pan belongs to the pad), then the engine's own, in its table's order.
 * @param patch the patch (its engine and model pick the table).
 * @return the parameters; empty for an engine that is not built.
 */
std::vector<ParamSpec> paramsOf (const dp::PatchDef& patch);

/**
 * The models an engine has, as patch files name them (an editor's model picker).
 * @param engine any engine.
 * @return the names; "dx7" alone for FM.
 */
const std::vector<std::string>& modelsOf (dp::EngineKind engine);

/**
 * A parameter's value in a patch.
 * @param patch the patch.
 * @param spec one of paramsOf(patch).
 * @return the value the patch sets, or the default when it sets none.
 */
float paramValue (const dp::PatchDef& patch, const ParamSpec& spec);

/**
 * Set a parameter: held in range, rounded when whole numbers only.
 * @param patch the patch to change.
 * @param spec one of paramsOf(patch).
 * @param value the wanted value.
 */
void setParam (dp::PatchDef& patch, const ParamSpec& spec, float value);

/**
 * A new user sound from an engine's defaults.
 * @param engine FM.
 * @param model a model of that engine ("dx7").
 * @param id its fresh id.
 * @param name its name.
 * @return the patch.
 */
dp::PatchDef newPatch (dp::EngineKind engine, const std::string& model, const std::string& id, const std::string& name);

/**
 * The user copy of a patch: the same sound under a fresh id and a new name, the user's to change.
 * @param source the patch copied (shipped or not; it is not changed).
 * @param id the copy's fresh id.
 * @param name the copy's name.
 * @return the copy.
 */
dp::PatchDef userCopyOf (const dp::PatchDef& source, const std::string& id, const std::string& name);

} // namespace dp::synth
