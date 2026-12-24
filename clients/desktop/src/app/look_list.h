#pragma once

#include <functional>
#include <model/look_library.h>
#include "app/alive.h"
#include "app/part.h"

namespace desktop
{
/// The list of the looks of the user, and the dialogs that rename, copy, add and delete them.
class LookList
{
public:
    LookList(const Shared & shared, std::function<void()> learn);

    void open(Message news = {}, Message problem = {});
private:
    void show(const model::SavedLooks & looks, Message news, Message problem);
    std::vector<MenuItem> itemsOf(const model::SavedLook & look);
    /// Closes the dialog, and opens the list again when the work is done.
    std::function<void(const model::Result<void> &)> thenOpen(Message success);
    void use(const model::SavedLook & look, bool is_used);
    void askName(const model::SavedLook & look);
    void saveCopy(const model::SavedLook & look);
    void add();
    void askToDelete(const model::SavedLook & look);

    const Shared & m_shared;
    std::function<void()> m_learn;
    Alive m_alive;
};
}
