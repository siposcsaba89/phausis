#include "core/photo_import.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <mutex>
#include <ranges>
#include <string>
#include <thread>
#include <utility>
#include "core/edit_files.h"
#include "core/imported_store.h"
#include "core/jpeg_pairs.h"
#include "edit_format.h"
#include "exceptions.h"
#include "file_names.h"
#include "photo_data.h"
#include "source_thread.h"
#include "temporary_copies.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
const uint64_t SPARE_SPACE = 64 << 20;
const size_t MOST_NAMES = 1000;
const std::chrono::milliseconds BETWEEN_REPORTS{100};
const size_t READING_THREADS = 4;
const size_t ENTRIES_AT_ONCE = 100;

std::unexpected<model::Error> error(model::ErrorCode code, std::string message)
{
    return std::unexpected(model::Error{code, std::move(message)});
}

std::unexpected<model::Error> cancelled()
{
    return error(model::ErrorCode::Cancelled, "the job was cancelled");
}

bool isInside(const fs::path & folder, const fs::path & path)
{
    return std::ranges::mismatch(folder, path).in1 == folder.end();
}

/// Removes the file unless it got its final name.
class TemporaryFile
{
public:
    explicit TemporaryFile(std::shared_ptr<FileSystem> disk) : m_disk(std::move(disk)) {}
    TemporaryFile(TemporaryFile && other) noexcept : m_disk(std::move(other.m_disk)), m_path(std::exchange(other.m_path, {})) {}
    ~TemporaryFile()
    {
        if (!m_path.empty())
            static_cast<void>(withoutExceptions([&] { return m_disk->remove(m_path); }));
    }

    const fs::path & path() const
    {
        return m_path;
    }
    void own(fs::path path)
    {
        m_path = std::move(path);
    }
    void release()
    {
        m_path.clear();
    }
private:
    std::shared_ptr<FileSystem> m_disk;
    fs::path m_path;
};

struct Import
{
    Services services;
    std::shared_ptr<ImportSource> source;
    std::vector<ImportPhoto> photos;
    ImportOptions options;
    StopFlag stop;
    std::function<void(std::pair<size_t, float>)> report;
    std::function<void(std::pair<size_t, model::Result<JobResult>>)> finish;
    std::mutex naming;
    bool is_given_up = false; /// then no file may get its name any more
};

/// A complete copy that is the same as the original.
struct FinishedCopy
{
    const ImportPhoto::File * file;
    size_t item;
    TemporaryFile temporary;
    std::string hash;
    PhotoData data = {};
    std::string note = {};
};

class Importer
{
public:
    Importer(Import & import, ImportSource & source) :
        m_import(import), m_source(source), m_disk(import.services.disk), m_folder(import.options.target.folder)
    {
    }

    void run()
    {
        for (const fs::path & name : m_disk->fileNames(m_folder).value_or(std::vector<fs::path>()))
            m_old_files.push_back(m_folder / name);
        size_t item = 0;
        for (const ImportPhoto & photo : m_import.photos)
        {
            const size_t count = std::ranges::count_if(photo.files, &ImportPhoto::File::is_wanted);
            const auto done = *m_import.stop ? cancelled() : m_source_is_gone ? std::unexpected(*m_source_is_gone) :
                withoutExceptions([&] { return importPhoto(photo, item); });
            for (size_t i = item; !done && i < item + count; ++i)
                m_import.finish({i, std::unexpected(done.error())});
            item += count;
        }
    }
private:
    /// Every file has its result afterwards, or the error is the one of those that have none.
    model::Result<void> importPhoto(const ImportPhoto & photo, size_t item)
    {
        std::vector<FinishedCopy> copies;
        for (const ImportPhoto::File & file : photo.files)
        {
            if (!file.is_wanted)
                continue;
            if (auto copy = withoutExceptions([&] { return copyFile(file, item); }))
                copies.push_back(std::move(*copy));
            else
            {
                if (copy.error().code == model::ErrorCode::Disconnected)
                    m_source_is_gone = copy.error();
                m_import.finish({item, std::unexpected(copy.error())});
            }
            ++item;
        }
        if (copies.empty())
            return {};
        std::vector<FinishedCopy *> order;
        for (const bool raws : {false, true})
            for (FinishedCopy & copy : copies)
                if (copy.file->is_raw == raws)
                    order.push_back(&copy);

        const std::lock_guard lock(m_import.naming);
        if (m_import.is_given_up)
            return cancelled();
        const auto folder = makeFolder(order);
        if (!folder)
            return std::unexpected(folder.error());
        const auto places = findPlaces(photo, order, *folder);
        if (!places)
            return std::unexpected(places.error());
        for (size_t i = 0; i < order.size(); ++i)
            m_import.finish({order[i]->item, withoutExceptions([&] { return nameFile(*order[i], (*places)[i]); })});
        return {};
    }

