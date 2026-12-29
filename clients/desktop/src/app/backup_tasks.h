#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <app/alive.h>
#include <app/part.h>
#include <common/backup.h>

namespace desktop
{
class BackupTasks final : public Part
{
public:
    explicit BackupTasks(const Shared & shared);
    /// Gives the restored settings back that the other parts have overwritten with their older ones.
    ~BackupTasks() override;

    std::vector<DialogField> settings(const Texts & texts) override;
private:
    struct Restored
    {
        common::Settings before;
        common::Settings backup;
    };

    bool isReady() const;
    void write(const std::filesystem::path & folder);
    void read(const std::filesystem::path & file);
    void ask(std::shared_ptr<const common::Backup> backup);
    void restore(std::shared_ptr<const common::Backup> backup, bool with_settings);
    void finish(const common::RestoredBackup & restored);

    void showWritten(const common::WrittenBackup & written);
    void showWaiting(std::string text);
    void showProblem(std::string title, std::string text);
    std::function<void()> closing() const;

    const Shared & m_shared;
    const common::BackupPlaces m_places;
    std::optional<Restored> m_restored;
    Alive m_alive;
};
}
