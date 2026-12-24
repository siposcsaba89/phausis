#pragma once

#include <algorithm>
#include <mutex>
#include <core/looks.h>
#include "test_support.h"

/// Looks of the user in memory, beside the usual ones of the tests.
class FakeLooks : public model::LookLibrary
{
public:
    model::Result<model::SavedLooks> list() override
    {
        const std::lock_guard lock(mutex);
        return model::SavedLooks{looks, {}};
    }
    model::Result<model::SavedLook> add(const model::NewLook & look) override
    {
        const std::lock_guard lock(mutex);
        return looks.emplace_back(color::ProfileId{"Mine #" + std::to_string(looks.size()), 1}, "My look", look.cameras,
            look.look.picture_style, false, true, false, look.scenes, look.error);
    }
    model::Result<void> use(const color::ProfileId & id, bool is_used) override
    {
        return change(id, [=](model::SavedLook & look) { look.is_in_use = is_used; });
    }
    model::Result<void> rename(const color::ProfileId & id, const std::string & label) override
    {
        return change(id, [&](model::SavedLook & look) { look.label = label; });
    }
    model::Result<void> remove(const color::ProfileId & id) override
    {
        return change(id, [&](model::SavedLook & look) {
            deleted.push_back(look);
            looks.erase(looks.begin() + (&look - looks.data()));
        });
    }
    model::Result<model::SavedLook> importFile(const std::filesystem::path &, const std::string &) override
    {
        return add({.cameras = {"Canon EOS 77D"}});
    }
    model::Result<std::filesystem::path> exportFile(const color::ProfileId & id, const std::filesystem::path & folder) override
    {
        return change(id, [](model::SavedLook &) {}).transform([&] { return folder / "look.json"; });
    }
    std::optional<color::CameraLookData> find(const color::ProfileId &) override
    {
        return color::CameraLookData{};
    }
    std::shared_ptr<const color::ProfileStore> store() override
    {
        const std::lock_guard lock(mutex);
        std::vector<color::ProfileInfo> profiles{STANDARD, NEUTRAL};
        for (const model::SavedLook & look : looks)
            profiles.insert(look.is_in_use ? profiles.begin() : profiles.end(),
                {look.id, look.label, look.is_in_use ? look.picture_style : std::nullopt});
        return ::store(profiles);
    }

    std::mutex mutex;
    std::vector<model::SavedLook> looks, deleted;
private:
    model::Result<void> change(const color::ProfileId & id, const std::function<void(model::SavedLook &)> & function)
    {
        const std::lock_guard lock(mutex);
        const auto look = std::ranges::find(looks, id, &model::SavedLook::id);
        if (look == looks.end())
            return std::unexpected(model::Error{ErrorCode::NotFound, "no such look"});
        function(*look);
        return {};
    }
};

class FakeFitter : public model::LookFitter
{
public:
    model::Result<model::LookSurvey> survey(const model::LookSurveyRequest & given, const std::atomic<bool> &,
        const model::LookProgressFunction & progress) override
    {
        progress({model::LookStep::SurveyPhotos, 1, 1, 1.0f});
        photos = given.photos;
        return found;
    }
    model::Result<model::LookReport> fit(const model::LookRequest & given, const std::atomic<bool> & stop,
        const model::LookProgressFunction & progress) override
    {
        request = given;
        progress({model::LookStep::ComparePhotos, 1, 2, 0.5f});
        if (stop)
            return std::unexpected(model::Error{ErrorCode::Cancelled, "stopped"});
        return report;
    }

    std::vector<model::PhotoId> photos;
    model::LookSurvey found;
    model::LookRequest request;
    model::LookReport report;
};
