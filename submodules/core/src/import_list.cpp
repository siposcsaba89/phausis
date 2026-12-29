#include "core/import_list.h"

#include <algorithm>
#include <map>
#include <ranges>
#include <string_view>
#include <tuple>
#include <utility>
#include "core/imported_store.h"
#include "core/jpeg_pairs.h"
#include "exceptions.h"
#include "file_names.h"
#include "photo_data.h"
#include "source_thread.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
using Day = std::optional<std::chrono::year_month_day>;
using Name = fs::path::string_type;

const std::chrono::milliseconds BETWEEN_REPORTS{250};
/// A JPEG with the name of a raw file, but from another time, is a photo of its own.
const std::chrono::minutes SAME_PHOTO{1};

std::unexpected<model::Error> error(model::ErrorCode code, std::string message)
{
    return std::unexpected(model::Error{code, std::move(message)});
}

std::unexpected<model::Error> cancelled()
{
    return error(model::ErrorCode::Cancelled, "the reading was cancelled");
}

Day dayOf(const SourceFile & file)
{
    return file.time.transform([](std::chrono::local_seconds time) {
        return std::chrono::year_month_day(std::chrono::floor<std::chrono::days>(time));
    });
}

bool isApart(const SourceFile & a, const SourceFile & b)
{
    return a.time && b.time && std::chrono::abs(*a.time - *b.time) > SAME_PHOTO;
}

struct FolderFile
{
    fs::path path;
    uint64_t size = 0;
    std::vector<std::chrono::local_seconds> times;
    bool is_read = false; /// then the times contain the one in the photo
};
using FilesByName = std::map<Name, FolderFile>;

/// The files in the folder of a day.
struct TargetFolder
{
    fs::path path;
    FilesByName files;
    FilesByName tidied; /// in the subfolder for JPEGs
};

class TargetFolders
{
public:
    TargetFolders(const Services & services, ImportTarget target) :
        m_disk(services.disk), m_photos(services.source), m_target(std::move(target))
    {
    }

    model::Result<TargetFolder *> at(const std::chrono::year_month_day & day)
    {
        if (const auto known = m_folders.find(day); known != m_folders.end())
            return &known->second;
        auto path = findFolderOf(*m_disk, m_target.folder, m_target.format, day);
        if (!path)
            return std::unexpected(path.error());
        TargetFolder folder{std::move(*path)};
        if (const auto read = readNames(folder.path, folder.files); !read)
            return std::unexpected(read.error());
        const auto subfolder = findJpegSubfolder(*m_disk, folder.path);
        if (subfolder && !subfolder->empty())
            if (const auto read = readNames(*subfolder, folder.tidied); !read)
                return std::unexpected(read.error());
        return &m_folders.emplace(day, std::move(folder)).first->second;
    }

    /// Other programs change the times of a file, and some folders cannot keep them. Then the photo itself is asked.
    bool contains(FilesByName & files, const ListedImport & wanted)
    {
        const auto found = files.find(nameKey(wanted.file.path.filename()));
        if (found == files.end() || found->second.size != wanted.file.size)
            return false;
        FolderFile & file = found->second;
        const auto matches = [&] {
            return std::ranges::any_of(file.times, [&](std::chrono::local_seconds time) {
                return wanted.file.time && isSameTime(time, *wanted.file.time);
            });
        };
        if (wanted.is_video || matches())
            return true;
        if (!std::exchange(file.is_read, true))
            if (const auto data = readPhotoData(*m_photos, file.path, wanted.is_raw); data && data->time)
                file.times.push_back(*data->time);
        return matches();
    }
private:
    model::Result<void> readNames(const fs::path & folder, FilesByName & names)
    {
        const auto files = m_disk->listFiles(folder);
        if (!files && files.error().code != model::ErrorCode::NotFound)
            return std::unexpected(files.error());
        const bool has_dates = m_disk->keepsDates(folder);
        for (const ListedFile & file : files.value_or(std::vector<ListedFile>()))
            if (!file.is_folder)
            {
                FolderFile & known = names[nameKey(file.name)];
                known = {folder / file.name, file.size};
                for (const auto & time : {file.created, file.modified})
                    if (time && has_dates)
                        known.times.push_back(*time);
            }
        return {};
    }

