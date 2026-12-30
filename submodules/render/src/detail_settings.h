#pragma once

#include <model/edit.h>

namespace cvl
{
struct DetailValues;
}

namespace render
{
/// What the user asks for. 0 is nothing and 1 what suits the ISO of the photo.
struct DetailSettings
{
    float brightness = 0.0f;
    float colour = 0.0f;
    float sharpening = 0.0f;
    bool highlights = false; /// clipped ones are rebuilt before the demosaic, which takes no time worth mentioning

    bool fringes = false; /// of the lens are corrected before the demosaic, only together with other work

    bool operator==(const DetailSettings &) const = default;
    bool isOff() const { return *this == withoutDetail(); }
    bool differsOnlyInSharpening(DetailSettings other) const
    {
        other.sharpening = sharpening;
        return *this == other;
    }
    DetailSettings withoutDetail() const { return {.highlights = highlights}; }
};

DetailSettings detailSettings(const model::EditState & state);

/// All strengths come from here.
cvl::DetailValues detailValues(const DetailSettings & settings, float iso);
}
