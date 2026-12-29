#pragma once

#include <filesystem>
#include <string>
#include <vector>
#include <color/profile.h>
#include <model/file_reader.h>
#include <model/file_writer.h>
#include <nlohmann/json.hpp>

namespace rawio
{
struct LookChoice
{
    std::string camera;
    std::string picture_style;
    color::ProfileId id;
};

struct LookLabel
{
    color::ProfileId id;
    std::string label;
};

/// What the user has decided about looks. It has a file of its own, so that the files of the looks never change.
struct LookChoices
{
    std::vector<LookChoice> in_use;
    std::vector<LookLabel> labels;

    /// Returns false when there was nothing about this look.
    bool forget(const color::ProfileId & id);
};

LookChoices parseChoices(const nlohmann::json & root);
std::string toText(const LookChoices & choices);
/// These functions throw a Failure. A missing file is empty, a damaged one gives InvalidValue.
LookChoices readChoices(const model::OpenFile & open, const std::filesystem::path & file);
void writeChoices(const model::SaveFile & save, const std::filesystem::path & file, const LookChoices & choices);
}
