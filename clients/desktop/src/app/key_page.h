#pragma once

#include <optional>
#include <string>
#include <vector>
#include "app/part.h"

namespace desktop
{
/// The page of the settings window with the keys of all actions. A click on one waits for its new key.
class KeyPage
{
public:
    explicit KeyPage(const Shared & shared);

    /// Everything of the page but the button that closes the window.
    void describe(const Texts & texts, DialogContent & content);
    /// Forgets a question and the search.
    void start();
    /// False when nothing was open.
    bool leaveQuestion();
private:
    enum class Step
    {
        List,
        Catching,
        IsUsed, /// the key belongs to other actions
        ResetAll
    };
    using Rows = std::vector<std::optional<Action>>; /// without an action: a heading

    Rows findRows(const Texts & texts) const;
    DialogList list(const Texts & texts, Rows rows);
    DialogRow describeRow(const Texts & texts, const Rows & rows, size_t row) const;
    std::string question(const Texts & texts) const;
    bool take(const KeyPress & press);
    /// Asks before it takes a key from another action.
    void change(KeyTable::Keys keys);
    void save(const KeyTable & keys);

    const Shared & m_shared;
    Step m_step = Step::List;
    std::string m_search;
    std::optional<Action> m_current;
    KeyTable::Keys m_wanted; /// while asking
    std::vector<Action> m_users; /// that have them
    std::optional<std::string> m_refused; /// a key that cannot be used, empty when it has no name
};
}
