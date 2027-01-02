#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <common/settings.h>
#include <core/import_places.h>
#include <core/import_thumbnails.h>
#include <core/photo_import.h>
#include <core/workspace.h>
#include "app/dialogs.h"
#include <app/ended_job.h>
#include "app/job_progress.h"
#include "app/part.h"
#include <logic/copy_speed.h>
#include "logic/dialog_content.h"
#include "logic/import_messages.h"
#include "logic/import_photos.h"

namespace desktop
{
/// Knows which cameras and cards are connected, asks what to import, starts it, and shows the progress and the result.
class ImportDialog final : public Part
{
public:
    using ShowPhotos = std::function<void(const core::Job &, const std::filesystem::path & root)>;

    ImportDialog(const Shared & shared, ShowPhotos show_photos);
    ~ImportDialog() override;

    void addActions(Actions & actions) override;
    /// The message about a finished import. False: there is none.
    bool dismissNotice();
    void describe(WindowContent & content) const override;
    void handle(const SDL_Event & event) override;
    void update() override;
    std::optional<core::Time> nextDeadline() const override;
    void ask();
    /// Windows does not tell everything.
    void refreshPlaces();
    /// The same, and tells the user that it goes on for a while.
    void search();
    /// The list is complete and fits to the settings.
    bool isReady() const;

    /// As if the user had chosen it in the dialog of the system.
    void useSource(const std::filesystem::path & folder);
    void useFolder(const std::filesystem::path & folder);
private:
    struct Marked
    {
        core::ImportSelection photos;
        std::vector<size_t> files; /// in the list
    };
    /// What the open dialog shows.
    struct Question
    {
        uint64_t dialog = 0;
        std::optional<core::ImportPlace> place;
        std::shared_ptr<core::ImportSource> source;
        std::shared_ptr<std::atomic<bool>> stop;
        core::ImportCounts counts;
        std::optional<core::ImportList> list; /// empty until it is complete
        core::ImportTarget listed_for;
        uint64_t list_number = 0;
        bool is_working = false; /// with the list
        bool offers_lost = false;
        Message list_problem;
        std::optional<std::string> own_format;
        ImportChoice choice;
        std::optional<ImportPhotos> photos; /// of the list, for the choice
        std::set<ImportChoice::Day> open; /// days that show their photos
        std::optional<size_t> last_photo; /// that was clicked, where a choice with Shift begins
        std::optional<ImportChoice::Day> last_day;
        std::unique_ptr<core::ImportThumbnails> thumbnails;
        std::vector<size_t> wanted; /// thumbnails
        std::optional<Marked> marked;
        bool is_answered = false;
        Message problem;
        Message news;
    };

    bool isAsking() const;
    bool hasFormat() const;
    core::ImportTarget target() const;
    /// After a change of the settings or the list.
    void updateChoice(bool is_new_list = false);
    /// A list that is read for the first time or once more: nothing is left out.
    void forgetChoice();
    void takePlaces(const std::vector<core::ImportPlace> & places);
    void choosePlace(core::ImportPlace place);
    void readList();
    void takeList(core::ImportList list);
    /// After the user has changed where the photos go.
    void followTarget();
    void stopList();
    void readThumbnails();
    void takeThumbnail(size_t photo, model::Result<Thumbnail> thumbnail);
    void copy();
    /// Of a row in the list, or null for the row with all days.
    const core::ImportDay * dayOf(size_t row) const;
    void close();

    DialogContent describe(const Texts & texts);
    DialogField describeSource(const Texts & texts);
    DialogField describeFormat(const Texts & texts);
    DialogList describeDays(const Texts & texts) const;
    std::vector<MenuItem> sources(const Texts & texts);
    std::vector<MenuItem> filesToCopy(const Texts & texts);
    std::vector<MenuItem> formats(const Texts & texts);
    void toggleRow(size_t row);
    void toggleToRow(size_t row);
    void toggleTile(size_t row, size_t tile);
    void toggleToTile(size_t row, size_t tile);
    void openRow(size_t row);
    void choose(const ChooseFolder & dialog, const std::filesystem::path & start, std::function<void(std::filesystem::path)> chosen);
    bool canFindPlaces() const;
    bool canFindAllPlaces() const;
    void mark(bool imported);
    void readCollection();
    void start();
    std::string describeCopying(const core::Job & job) const;
    void finish(const core::Job & job);
    void showResult(const core::Job & job);
    void showEnded();
    void stopTelling();

    const Shared & m_shared;
    core::Workspace & m_workspace;
    Dialogs & m_dialogs;
    JobProgress & m_progress;
    common::ImportSettings m_settings;
    ShowPhotos m_show_photos;
    std::vector<core::ImportPlace> m_places;
    std::optional<core::Time> m_look_again;
    std::optional<core::Time> m_search_end;
    Question m_question;
    bool m_is_running = false;
    CopySpeed m_speed; /// of the import that runs
    std::optional<core::ImportPlace> m_last_chosen; /// where Phausis cannot find places by itself
    std::optional<uint64_t> m_hidden; /// the import that goes on without a dialog
    std::optional<core::Job> m_ended; /// it has ended, and its result was not looked at yet
    EndedNotice m_notice;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::shared_ptr<void> m_watch;
};
}
