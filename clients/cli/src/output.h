#pragma once

#include <string>
#include <core/value.h>

namespace cli
{
/// A result for people, one field on each line. Long lists of numbers are only counted.
std::string toLines(const core::Value & value);
}
