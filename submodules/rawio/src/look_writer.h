#pragma once

#include <filesystem>
#include <string>
#include <model/file_writer.h>
#include <model/look_library.h>
#include <nlohmann/json.hpp>
#include "look_reader.h"

namespace rawio
{
/// Looks of users have a random ending in their name, so they never meet a look of the program or of another user.
std::string withRandomEnding(const std::string & name);
bool hasRandomEnding(const std::string & name);
std::string withoutRandomEnding(const std::string & name);

nlohmann::json withoutLabel(nlohmann::json content);
/// The name of a look from outside gets another ending at each import.
bool haveSameContent(nlohmann::json a, nlohmann::json b);
std::string lookFileName(const color::ProfileId & id);

nlohmann::json lookContent(const model::NewLook & look);
/// Leaves out what other people need not know, and unknown fields.
nlohmann::json sharedContent(const nlohmann::json & content);

/// Takes another name when there is a file with this one, and never replaces it. Returns the file.
std::filesystem::path writeNewLook(const model::SaveFile & save, const std::filesystem::path & folder, const LookFile & look);
}
