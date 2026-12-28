#pragma once

#include <filesystem>
#include <string>
#include <vector>
#include <core/jobs.h>
#include <core/param_list.h>
#include <core/presets.h>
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
Message settingsCopied(const std::string & file_name);
Message couldNotCopy(const std::string & file_name, const model::Error & error);
/// What a finished job that changed the settings of photos did. The key of the sentence about those that were changed, or
/// empty when the user sees it anyway.
Message describeChange(const core::Job & job, std::string_view success);
Message presetSaved(const std::string & name);
Message presetsUnreadable(const model::Error & error);
/// The list must not be empty.
Message presetsLeftOut(const std::vector<core::UnreadablePreset> & presets);
/// It could not be saved, renamed or deleted.
Message whyNoPreset(const model::Error & error);
Message couldNotShow(const model::Error & error);
Message detailSkipped();
Message correctionsNotApplied(const std::vector<std::string> & names);
/// The key of a very short reason, for the place of a thumbnail.
std::string_view whyWithoutPicture(model::ErrorCode code);
Message couldNotSave(const model::PhotoId & photo);
Message notANumber(const std::string & text);
/// The setting must be a number.
Message outOfRange(const core::ParamInfo & info);
/// Empty when the event needs no words.
Message describe(const core::Event & event);
Message simple(std::string_view key);
/// Empty without sentences.
Message joined(std::vector<Message> sentences);

std::string settingLabel(const Texts & texts, const core::ParamInfo & info);
/// The name of what the step did. Null gives nothing.
std::string stepLabel(const Texts & texts, const core::HistoryEntry * step);
}
