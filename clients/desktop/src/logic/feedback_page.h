#pragma once

#include <span>
#include <string>
#include <string_view>

namespace desktop
{
/// The system and the chosen graphics chip out of the facts of the log, without anything about the user.
std::string describeForFeedback(std::span<const std::string> facts);

/// The page where the user writes about a problem or an idea. What stands after "#" stays in the browser until the user sends the form.
std::string feedbackPage(std::string_view language, std::string_view version, std::string_view computer);
}
