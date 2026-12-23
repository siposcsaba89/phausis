#pragma once

#include <core/value.h>
#include <model/error.h>
#include <nlohmann/json.hpp>

namespace common
{
using Json = nlohmann::ordered_json;

/// JSON has no type for binary data, so it becomes null. Take it out before.
Json toJson(const core::Value & value);
/// Fails when lists and objects are nested deeper than any command needs.
model::Result<core::Value> fromJson(const Json & json);
/// On one line, valid also when a text in it is not.
std::string toText(const Json & json);
}
