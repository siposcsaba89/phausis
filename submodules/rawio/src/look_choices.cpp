#include "look_choices.h"

#include <span>
#include <nlohmann/json.hpp>
#include "failure.h"
#include "file_writer.h"
#include "look_reader.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace rawio
{
namespace
{
const int FORMAT_VERSION = 1;
const size_t MAX_TEXT = 200;

const json & listOf(const json & root, const char * name)
{
    const json & list = member(root, name);
    if (!list.is_array())
        reject(std::string("\"") + name + "\" must be a list");
    return list;
}
}

bool LookChoices::forget(const color::ProfileId & id)
{
    const auto choices = std::erase_if(in_use, [&](const LookChoice & choice) { return choice.id == id; });
    return choices + std::erase_if(labels, [&](const LookLabel & label) { return label.id == id; }) > 0;
}

LookChoices readChoices(const model::OpenFile & open, const fs::path & file)
{
    try
    {
        return parseChoices(readSmallJson(open, file));
    }
    catch (const Failure & failure)
    {
        if (failure.code() == model::ErrorCode::NotFound)
            return {};
        throw;
    }
}

LookChoices parseChoices(const json & root)
{
    const json & version = member(root, "format_version");
    if (!version.is_number_integer() || version < 1)
        reject("\"format_version\" must be a whole number from 1");
    if (version > FORMAT_VERSION)
        throw Failure(model::ErrorCode::ReadOnly, "the file was saved by a newer PixelLight");
    LookChoices choices;
    for (const json & entry : listOf(root, "in_use"))
        choices.in_use.push_back({textOf(entry, "camera", MAX_TEXT), textOf(entry, "picture_style", MAX_TEXT), readId(entry)});
    for (const json & entry : listOf(root, "labels"))
        choices.labels.push_back({readId(entry), textOf(entry, "label", MAX_LOOK_LABEL)});
    return choices;
}

std::string toText(const LookChoices & choices)
{
    json root{{"format_version", FORMAT_VERSION}, {"in_use", json::array()}, {"labels", json::array()}};
    for (const LookChoice & choice : choices.in_use)
        root["in_use"].push_back({{"camera", choice.camera}, {"picture_style", choice.picture_style}, {"name", choice.id.name},
            {"version", choice.id.version}});
    for (const auto & [id, label] : choices.labels)
        root["labels"].push_back({{"name", id.name}, {"version", id.version}, {"label", label}});
    return root.dump(2) + "\n";
}

void writeChoices(const model::SaveFile & save, const fs::path & file, const LookChoices & choices)
{
    const std::string text = toText(choices);
    writeFile(save, file, std::as_bytes(std::span(text)), model::ExistingFile::Replace);
}
}