    std::shared_ptr<FileSystem> m_disk;
    std::shared_ptr<model::PhotoSource> m_photos;
    ImportTarget m_target;
    std::map<std::chrono::year_month_day, TargetFolder> m_folders;
};

void findPhotos(std::vector<ListedImport> & files)
{
    std::map<std::pair<fs::path, Name>, size_t> raws;
    for (size_t i = 0; i < files.size(); ++i)
    {
        files[i].photo = i;
        files[i].day = dayOf(files[i].file);
        if (files[i].is_raw)
            raws.emplace(std::pair(files[i].file.path.parent_path(), nameKey(files[i].file.path.stem())), i);
    }
    for (ListedImport & file : files)
    {
        const auto raw = raws.find({file.file.path.parent_path(), nameKey(file.file.path.stem())});
        if (raw == raws.end() || isApart(files[raw->second].file, file.file))
            continue;
        if (file.is_video)
            continue;
        file.photo = raw->second;
        file.day = files[raw->second].day;
    }
}

model::Result<void> evaluate(ImportList & list, TargetFolders * folders, bool offers_lost)
{
    findPhotos(list.files);
    std::vector<uint8_t> has_raw(list.files.size()), has_jpeg(list.files.size());
    for (const ListedImport & file : list.files)
        (file.is_raw ? has_raw : has_jpeg)[file.photo] = 1;
    list.counts.videos = list.counts.known_videos = list.counts.lost = {};
    std::map<Day, ImportDay> days;
    for (ListedImport & file : list.files)
    {
        ImportDay & day = days[file.day];
        day.day = file.day;
        file.is_in_folder = false;
        if (folders && file.day)
        {
            const auto folder = folders->at(*file.day);
            if (!folder)
                return std::unexpected(folder.error());
            day.folder = (*folder)->path;
            file.is_in_folder = folders->contains((*folder)->files, file) ||
                (!file.is_raw && folders->contains((*folder)->tidied, file));
        }
        const bool is_lost = file.is_remembered && !file.is_in_folder;
        file.is_offered_again = offers_lost && is_lost;
        if (file.is_video)
        {
            (file.isKnown() ? day.known_videos : day.videos).add(file.file.size);
            (file.isKnown() ? list.counts.known_videos : list.counts.videos).add(file.file.size);
            continue;
        }
        if (is_lost)
            list.counts.lost.add(file.file.size);
        const bool is_pair = has_raw[file.photo] && has_jpeg[file.photo];
        (file.isKnown() ? day.known : !is_pair ? day.new_files.alone : file.is_raw ? day.new_files.raws : day.new_files.jpegs)
            .add(file.file.size);
    }
    const auto sorted = days | std::views::values;
    list.counts.days.assign(sorted.begin(), sorted.end());
    return {};
}

model::Result<ImportList> readList(const Services & services, ImportSource & source, TargetFolders * folders,
    bool offers_lost, const std::atomic<bool> & stop, const std::function<void(ImportCounts)> & report)
{
    ImportList list;
    const auto remembered = services.imported->count();
    if (!remembered)
        return std::unexpected(remembered.error());
    list.counts.remembered = *remembered;
    std::optional<model::Error> problem;
    auto next_report = std::chrono::steady_clock::now() + BETWEEN_REPORTS;
    auto unread = source.list([&](SourceFile file) {
        const bool is_raw = isRawName(file.path), is_video = !is_raw && isVideoName(file.path);
        if (!is_raw && !is_video && !isJpegName(file.path))
            list.counts.others.add(file.size);
        else
        {
            const auto entries = services.imported->find(file.size);
            if (!entries)
            {
                problem = entries.error();
                return false;
            }
            const bool is_known = isImported(toUtf8(file.path.filename()), file.time, *entries);
            list.files.push_back({std::move(file), is_raw, is_video, is_known});
        }
        if (report && std::chrono::steady_clock::now() >= next_report)
        {
            if (const auto evaluated = evaluate(list, folders, offers_lost); !evaluated)
            {
                problem = evaluated.error();
                return false;
            }
            report(list.counts);
            next_report = std::chrono::steady_clock::now() + BETWEEN_REPORTS;
        }
        return !stop;
    });
    if (problem)
        return std::unexpected(*problem);
    if (stop)
        return cancelled();
    if (!unread)
        return std::unexpected(unread.error());
    list.counts.unread_folders = std::move(*unread);
    return evaluate(list, folders, offers_lost).transform([&] { return std::move(list); });
}

