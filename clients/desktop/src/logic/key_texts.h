#pragma once

#include <string>
#include "logic/key_table.h"
#include "logic/texts.h"

namespace desktop
{
/// Such as Ctrl+Shift+Z.
std::string textOf(const Key & key);
/// The first one. Empty without a key.
std::string textOf(const KeyTable::Keys & keys);
std::string nameOf(Action action, const Texts & texts);
/// The keys of the stars, such as 0–5.
std::string textOfStarKeys(const KeyTable & keys);
/// For the places in the texts. {hint.undo} is the key behind the name of a button, or nothing, and {key.undo} is the key
/// inside a sentence, or the name of the action. Needed again when the language or a key changes.
void putKeys(Texts & texts, const KeyTable & keys);
/// The texts name the entry of a menu instead of its key.
void putMenuNames(Texts & texts);
}
