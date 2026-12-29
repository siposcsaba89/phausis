#pragma once

#include <chrono>
#include <optional>
#include <app/alive.h>
#include <app/part.h>
#include <logic/updates.h>
#include <system/web_page.h>

namespace desktop
{
struct UpdateSource
{
    InstalledVersion installed;
    system::ReadWebPage read = system::readWebPage;
    std::chrono::milliseconds first_check_after = std::chrono::seconds(10);
    std::chrono::milliseconds question_after = std::chrono::minutes(1);
};

class UpdateTasks final : public Part
{
public:
    UpdateTasks(const Shared & shared, std::optional<UpdateSource> source);

    void addActions(Actions & actions) override;
    void describe(WindowContent & content) const override;
    std::vector<DialogField> settings(const Texts & texts) override;
    void update() override;
    std::optional<core::Time> nextDeadline() const override;
private:
    using Found = model::Result<std::optional<NewVersion>>;

    enum class Offer
    {
        None,
        Question,
        Version
    };

    std::optional<bool> isAllowed() const;
    bool canDisturb() const;
    void accept();
    void refuse();
    void allow(bool is_allowed);
    void look(bool is_wanted);
    void finish(const Found & found);
    void openPage() const;

    const Shared & m_shared;
    const std::optional<UpdateSource> m_source;
    const core::Time m_start = std::chrono::steady_clock::now();
    Offer m_offer = Offer::None;
    std::optional<NewVersion> m_found;
    bool m_is_unannounced = false;
    bool m_is_looking = false;
    bool m_is_wanted = false;
    std::string_view m_answer_key;
    Alive m_alive;
};
}
