#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <core/file_system.h>

/// What the app shares with the other programs of Android. The desktop versions offer none of it.
namespace desktop::system
{
#ifdef __ANDROID__
inline constexpr bool SHARES_FILES = true;
/// For exports, as long as the user has chosen no other one. The programs that show pictures look there.
std::optional<std::filesystem::path> exportFolder();
/// Without the beginning that all folders of the device have.
std::string shownPath(const std::filesystem::path & path);
/// So that they appear in programs that show pictures.
void announcePictures(const std::vector<std::filesystem::path> & files);
/// Lets the user choose a program, which can then read these files and nothing else.
bool share(const std::vector<std::filesystem::path> & files);
/// In a window of the app, because other programs cannot read its files. False when there is none in this language.
bool showManual(const std::string & language);
#else
inline constexpr bool SHARES_FILES = false;
inline std::optional<std::filesystem::path> exportFolder() { return std::nullopt; }
inline std::string shownPath(const std::filesystem::path & path) { return core::toUtf8(path); }
inline void announcePictures(const std::vector<std::filesystem::path> &) {}
inline bool share(const std::vector<std::filesystem::path> &) { return false; }
inline bool showManual(const std::string &) { return false; }
#endif
}
