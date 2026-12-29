#include <rawio/look_merge.h>

#include <algorithm>
#include <utility>
#include <failure.h>
#include <look_choices.h>
#include <look_reader.h>
#include <look_writer.h>

namespace rawio
{
namespace
{
std::optional<LookFile> readLook(const std::string & text)
{
    auto look = guarded({}, [&] { return parseLook(parseSmallJson(text)); });
    return look && hasRandomEnding(look->info.id.name) ? std::optional(std::move(*look)) : std::nullopt;
}

model::Result<LookChoices> readChoices(const std::optional<std::string> & text)
{
    return guarded({}, [&] { return text ? parseChoices(parseSmallJson(*text)) : LookChoices(); });
}

std::string renamedText(const LookFile & look)
{
    nlohmann::json content = look.content;
    content["name"] = withRandomEnding(withoutRandomEnding(look.info.id.name));
    if (const std::string label = look.info.label + " (2)"; label.size() <= MAX_LOOK_LABEL)
        content["label"] = label;
    return content.dump(2) + "\n";
}

class Merge
{
public:
    explicit Merge(const LookTexts & own)
    {
        for (const std::string & text : own.looks)
            if (auto look = readLook(text))
                m_own.push_back(std::move(*look));
    }

    void addLook(const std::string & text)
    {
        const auto look = readLook(text);
        if (!look)
        {
            ++m_result.unusable;
            return;
        }
        const auto same_id = std::ranges::find(m_own, look->info.id, [](const LookFile & own) { return own.info.id; });
        if (same_id == m_own.end())
            return take(*look, text, false);
        const auto same_content = std::ranges::find_if(m_own, [&](const LookFile & own) { return haveSameContent(own.content, look->content); });
        if (haveSameContent(same_id->content, look->content) || same_content != m_own.end())
        {
            ++m_result.same;
            if (!haveSameContent(same_id->content, look->content))
                m_new_ids.push_back({look->info.id, same_content->info.id});
            return;
        }
        const std::string renamed_text = renamedText(*look);
        if (const auto renamed = readLook(renamed_text))
        {
            m_new_ids.push_back({look->info.id, renamed->info.id});
            take(*renamed, renamed_text, true);
        }
        else
            ++m_result.unusable;
    }

    void addChoices(const std::optional<std::string> & own_text, const std::optional<std::string> & text)
    {
        if (!text)
            return;
        auto own = readChoices(own_text);
        const auto added = readChoices(text);
        if (!own || !added)
        {
            ++m_result.unusable;
            return;
        }
        const size_t count = own->in_use.size() + own->labels.size();
        for (LookChoice choice : added->in_use)
        {
            if (const auto renamed = std::ranges::find(m_new_ids, choice.id, &NewId::first); renamed != m_new_ids.end())
                choice.id = renamed->second;
            if (isThere(choice.id) && std::ranges::none_of(own->in_use, [&](const LookChoice & known) {
                    return known.camera == choice.camera && known.picture_style == choice.picture_style; }))
                own->in_use.push_back(choice);
        }
        for (const LookLabel & label : added->labels)
            if (isThere(label.id) && !std::ranges::contains(m_new_ids, label.id, &NewId::first) &&
                !std::ranges::contains(own->labels, label.id, &LookLabel::id))
                own->labels.push_back(label);
        if (own->in_use.size() + own->labels.size() > count)
            m_result.choices = toText(*own);
    }

    LookMerge finish() { return std::move(m_result); }
private:
    using NewId = std::pair<color::ProfileId, color::ProfileId>;

    void take(const LookFile & look, const std::string & text, bool is_renamed)
    {
        m_result.looks.push_back({lookFileName(look.info.id), text, is_renamed});
        m_own.push_back(look);
    }
    bool isThere(const color::ProfileId & id) const
    {
        return std::ranges::any_of(m_own, [&](const LookFile & look) { return look.info.id == id; });
    }

    std::vector<LookFile> m_own;
    std::vector<NewId> m_new_ids;
    LookMerge m_result;
};
}

LookMerge planLookMerge(const LookTexts & own, const LookTexts & backup)
{
    Merge merge(own);
    for (const std::string & text : backup.looks)
        merge.addLook(text);
    merge.addChoices(own.choices, backup.choices);
    return merge.finish();
}
}
