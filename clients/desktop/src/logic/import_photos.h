#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <core/import_list.h>
#include "logic/dialog_content.h"
#include "logic/texts.h"

namespace desktop
{
/// Which of the new files the user wants.
struct ImportChoice
{
    using Day = std::optional<std::chrono::year_month_day>;

    core::PairChoice files = core::PairChoice::Both;
    bool videos = false;
    core::ImportDays left_out = {};
    bool leaves_out_unknown = false; /// the files whose day the source does not know
    std::set<size_t> photos_left_out = {}; /// of the days that are wanted
    std::map<Day, core::FileAmount> files_left_out = {}; /// the new files of these photos

    bool isWanted(const Day & day) const;
    void want(const Day & day, bool is_wanted);
    /// Whether it is wanted or not.
    core::FileAmount newFiles(const core::ImportDay & day) const;
    core::FileAmount wantedFiles(const core::ImportDay & day) const;
    core::FileAmount wantedFiles(const core::ImportCounts & counts) const;
    core::ImportSelection selection(const core::ImportCounts & counts) const;
};

/// Lost photos are offered without a tick: the user can have deleted many of them on purpose.
void leaveOutLost(ImportChoice & choice, const core::ImportList & list);

/// The photos of the days, for one choice of files. A raw file and its JPEG are one photo.
class ImportPhotos
{
public:
    struct Photo
    {
        size_t photo = 0; /// as in core::ListedImport
        std::string name;
        std::vector<size_t> files; /// in the list
        core::FileAmount new_files; /// that would be copied
        bool is_pair = false;
    };

    ImportPhotos(const core::ImportList & list, core::PairChoice files, bool videos);

    /// Without videos that nobody wants.
    const std::vector<Photo> & at(const ImportChoice::Day & day) const;
    /// Null when it is not there.
    const Photo * find(size_t photo) const;
    /// All or none of a day.
    void toggleDay(ImportChoice & choice, const core::ImportDay & day) const;
    void toggle(ImportChoice & choice, const ImportChoice::Day & day, size_t photo) const;
    /// Gives all of them the same state.
    void want(ImportChoice & choice, const std::vector<std::pair<ImportChoice::Day, size_t>> & photos, bool is_wanted) const;
    void wantDay(ImportChoice & choice, const core::ImportDay & day, bool is_wanted) const;
    /// Brings the files that are left out up to date.
    void count(ImportChoice & choice) const;
    size_t wantedPhotos(const ImportChoice & choice) const;

    static bool isOn(const ImportChoice & choice, const ImportChoice::Day & day, const Photo & photo);
    static DialogTile describe(const Texts & texts, const ImportChoice & choice, const ImportChoice::Day & day, const Photo & photo);
private:
    void change(ImportChoice & choice, const ImportChoice::Day & day, size_t photo) const;

    std::map<ImportChoice::Day, std::vector<Photo>> m_days;
    std::map<ImportChoice::Day, std::vector<size_t>> m_all; /// also those that are not shown
};
}
