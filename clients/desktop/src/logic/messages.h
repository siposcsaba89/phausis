#pragma once

#include <filesystem>
#include <string>
#include <core/workspace.h>

namespace desktop
{
std::string fileName(const model::PhotoId & photo);

/// Sentences for the user, without technical terms. The details of an error belong in the log.
std::string couldNotOpen(const std::string & file_name, const model::Error & error);
std::string couldNotOpenFolder(const std::filesystem::path & folder, const model::Error & error);
std::string couldNotChange(const model::Error & error);
std::string couldNotPickWhite(const model::Error & error);
std::string couldNotFindWhite(const model::Error & error);
std::string couldNotShow(const model::Error & error);
std::string couldNotSave(const model::PhotoId & photo);
/// For the buttons. The label names the change.
std::string undoHint(const std::string & label);
std::string redoHint(const std::string & label);
/// Empty when the event needs no words.
std::string describe(const core::Event & event);
}