    void report(size_t item, float progress)
    {
        const auto now = std::chrono::steady_clock::now();
        if (now < m_next_report)
            return;
        m_next_report = now + BETWEEN_REPORTS;
        m_import.report({item, progress});
    }

    model::Result<FinishedCopy> copyFile(const ImportPhoto::File & wanted, size_t item)
    {
        const SourceFile & file = wanted.file;
        const fs::path path = temporaryCopy(m_folder, file.path.filename());
        FinishedCopy copy{&wanted, item, TemporaryFile(m_disk), {}};
        auto writer = m_disk->createFile(path); // closed before the copy removes it
        if (!writer)
            return std::unexpected(writer.error());
        copy.temporary.own(path);

        uint64_t hash = HASH_START, size = 0;
        const auto share = [&](uint64_t done) { return float(double(done) / double(std::max<uint64_t>(file.size, 1)) / 2.0); };
        model::Result<void> written;
        const auto read = m_source.read(file, [&](std::string_view data) -> model::Result<void> {
            if (*m_import.stop)
                return written = cancelled();
            hash = hashOf(data, hash);
            size += data.size();
            report(item, share(std::min(size, file.size)));
            return written = (*writer)->append(data);
        });
        if (!written || !read)
            return std::unexpected(written ? read.error() : written.error());
        if (size != file.size)
            return error(model::ErrorCode::IoFailure, std::format("the source gave {} bytes of {} instead of {}", size,
                toUtf8(file.path), file.size));
        if (const auto finished = (*writer)->finish(m_disk->keepsDates(m_folder) ? file.times : FileTimes()); !finished)
            return std::unexpected(finished.error());
        writer->reset();

        const auto compared = isSame(file, path, hash, [&, done = uint64_t(0)](uint64_t bytes) mutable {
            report(item, 0.5f + share(done += bytes));
            return !*m_import.stop;
        });
        if (!compared)
            return std::unexpected(compared.error());
        copy.hash = toHex(hash);
        return look(std::move(copy), *compared);
    }

    /// True when the copy was compared with the original itself, false when only with what the source has sent.
    model::Result<bool> isSame(const SourceFile & file, const fs::path & copy, uint64_t hash, const CopyProgress & progress)
    {
        const auto different = [&] {
            return error(model::ErrorCode::IoFailure, std::format("the copy of {} was not the same as the original", toUtf8(file.path)));
        };
        const auto same = m_source.isSame(file, copy, progress);
        if (same)
            return *same ? model::Result<bool>(true) : different();
        if (same.error().code != model::ErrorCode::Unsupported)
            return same;
        uint64_t copy_hash = HASH_START, size = 0;
        const auto read = m_disk->stream(copy, true, [&](std::string_view data) -> model::Result<void> {
            copy_hash = hashOf(data, copy_hash);
            size += data.size();
            return progress(data.size()) ? model::Result<void>() : cancelled();
        });
        if (!read)
            return std::unexpected(read.error());
        return copy_hash == hash && size == file.size ? model::Result<bool>(false) : different();
    }

