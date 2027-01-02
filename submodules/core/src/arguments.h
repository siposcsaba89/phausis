#pragma once

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <color/curve.h>
#include <model/edit.h>
#include <model/error.h>
#include <model/photo.h>
#include "core/command_list.h"
#include "core/param_list.h"
#include "core/value.h"

namespace core
{
/// Checks names, types and limits. The limits of settings are left to the rules of the edit.
model::Result<void> checkArguments(const std::vector<ArgumentInfo> & expected, const Value::Object & arguments);

/// Reads arguments that were checked.
class Arguments
{
public:
    explicit Arguments(const Value::Object & values);

    /// For an argument that is not required.
    bool has(std::string_view name) const;
    Arguments object(std::string_view name) const;
    bool boolean(std::string_view name) const;
    model::PhotoId photo(std::string_view name) const;
    std::vector<model::PhotoId> photos(std::string_view name) const;
    std::filesystem::path folder(std::string_view name) const;
    const std::string & text(std::string_view name) const;
    int64_t integer(std::string_view name) const;
    float number(std::string_view name) const;
    color::ToneCurve curve(std::string_view name) const;
    std::set<model::ParamId> settings(std::string_view name) const;
    model::EditPatch patch(std::string_view name) const;
private:
    const Value & at(std::string_view name) const;

    const Value::Object & m_values;
};

ArgumentInfo photoArgument(std::string name, std::string description);
ArgumentInfo photosArgument(std::string name, std::string description);
ArgumentInfo settingsArgument(std::string name, std::string description);
ArgumentInfo curveArgument(std::string name, std::string description);
/// An object with one optional field for every setting.
ArgumentInfo patchArgument(std::string name, std::string description);

Value toValue(const model::ParamValue & value);
Value::Object toValue(const model::LocalAdjustment & adjustment);
}