/// Runs a command without a photo that ends with a value from another thread.
template <typename T>
void submitFor(Workspace & workspace, std::function<void(std::function<void(model::Result<T>)>)> start,
    std::function<void(model::Result<T>)> done)
{
    const auto value = std::make_shared<std::optional<T>>();
    workspace.submit({}, [&workspace, start = std::move(start), value](Command & command) {
        if (!workspace.services().disk || !workspace.services().imported)
            return command.finish(error(model::ErrorCode::Unsupported, "this program cannot import photos"));
        start(command.continueWith<model::Result<T>>([value](Command & command, model::Result<T> result) {
            if (!result)
                return command.finish(std::unexpected(result.error()));
            *value = std::move(*result);
            command.finish(CommandResult());
        }));
    }, [value, done = std::move(done)](const model::Result<CommandResult> & result) {
        if (done)
            done(result.transform([&](const CommandResult &) { return std::move(**value); }));
    });
}
}

void FileAmount::add(uint64_t size)
{
    ++files;
    bytes += size;
}

FileAmount FileAmount::operator+(const FileAmount & other) const
{
    return {files + other.files, bytes + other.bytes};
}

FileAmount NewFiles::chosen(PairChoice choice) const
{
    return alone + (choice == PairChoice::Jpeg ? FileAmount() : raws) + (choice == PairChoice::Raw ? FileAmount() : jpegs);
}

FileAmount NewFiles::left(PairChoice choice) const
{
    return choice == PairChoice::Jpeg ? raws : choice == PairChoice::Raw ? jpegs : FileAmount();
}

NewFiles ImportCounts::newFiles() const
{
    NewFiles result;
    for (const ImportDay & day : days)
        result = {result.raws + day.new_files.raws, result.jpegs + day.new_files.jpegs, result.alone + day.new_files.alone};
    return result;
}

FileAmount ImportCounts::known() const
{
    FileAmount result;
    for (const ImportDay & day : days)
        result = result + day.known;
    return result;
}

bool ListedImport::isKnown() const
{
    return is_in_folder || (is_remembered && !is_offered_again);
}

void listImport(Workspace & workspace, std::shared_ptr<ImportSource> source, ImportTarget target, StopFlag stop,
    std::function<void(ImportCounts)> progress, std::function<void(model::Result<ImportList>)> done)
{
    if (!stop)
        stop = std::make_shared<std::atomic<bool>>(false);
    submitFor<ImportList>(workspace, [&workspace, source = std::move(source), target = std::move(target), stop = std::move(stop),
        progress = std::move(progress)](std::function<void(model::Result<ImportList>)> finish) {
        const auto report = progress ? workspace.onMainThread<ImportCounts>(progress) : nullptr;
        startSourceWork(workspace.services(), {source, stop, [services = forImport(workspace.services()), target, stop, report, finish](
            ImportSource & source) {
            finish(withoutExceptions([&]() -> model::Result<ImportList> {
                TargetFolders folders(services, target);
                return readList(services, source, target.folder.empty() ? nullptr : &folders, target.offers_lost, *stop, report);
            }));
        }, [finish](const model::Error & problem) { finish(std::unexpected(problem)); }});
    }, std::move(done));
}