    /// A photo that cannot be opened was perhaps damaged on its way, unless the original is known to be the same.
    model::Result<FinishedCopy> look(FinishedCopy copy, bool is_same_as_original)
    {
        if (copy.file->is_video)
            return copy;
        const fs::path name = copy.file->file.path.filename();
        auto data = readPhotoData(*m_import.services.source, copy.temporary.path(), copy.file->is_raw);
        if (data)
            copy.data = std::move(*data);
        else if (is_same_as_original)
            copy.note = "it was copied without a change, but PixelLight cannot read it as a photo: " + data.error().message;
        else if (copy.file->is_raw && !isPhotoName(name))
            copy.note = "PixelLight does not know this kind of raw file";
        else
            return error(model::ErrorCode::Corrupt, std::format("{} arrived, but cannot be read as a photo: {}", toUtf8(name),
                data.error().message));
        return copy;
    }

    /// The day comes from the photo itself, the one of the raw file first.
    model::Result<fs::path> makeFolder(const std::vector<FinishedCopy *> & copies)
    {
        std::optional<std::chrono::local_seconds> time;
        for (const FinishedCopy * copy : copies)
            time = copy->data.time ? copy->data.time : time;
        for (const FinishedCopy * copy : copies)
            time = time ? time : copy->file->file.time;
        if (!time)
            return error(model::ErrorCode::InvalidValue, "nobody knows on which day the photo was taken");
        const auto folder = findFolderOf(*m_disk, m_folder, m_import.options.target.format,
            std::chrono::year_month_day(std::chrono::floor<std::chrono::days>(*time)));
        if (!folder)
            return folder;
        if (const auto made = m_disk->createFolders(*folder); !made)
            return std::unexpected(made.error());
        const auto root = m_disk->realPath(m_folder), real = m_disk->realPath(*folder);
        if (!root || !real)
            return std::unexpected(root ? real.error() : root.error());
        if (!isInside(*root, *real))
            return error(model::ErrorCode::Unsupported, toUtf8(*folder) + " is only a link to another place");
        return *real;
    }

    struct Place
    {
        fs::path file;
        bool is_there = false; /// with the same content
    };

    model::Result<std::vector<Place>> findPlaces(const ImportPhoto & photo, const std::vector<FinishedCopy *> & copies,
        const fs::path & folder)
    {
        const bool has_raw = std::ranges::any_of(photo.files, &ImportPhoto::File::is_raw);
        fs::path jpeg_folder = folder;
        if (has_raw && m_import.options.jpegs_in_subfolder)
        {
            const auto subfolder = findJpegSubfolder(*m_disk, folder);
            if (!subfolder)
                return std::unexpected(subfolder.error());
            jpeg_folder = subfolder->empty() ? folder / JPEG_SUBFOLDER : *subfolder;
        }
        const auto names = m_disk->listFiles(folder);
        if (!names)
            return std::unexpected(names.error());
        for (size_t number = 1; number <= MOST_NAMES; ++number)
        {
            const auto newName = [&](const fs::path & name) {
                return number == 1 ? name : fs::path(name.stem()) += std::format(" ({})", number) + toUtf8(name.extension());
            };
            if (hasOtherRaw(photo, *names, newName))
                continue;
            std::vector<Place> places;
            for (const FinishedCopy * copy : copies)
            {
                const fs::path file = (copy->file->is_raw ? folder : jpeg_folder) / newName(copy->file->file.path.filename());
                const bool exists = m_disk->exists(file);
                if (exists && !isEqual(copy->temporary.path(), file))
                    break;
                places.push_back({file, exists});
            }
            if (places.size() == copies.size())
            {
                rememberOldCopies(copies, places);
                return places;
            }
        }
        return error(model::ErrorCode::AlreadyExists, "too many photos in the folder have this name");
    }

