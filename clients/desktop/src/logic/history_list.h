#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>
#include <core/document.h>
#include "logic/dialog_content.h"
#include "logic/texts.h"

namespace desktop
{
/// What a step of the history changed, with the new values, such as "Exposure +0.30 EV".
std::string stepText(const Texts & texts, const core::Document & document, size_t position);

/// Every step of the photo, the newest first and the original last.
std::vector<MenuItem> historyItems(const Texts & texts, const core::Document & document, const std::function<void(size_t)> & go);
}
