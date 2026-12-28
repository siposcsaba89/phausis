#include <photo_access.h>

#include <string>
#include <app/language_tasks.h>
#include <app/resources.h>
#include <common/settings_store.h>
#include <log/log.h>
#include <logic/texts.h>
#include <system/android_calls.h>

namespace android_app
{
std::optional<std::filesystem::path> askForPhotos()
{
    using namespace desktop;
    if (system::android::ask("hasPhotos"))
        return std::nullopt;
    auto texts = Texts::load(programFolder() / "ui" / "texts");
    if (!texts)
        return std::nullopt;
    texts->choose(bestLanguage(*texts, common::SettingsStore(common::defaultSettingsFile()).now().language));
    const std::optional<std::string> folder = system::android::askText("askForPhotos", {(*texts)("photo_access.title"),
        (*texts)("photo_access.text"), (*texts)("photo_access.pick"), (*texts)("photo_access.all"), (*texts)("photo_access.later")});
    logging::info("Access to photos: {}", system::android::ask("hasPhotos"));
    return folder && !folder->empty() ? std::optional(fromUtf8(*folder)) : std::nullopt;
}
}