    /// Then the JPEG would be taken for the one of that photo.
    static bool hasOtherRaw(const ImportPhoto & photo, const std::vector<ListedFile> & names,
        const std::function<fs::path(const fs::path &)> & newName)
    {
        if (photo.files.front().is_video)
            return false;
        const auto stem = nameKey(newName(photo.files.front().file.path.filename()).stem());
        return std::ranges::any_of(names, [&](const ListedFile & there) {
            return !there.is_folder && isRawName(there.name) && nameKey(there.name.stem()) == stem &&
                std::ranges::none_of(photo.files, [&](const ImportPhoto::File & file) {
                    return file.file.size == there.size && nameKey(newName(file.file.path.filename())) == nameKey(there.name);
                });
        });
    }

    bool isEqual(const fs::path & copy, const fs::path & file)
    {
        const auto size = m_disk->size(copy);
        return size && m_disk->size(file) == *size && m_disk->countEqual(copy, file, [](uint64_t) { return true; }) == *size;
    }

    model::Result<JobResult> nameFile(FinishedCopy & copy, const Place & place)
    {
        if (!place.is_there)
        {
            if (const fs::path folder = place.file.parent_path(); isJpegSubfolder(folder.filename()))
            {
                static_cast<void>(m_disk->createFolder(folder));
                if (m_disk->realPath(folder) != folder)
                    return error(model::ErrorCode::Unsupported, toUtf8(folder) + " is missing or only a link to another place");
            }
            const auto renamed = m_disk->rename(copy.temporary.path(), place.file);
            // Some network drives report a failure for a move they have made.
            if (!renamed && (m_disk->exists(copy.temporary.path()) || m_disk->size(place.file) != copy.file->file.size))
                return std::unexpected(renamed.error());
            copy.temporary.release();
        }
        const SourceFile & file = copy.file->file;
        const ImportedFile entry{toUtf8(file.path.filename()), file.size, file.time ? file.time : copy.data.time, copy.data.camera,
            copy.hash};
        const auto stored = withoutExceptions([&] { return m_import.services.imported->add({&entry, 1}); });
        if (!stored)
            copy.note += (copy.note.empty() ? "" : ". ") + ("it could not be remembered as imported: " + stored.error().message);
        removeOldCopies(file.path.filename(), place.file);
        return JobResult{.file = place.file, .changed = !place.is_there, .was_there = place.is_there, .note = copy.note};
    }

    /// A crash can leave them in the folder of the day too, where a file moves in one step and gets its name in another.
    void rememberOldCopies(const std::vector<FinishedCopy *> & copies, const std::vector<Place> & places)
    {
        for (size_t i = 0; i < copies.size(); ++i)
        {
            const fs::path folder = places[i].file.parent_path(), name = copies[i]->file->file.path.filename();
            for (const fs::path & there : m_disk->fileNames(folder, name).value_or(std::vector<fs::path>()))
                if (isOldCopy(there, name))
                    m_old_files.push_back(folder / there);
        }
    }

    /// Those a crash has left, when they are the start of the same file.
    void removeOldCopies(const fs::path & name, const fs::path & file)
    {
        for (const fs::path & old : m_old_files)
            if (isOldCopy(old.filename(), name))
            {
                const auto size = m_disk->size(old);
                if (size && m_disk->countEqual(file, old, [](uint64_t) { return true; }) == *size)
                    static_cast<void>(m_disk->remove(old));
            }
    }

    Import & m_import;
    ImportSource & m_source;
    std::shared_ptr<FileSystem> m_disk;
    fs::path m_folder;
    std::vector<fs::path> m_old_files; /// perhaps left by a crash
    std::chrono::steady_clock::time_point m_next_report = {};
    std::optional<model::Error> m_source_is_gone = {};
};

