#pragma once

#include <cstdint>
#include <memory>
#include <core/looks.h>
#include "app/alive.h"
#include "app/look_list.h"
#include "app/look_pictures.h"
#include "app/part.h"

namespace desktop
{
/// Learns the look of a camera from photos that the user chooses, and asks what happens with the result.
class LookTasks final : public Part
{
public:
    LookTasks(const Shared & shared, gpu::Graphics & graphics);

    void extendList(model::ParamId setting, std::vector<MenuItem> & items) override;
    std::vector<DialogField> settings(const Texts & texts) override;
private:
    using Learned = std::shared_ptr<const core::LearnedLook>;
    struct Question;

    /// Starts with the folder that is open.
    void learn();
    void ask();
    void useFolder(const std::filesystem::path & folder);
    void stopSearch();
    void search();
    void takePhotos(const core::Job & job);
    void start();
    void finish(const core::Job & job);
    void showResult(Learned learned, size_t example);
    void showLeftOut(Learned learned, size_t example);
    void answer(const model::SavedLook & look, bool is_used);
    void remove(const model::SavedLook & look);

    DialogContent describe(const Texts & texts);
    DialogField describeFolder(const Texts & texts);
    void describeGroups(const Texts & texts, DialogContent & content);
    void describeSearch(const Texts & texts, DialogContent & content) const;

    const Shared & m_shared;
    std::shared_ptr<Question> m_question;
    LookPictures m_pictures;
    LookList m_list;
    Alive m_alive;
};
}