void changeTarget(Workspace & workspace, ImportList list, ImportTarget target,
    std::function<void(model::Result<ImportList>)> done)
{
    const auto shared = std::make_shared<ImportList>(std::move(list));
    submitFor<ImportList>(workspace, [&workspace, shared, target = std::move(target)](
        std::function<void(model::Result<ImportList>)> finish) {
        workspace.services().workers->run(WorkKind::Load, [services = forImport(workspace.services()), shared, target, finish] {
            finish(withoutExceptions([&]() -> model::Result<ImportList> {
                TargetFolders folders(services, target);
                return evaluate(*shared, target.folder.empty() ? nullptr : &folders, target.offers_lost).transform([&] { return std::move(*shared); });
            }));
        });
    }, std::move(done));
}

void markPhotos(Workspace & workspace, const ImportList & list, const ImportSelection & selection, bool imported,
    std::function<void(model::Result<size_t>)> done)
{
    std::vector<ImportedFile> files;
    for (const ListedImport & file : list.files)
        if (file.day && selection.contains(file) && (selection.videos || !file.is_video) && !(imported && file.is_remembered))
            files.push_back({toUtf8(file.file.path.filename()), file.file.size, file.file.time, {}, {}, ImportOrigin::Marked});
    submitFor<size_t>(workspace, [&workspace, files = std::move(files), imported](std::function<void(model::Result<size_t>)> finish) {
        workspace.services().workers->run(WorkKind::Save, [store = workspace.services().imported, files, imported, finish] {
            finish(withoutExceptions([&] { return imported ? store->add(files) : store->removeMarked(files); }));
        });
    }, std::move(done));
}

bool ImportSelection::contains(const ListedImport & file) const
{
    return (!days || (file.day ? days->contains(*file.day) : without_day)) && (!photos || photos->contains(file.photo)) &&
        !left_out.contains(file.photo);
}

std::map<std::optional<std::chrono::year_month_day>, std::vector<SourcePhoto>> photosByDay(const ImportList & list)
{
    std::map<size_t, SourcePhoto> photos;
    for (size_t i = 0; i < list.files.size(); ++i)
    {
        SourcePhoto & photo = photos[list.files[i].photo];
        photo.photo = list.files[i].photo;
        photo.files.insert(list.files[i].is_raw ? photo.files.begin() : photo.files.end(), i);
    }
    std::map<Day, std::vector<SourcePhoto>> result;
    for (SourcePhoto & photo : photos | std::views::values)
        result[list.files[photo.files.front()].day].push_back(std::move(photo));
    const auto place = [&](const SourcePhoto & photo) {
        const SourceFile & file = list.files[photo.files.front()].file;
        return std::tie(file.time, file.path);
    };
    for (std::vector<SourcePhoto> & day : result | std::views::values)
        std::ranges::sort(day, {}, place);
    return result;
}

std::vector<ImportPhoto> choosePhotos(const ImportList & list, const ImportSelection & selection)
{
    std::vector<uint8_t> has_raw(list.files.size()), has_jpeg(list.files.size());
    for (const ListedImport & file : list.files)
        (file.is_raw ? has_raw : has_jpeg)[file.photo] = 1;
    std::map<size_t, ImportPhoto> photos;
    for (const ListedImport & file : list.files)
    {
        const bool is_pair = has_raw[file.photo] && has_jpeg[file.photo];
        const bool is_chosen = file.is_video ? selection.videos :
            !is_pair || selection.choice == PairChoice::Both || (selection.choice == PairChoice::Raw) == file.is_raw;
        photos[file.photo].files.push_back({file.file, file.is_raw, file.is_video,
            is_chosen && selection.contains(file) && (selection.again || !file.isKnown())});
    }
    std::vector<ImportPhoto> result;
    for (ImportPhoto & photo : photos | std::views::values)
        if (std::ranges::any_of(photo.files, &ImportPhoto::File::is_wanted))
            result.push_back(std::move(photo));
    return result;
}
}
