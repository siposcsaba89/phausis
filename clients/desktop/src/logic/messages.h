#pragma once

#include <filesystem>
#include <string>
#include <core/param_list.h>
#include <core/workspace.h>
#include "logic/texts.h"

namespace desktop
{
std::string fileName(const model::PhotoId & photo);

/// Sentences for the user, without technical terms. The details of an error belong in the log.
Message couldNotOpen(const std::string & file_name, const model::Error & error);
Message couldNotOpenFolder(const std::filesystem::path & folder, const model::Error & error);
Message couldNotChange(const model::Error & error);
Message couldNotPickWhite(const model::Error & error);
Message couldNotFindWhite(const model::Error & error);
Message couldNotShow(const model::Error & error);
Message couldNotSave(const model::PhotoId & photo);
Message notANumber(const std::string & text);
/// The setting must be a number.
Message outOfRange(const core::ParamInfo & info);
/// Empty when the event needs no words.
Message describe(const core::Event & event);
Message simple(std::string_view key);

std::string settingLabel(const Texts & texts, const core::ParamInfo & info);
/// The name of what the step did. Null gives nothing.
std::string stepLabel(const Texts & texts, const core::HistoryEntry * step);
}
