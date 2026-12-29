#pragma once

#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

/// Functions of MainActivity.java. They can be called from any thread.
namespace desktop::system::android
{
bool ask(const char * method);
/// The answer is false too when the function cannot be called.
bool askAbout(const char * method, const std::vector<std::string> & texts);
void call(const char * method, std::initializer_list<std::string> texts);
std::vector<std::string> askTexts(const char * method);
/// Nothing when the answer is null.
std::optional<std::string> askText(const char * method, std::initializer_list<std::string> texts);
}