model::Result<fs::path> checkTarget(FileSystem & disk, const ImportSource & source, const ImportTarget & target, uint64_t size)
{
    if (const auto checked = exampleOf(target.format); !checked)
        return std::unexpected(checked.error());
    const auto folder = disk.realPath(target.folder);
    if (!folder)
        return folder;
    if (const auto names = disk.folderNames(*folder); !names)
        return std::unexpected(names.error());
    if (!source.folder().empty())
    {
        const auto from = disk.realPath(source.folder());
        if (!from)
            return from;
        if (isInside(*from, *folder))
            return error(model::ErrorCode::InvalidValue, "the photos cannot be copied to a folder inside the one they come from");
    }
    const auto space = disk.freeSpace(*folder);
    if (!space)
        return std::unexpected(space.error());
    if (*space < size + SPARE_SPACE)
        return error(model::ErrorCode::IoFailure, std::format("there is not enough room in {}: the photos need {} MB, and {} MB are free",
            toUtf8(*folder), (size + SPARE_SPACE) >> 20, *space >> 20));
    return folder;
}

model::Result<uint64_t> startJob(Workspace & workspace, const std::shared_ptr<Import> & import)
{
    if (workspace.jobs().isRunning(JobKind::Import))
        return error(model::ErrorCode::Busy, "another import is running");
    std::vector<model::PhotoId> files;
    for (const ImportPhoto & photo : import->photos)
        for (const ImportPhoto::File & file : photo.files)
            if (file.is_wanted)
                files.push_back({file.file.path});
    const size_t count = files.size();
    const auto steps = std::make_shared<std::vector<JobStep>>();
    const uint64_t number = workspace.jobs().start(JobKind::Import, std::move(files), [steps](JobStep step) {
        if (step.startWriting())
            steps->push_back(std::move(step));
    }, {.at_once = std::max<size_t>(count, 1)});
    if (steps->size() != count || count == 0)
        return number;

    import->stop = steps->front().stopFlag();
    import->report = workspace.onMainThread<std::pair<size_t, float>>([steps](std::pair<size_t, float> progress) {
        (*steps)[progress.first].report(progress.second);
    });
    import->finish = workspace.onMainThread<std::pair<size_t, model::Result<JobResult>>>(
        [steps](std::pair<size_t, model::Result<JobResult>> result) { (*steps)[result.first].finish(std::move(result.second)); });
    startSourceWork(workspace.services(), {import->source, import->stop, [import](ImportSource & source) {
        static_cast<void>(withoutExceptions([&]() -> model::Result<void> {
            Importer(*import, source).run();
            return {};
        }));
    }, [import, count](const model::Error & problem) {
        const std::lock_guard lock(import->naming);
        import->is_given_up = true;
        for (size_t i = 0; i < count; ++i)
            import->finish({i, std::unexpected(problem)});
    }});
    return number;
}

/// Shared by the threads.
struct Reading
{
    std::vector<SourceFile> files;
    std::atomic<size_t> next = 0, done = 0, added = 0, unreadable = 0;
    std::mutex mutex;
    std::optional<model::Error> problem = {};
};

void readPhotos(const Services & services, Reading & reading, const std::atomic<bool> & stop, const std::function<void(float)> & report)
{
    const auto has_ended = [&] { return stop || reading.next >= reading.files.size(); };
    while (!has_ended())
    {
        std::vector<ImportedFile> entries;
        const size_t start = reading.next.fetch_add(ENTRIES_AT_ONCE), end = std::min(start + ENTRIES_AT_ONCE, reading.files.size());
        for (size_t i = start; i < end && !stop; ++i)
        {
            const SourceFile & file = reading.files[i];
            const bool is_video = isVideoName(file.path);
            const auto data = is_video ? model::Result<PhotoData>() : readPhotoData(*services.source, file.path, isRawName(file.path));
            reading.unreadable += !data;
            entries.push_back({toUtf8(file.path.filename()), file.size, data && data->time ? data->time : file.time,
                data ? data->camera : std::string(), {}, ImportOrigin::Collection});
        }
        const auto added = withoutExceptions([&] { return services.imported->add(entries); });
        if (!added)
        {
            const std::lock_guard lock(reading.mutex);
            reading.problem = added.error();
            reading.next = reading.files.size();
            return;
        }
        reading.added += *added;
        report(float(reading.done += entries.size()) / float(reading.files.size()));
    }
}

