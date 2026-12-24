#pragma once

#include <optional>
#include <string>
#include <vector>
#include <core/jobs.h>
#include <core/looks.h>
#include "logic/dialog_content.h"
#include "logic/texts.h"

namespace desktop
{
/// Sentences about learned looks, without technical terms.
std::string styleName(const Texts & texts, const std::optional<std::string> & style);
/// The camera and the picture style.
std::string nameOfPhotos(const Texts & texts, const std::vector<std::string> & cameras, const std::optional<std::string> & style);
/// What the look is called at first.
std::string firstLabel(const Texts & texts, const std::optional<std::string> & style);

bool canLearn(const model::LookGroup & group);
/// Which photos of the group are used, or why they are not enough.
std::string describeGroup(const Texts & texts, const model::LookGroup & group);
/// Empty when nothing is missing.
std::string whatWouldHelp(const Texts & texts, const model::LookGroup & group);

/// What a job does right now, or empty.
std::string describeStage(const Texts & texts, const core::JobStage & stage);

/// A good look that is better than the present one.
bool isRecommended(const core::LearnedLook & learned);
/// The title, the sentences and the numbers.
DialogContent describeLearned(const Texts & texts, const core::LearnedLook & learned);
/// The names and the reasons, sorted by reason.
std::vector<DialogRow> describeSkipped(const Texts & texts, std::vector<model::SkippedPhoto> skipped);
/// How many photos have which reason.
std::vector<DialogRow> countSkipped(const Texts & texts, const std::vector<model::SkippedPhoto> & skipped);

std::string describeSaved(const Texts & texts, const model::SavedLook & look);
Message lookInUse(const model::SavedLook & look);
/// The key of a sentence with the name of the look.
Message aboutLook(std::string_view key, const model::SavedLook & look);
Message lookFilesLeftOut(size_t count);

/// The photos could not be read.
Message whyNotLearned(const model::Error & error);
Message whyNotAdded(const model::Error & error);
/// It could not be used, renamed, deleted or copied.
Message whyNotChanged(const model::Error & error);
}
