#pragma once

#include <filesystem>
#include <logic/key_texts.h>

inline desktop::Texts textsIn(std::string_view language)
{
    desktop::Texts texts = desktop::Texts::load(std::filesystem::path(DESKTOP_FOLDER) / "ui" / "texts").value();
    texts.choose(language);
    putKeys(texts, desktop::KeyTable());
    return texts;
}

inline const desktop::Texts ENGLISH = textsIn("en");