model::Result<JobResult> readCollection(const Services & services, ImportSource & source, const std::atomic<bool> & stop,
    const std::function<void(float)> & report)
{
    Reading reading;
    auto unread = source.list([&](SourceFile file) {
        if (isRawName(file.path) || isJpegName(file.path) || isVideoName(file.path))
            reading.files.push_back(std::move(file));
        return !stop;
    });
    if (stop)
        return cancelled();
    if (!unread)
        return std::unexpected(unread.error());
    {
        std::vector<std::jthread> threads;
        for (size_t i = 0; i < READING_THREADS; ++i)
            threads.emplace_back([&] { readPhotos(services, reading, stop, report); });
    }
    if (reading.problem)
        return std::unexpected(*reading.problem);
    if (stop)
        return cancelled();
    return JobResult{.collection = {reading.files.size(), reading.added, reading.unreadable, std::move(*unread)}};
}
}

void startImport(Workspace & workspace, std::shared_ptr<ImportSource> source, std::vector<ImportPhoto> photos, ImportOptions options,
    std::function<void(model::Result<uint64_t>)> done)
{
    const auto import = std::make_shared<Import>();
    import->source = std::move(source);
    import->photos = std::move(photos);
    import->options = std::move(options);
    const auto number = std::make_shared<uint64_t>();
    workspace.submit({}, [&workspace, import, number](Command & command) {
        if (!workspace.services().disk || !workspace.services().imported)
            return command.finish(error(model::ErrorCode::Unsupported, "this program cannot import photos"));
        import->services = forImport(workspace.services());
        const auto start = command.continueWith<model::Result<fs::path>>([&workspace, import, number](Command & command,
            const model::Result<fs::path> & folder) {
            if (!folder)
                return command.finish(std::unexpected(folder.error()));
            import->options.target.folder = *folder;
            const auto job = startJob(workspace, import);
            *number = job.value_or(0);
            command.finish(job.transform([](uint64_t) { return CommandResult(); }));
        });
        workspace.services().workers->run(WorkKind::Load, [import, start] {
            start(withoutExceptions([&] {
                uint64_t size = 0;
                for (const ImportPhoto & photo : import->photos)
                    for (const ImportPhoto::File & file : photo.files)
                        size += file.is_wanted ? file.file.size : 0;
                return checkTarget(*import->services.disk, *import->source, import->options.target, size);
            }));
        });
    }, [number, done = std::move(done)](const model::Result<CommandResult> & result) {
        if (done)
            done(result.transform([&](const CommandResult &) { return *number; }));
    });
}

model::Result<uint64_t> startReadingCollection(Workspace & workspace, fs::path folder)
{
    if (!workspace.services().disk || !workspace.services().imported)
        return error(model::ErrorCode::Unsupported, "this program cannot import photos");
    return workspace.jobs().start(JobKind::ReadCollection, {{folder}}, [&workspace, folder](JobStep step) {
        if (!step.startWriting())
            return;
        const std::shared_ptr<ImportSource> source = openFolderSource(workspace.services().disk, nullptr, folder);
        const auto finish = workspace.onMainThread<model::Result<JobResult>>(
            [step](model::Result<JobResult> result) mutable { step.finish(std::move(result)); });
        const auto report = workspace.onMainThread<float>([step](float progress) mutable { step.report(progress); });
        const auto stop = step.stopFlag();
        startSourceWork(workspace.services(), {source, stop, [services = forImport(workspace.services()), stop, finish, report](
            ImportSource & source) {
            finish(withoutExceptions([&] { return readCollection(services, source, *stop, report); }));
        }, [finish](const model::Error & problem) { finish(std::unexpected(problem)); }});
    });
}
}
