#include <file_access.h>

#include <app/language_tasks.h>
#include <app/resources.h>
#include <common/settings_store.h>
#include <log/log.h>
#include <logic/texts.h>
#include <system/android_calls.h>

namespace android_app
{
void askForFileAccess()
{
    using namespace desktop;
    if (system::android::ask("hasFileAccess"))
        return;
    auto texts = Texts::load(programFolder() / "ui" / "texts");
    if (!texts)
        return;
    texts->choose(bestLanguage(*texts, common::SettingsStore(common::defaultSettingsFile()).now().language));
    system::android::call("askForFileAccess", {(*texts)("file_access.title"), (*texts)("file_access.text"),
        (*texts)("file_access.open"), (*texts)("file_access.later")});
    logging::info("Access to all files: {}", system::android::ask("hasFileAccess"));
}
}
