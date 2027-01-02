#include "logic/import_photos.h"

#include <algorithm>
#include <ranges>
#include <utility>
#include <core/file_system.h>

namespace desktop
{
bool ImportChoice::isWanted(const Day & day) const
{
    return day ? !left_out.contains(*day) : !leaves_out_unknown;
}

void ImportChoice::want(const Day & day, bool is_wanted)
{
    if (!day)
        leaves_out_unknown = !is_wanted;
    else if (is_wanted)
        left_out.erase(*day);
    else
        left_out.insert(*day);
}

core::FileAmount ImportChoice::newFiles(const core::ImportDay & day) const
{
    return day.new_files.chosen(files) + (videos ? day.videos : core::FileAmount());
}

core::FileAmount ImportChoice::wantedFiles(const core::ImportDay & day) const
{
    if (!isWanted(day.day))
        return {};
    core::FileAmount amount = newFiles(day);
    if (const auto left = files_left_out.find(day.day); left != files_left_out.end())
        amount = {amount.files - std::min(amount.files, left->second.files), amount.bytes - std::min(amount.bytes, left->second.bytes)};
    return amount;
}

core::FileAmount ImportChoice::wantedFiles(const core::ImportCounts & counts) const
{
    core::FileAmount amount;
    for (const core::ImportDay & day : counts.days)
        amount = amount + wantedFiles(day);
    return amount;
}

core::ImportSelection ImportChoice::selection(const core::ImportCounts & counts) const
{
    core::ImportSelection result{.days = core::ImportDays(), .left_out = photos_left_out, .choice = files, .videos = videos};
    for (const core::ImportDay & day : counts.days)
        if (isWanted(day.day) && day.day)
            result.days->insert(*day.day);
        else if (isWanted(day.day))
            result.without_day = true;
    return result;
}

ImportPhotos::ImportPhotos(const core::ImportList & list, core::PairChoice files, bool videos)
{
    for (const auto & [day, photos] : core::photosByDay(list))
        for (const core::SourcePhoto & source : photos)
        {
            m_all[day].push_back(source.photo);
            const core::ListedImport & first = list.files[source.files.front()];
            if (first.is_video && !videos)
                continue;
            Photo photo{source.photo, core::toUtf8(first.file.path.filename()), source.files};
            photo.is_pair = first.is_raw && !std::ranges::all_of(source.files, [&](size_t i) { return list.files[i].is_raw; });
            for (const size_t i : source.files)
            {
                const core::ListedImport & file = list.files[i];
                const bool is_copied = !photo.is_pair || files == core::PairChoice::Both ||
                    (files == core::PairChoice::Raw) == file.is_raw;
                if (is_copied && !file.isKnown())
                    photo.new_files.add(file.file.size);
            }
            m_days[day].push_back(std::move(photo));
        }
}

void leaveOutLost(ImportChoice & choice, const core::ImportList & list)
{
    std::set<size_t> has_new;
    for (const core::ListedImport & file : list.files)
        if (!file.isKnown() && !file.is_offered_again)
            has_new.insert(file.photo);
    for (const core::ListedImport & file : list.files)
        if (file.is_offered_again && !has_new.contains(file.photo))
            choice.photos_left_out.insert(file.photo);
}

const std::vector<ImportPhotos::Photo> & ImportPhotos::at(const ImportChoice::Day & day) const
{
    static const std::vector<Photo> NONE;
    const auto photos = m_days.find(day);
    return photos == m_days.end() ? NONE : photos->second;
}

const ImportPhotos::Photo * ImportPhotos::find(size_t photo) const
{
    for (const std::vector<Photo> & photos : m_days | std::views::values)
        if (const auto found = std::ranges::find(photos, photo, &Photo::photo); found != photos.end())
            return &*found;
    return nullptr;
}

void ImportPhotos::toggleDay(ImportChoice & choice, const core::ImportDay & day) const
{
    const bool had_all = choice.wantedFiles(day) == choice.newFiles(day);
    choice.want(day.day, !had_all);
    if (const auto all = m_all.find(day.day); all != m_all.end())
        for (const size_t photo : all->second)
            choice.photos_left_out.erase(photo);
    count(choice);
}

void ImportPhotos::wantDay(ImportChoice & choice, const core::ImportDay & day, bool is_wanted) const
{
    if (choice.newFiles(day).files == 0)
        return;
    // A day of which only a part is wanted first becomes complete.
    while (is_wanted ? choice.wantedFiles(day) != choice.newFiles(day) : choice.wantedFiles(day).files > 0)
        toggleDay(choice, day);
}

void ImportPhotos::want(ImportChoice & choice, const std::vector<std::pair<ImportChoice::Day, size_t>> & photos, bool is_wanted) const
{
    for (const auto & [day, number] : photos)
        if (const Photo * photo = find(number); photo && photo->new_files.files > 0 && isOn(choice, day, *photo) != is_wanted)
            change(choice, day, number);
    count(choice);
}

void ImportPhotos::toggle(ImportChoice & choice, const ImportChoice::Day & day, size_t photo) const
{
    change(choice, day, photo);
    count(choice);
}

void ImportPhotos::change(ImportChoice & choice, const ImportChoice::Day & day, size_t photo) const
{
    if (!choice.isWanted(day))
    {
        choice.want(day, true);
        if (const auto all = m_all.find(day); all != m_all.end())
            choice.photos_left_out.insert(all->second.begin(), all->second.end());
    }
    if (!choice.photos_left_out.erase(photo))
        choice.photos_left_out.insert(photo);
}

void ImportPhotos::count(ImportChoice & choice) const
{
    choice.files_left_out.clear();
    if (choice.photos_left_out.empty())
        return;
    for (const auto & [day, photos] : m_days)
        for (const Photo & photo : photos)
            if (choice.photos_left_out.contains(photo.photo))
            {
                core::FileAmount & amount = choice.files_left_out[day];
                amount = amount + photo.new_files;
            }
}

size_t ImportPhotos::wantedPhotos(const ImportChoice & choice) const
{
    size_t count = 0;
    for (const auto & [day, photos] : m_days)
        count += size_t(std::ranges::count_if(photos, [&](const Photo & photo) { return isOn(choice, day, photo); }));
    return count;
}

bool ImportPhotos::isOn(const ImportChoice & choice, const ImportChoice::Day & day, const Photo & photo)
{
    return photo.new_files.files > 0 && choice.isWanted(day) && !choice.photos_left_out.contains(photo.photo);
}

DialogTile ImportPhotos::describe(const Texts & texts, const ImportChoice & choice, const ImportChoice::Day & day, const Photo & photo)
{
    return {.picture = photo.photo,
        .name = photo.name,
        .mark = photo.is_pair ? texts("gallery.raw_jpeg") : std::string(),
        .note = photo.new_files.files == 0 ? texts("import.known_photo") : std::string(),
        .is_on = isOn(choice, day, photo)};
}
}
