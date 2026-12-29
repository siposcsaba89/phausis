#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include <color/camera_look.h>
#include <color/profile_store.h>
#include <model/file_reader.h>
#include <nlohmann/json.hpp>

namespace rawio
{
inline constexpr size_t MAX_LOOK_LABEL = 100; /// characters

struct LookFile
{
    color::ProfileInfo info;
    std::vector<std::string> cameras;
    color::CameraLookData look;
    nlohmann::json content;
};

/// These functions throw a Failure.
[[noreturn]] void reject(const std::string & message);
/// For files that can come from anybody: a limit for the size and one for the depth.
nlohmann::json readSmallJson(const model::OpenFile & open, const std::filesystem::path & path);
nlohmann::json parseSmallJson(std::string_view text);
const nlohmann::json & member(const nlohmann::json & object, const char * name);
std::string textOf(const nlohmann::json & object, const char * name, size_t max_characters);
void checkText(std::string_view text, const char * name, size_t max_characters);
color::ProfileId readId(const nlohmann::json & root);
/// Checks everything, so that a look of a stranger cannot do more than look bad.
LookFile parseLook(nlohmann::json content);
}
