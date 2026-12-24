#include "core/photo_names.h"

#include <algorithm>
#include <format>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include "core/jpeg_pairs.h"
#include "exceptions.h"
#include "file_names.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
using Name = fs::path::string_type;

const size_t PHOTOS_AT_ONCE = 8;
const size_t THREADS = 2;
const std::string_view LONGEST_SUFFIX = " (99999)";

fs::path toPath(const std::string & text)
{
    return std::u8string(text.begin(), text.end());
}

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

std::string withSuffix(const std::string & name, size_t number)
{
    return number < 2 ? name : std::format("{} ({})", name, number);
}

/// The name before " (2)".
std::string_view withoutSuffix(std::string_view name)
{
    if (!name.ends_with(')'))
        return name;
    size_t start = name.size() - 1;
    while (start > 0 && isDigit(name[start - 1]))
        --start;
    const bool has_suffix = start < name.size() - 1 && start > 2 && name.substr(start - 2, 2) == " (";
    return has_suffix ? name.substr(0, start - 2) : name;
}

std::string_view lastNumber(std::string_view name)
{
    name = withoutSuffix(name);
    while (!name.empty() && !isDigit(name.back()))
        name.remove_suffix(1);
    size_t start = name.size();
    while (start > 0 && isDigit(name[start - 1]))
        --start;
    return name.substr(start);
}

std::string trimmed(const std::string & text)
{
    const size_t start = text.find_first_not_of(' ');
    return start == text.npos ? std::string() : text.substr(start, text.find_last_not_of(' ') + 1 - start);
}

using FilesOfFolder = std::pair<fs::path, std::vector<fs::path>>;

void addTaken(NameFacts & facts, const FilesOfFolder & folder)
{
    std::unordered_set<Name> own_files, own_names, raw_names;
    for (NameFacts::Photo & photo : facts.photos)
        if (photo.photo.path.parent_path() == folder.first)
        {
            own_files.insert(nameKey(photo.photo.path.filename()));
            own_names.insert(nameKey(photo.photo.path.stem()));
            if (!isJpegName(photo.photo.path))
                raw_names.insert(nameKey(photo.photo.path.stem()));
        }
    std::set<Name> & taken = facts.taken[folder.first];
    std::unordered_set<Name> there;
    for (const fs::path & file : folder.second)
    {
        const Name name = nameKey(file);
        there.insert(name);
        const bool goes_along = (isJpegName(file) && raw_names.contains(nameKey(file.stem()))) ||
            (isSameName(file.extension(), ".xmp") && own_names.contains(nameKey(file.stem())));
        std::vector<Name> starts;
        for (size_t dot = name.find('.', 1); dot != name.npos; dot = name.find('.', dot + 1))
            starts.push_back(name.substr(0, dot));
        if (!goes_along && !own_files.contains(name) &&
            std::ranges::none_of(starts, [&](const Name & start) { return own_files.contains(start); }))
            taken.insert(starts.begin(), starts.end());
    }
    for (NameFacts::Photo & photo : facts.photos)
        if (photo.photo.path.parent_path() == folder.first)
            photo.is_there = there.contains(nameKey(photo.photo.path.filename()));
}

FilesOfFolder listFolder(FileSystem & disk, const fs::path & folder)
{
    FilesOfFolder result{folder, disk.fileNames(folder).value_or(std::vector<fs::path>())};
    const auto subfolder = findJpegSubfolder(disk, folder);
    if (subfolder && !subfolder->empty())
        for (fs::path & name : disk.fileNames(*subfolder).value_or(std::vector<fs::path>()))
            if (isJpegName(name))
                result.second.push_back(std::move(name));
    if (isJpegSubfolder(folder.filename()))
        for (fs::path & name : disk.fileNames(folder.parent_path()).value_or(std::vector<fs::path>()))
            if (isRawName(name))
                result.second.push_back(std::move(name));
    return result;
}

/// Shared by the threads. Each of them works on other photos.
struct Reading
{
    NameFacts facts;
    Workers * workers = nullptr; /// not an owner: the last one must not be a worker, which would wait for itself
    std::shared_ptr<FileSystem> disk;
    std::shared_ptr<model::PhotoSource> source;
    std::shared_ptr<const std::atomic<bool>> stop;
    std::function<void(size_t)> report;
    std::function<void(bool)> finish;
    std::atomic<size_t> next = 0;
    std::atomic<size_t> done = 0;
    std::atomic<size_t> threads = THREADS;
};

/// A few photos at a time, so that the workers can do other work in between.
void readSome(const std::shared_ptr<Reading> & reading)
{
    std::vector<NameFacts::Photo> & photos = reading->facts.photos;
    const size_t start = reading->next.fetch_add(PHOTOS_AT_ONCE);
    if (start >= photos.size() || (reading->stop && *reading->stop))
    {
        if (reading->threads.fetch_sub(1) == 1)
            reading->finish(true);
        return;
    }
    const size_t end = std::min(photos.size(), start + PHOTOS_AT_ONCE);
    for (size_t i = start; i < end; ++i)
    {
        NameFacts::Photo & photo = photos[i];
        if (photo.capture_time || !photo.is_there)
            continue;
        const auto info = withoutExceptions([&] { return reading->source->readInfo(photo.photo); });
        photo.is_unreadable = !info;
        if (info && info->metadata.capture_time)
            photo.capture_time = info->metadata.capture_time->local;
    }
    reading->report(reading->done += end - start);
    reading->workers->run(WorkKind::Load, [reading] { readSome(reading); });
}

model::Result<void> readFolders(Reading & reading)
{
    std::set<fs::path> folders;
    for (const NameFacts::Photo & photo : reading.facts.photos)
        folders.insert(photo.photo.path.parent_path());
    for (const fs::path & folder : folders)
        addTaken(reading.facts, listFolder(*reading.disk, folder));
    return {};
}

/// The names without a suffix. With a problem the name is empty.
std::vector<std::string> wantedNames(const NameFacts & facts, const NamePattern & pattern, std::vector<PlannedName> & plan)
{
    const std::string place = trimmed(pattern.place);
    for (size_t i = 0; i < plan.size(); ++i)
    {
        const NameFacts::Photo & photo = facts.photos[i];
        if (!photo.is_there)
            plan[i].problem = NameProblem::NotFound;
        else if (pattern.has_date && !photo.capture_time)
            plan[i].problem = photo.is_unreadable ? NameProblem::Unreadable : NameProblem::NoCaptureTime;
        else if (pattern.number == NumberPart::Original && lastNumber(toUtf8(photo.photo.path.stem())).empty())
            plan[i].problem = NameProblem::NoNumber;
    }
    const int64_t count = std::ranges::count(plan, NameProblem::None, &PlannedName::problem);
    const size_t digits = std::to_string(pattern.first_number + std::max<int64_t>(count, 1) - 1).size();
    int64_t number = pattern.first_number;
    std::vector<std::string> names(plan.size());
    for (size_t i = 0; i < plan.size(); ++i)
    {
        if (plan[i].problem != NameProblem::None)
            continue;
        std::string & name = names[i];
        const auto add = [&](std::string_view part) {
            if (!name.empty() && !part.empty())
                name += '_';
            name += part;
        };
        if (pattern.has_date)
            add(std::format("{:%Y-%m-%d}", std::chrono::floor<std::chrono::days>(*facts.photos[i].capture_time)));
        add(place);
        if (pattern.number == NumberPart::Original)
            add(lastNumber(toUtf8(plan[i].photo.path.stem())));
        if (pattern.number == NumberPart::Counter)
            add(std::format("{:0{}}", number++, digits));
        if (!checkedName(name, std::string(LONGEST_SUFFIX) + toUtf8(plan[i].photo.path.extension())))
            plan[i].problem = NameProblem::NotAllowed;
        if (plan[i].problem != NameProblem::None)
            name.clear();
    }
    return names;
}

/// Gives each name only once.
class NameChooser
{
public:
    explicit NameChooser(const NameFacts & facts) : m_facts(facts) {}

    void use(const fs::path & folder, const std::string & name)
    {
        m_used[folder].insert(nameKey(toPath(name)));
    }
    bool isUsed(const fs::path & folder, const std::string & name)
    {
        return m_used[folder].contains(nameKey(toPath(name)));
    }
    bool isFree(const fs::path & folder, const std::string & name, const std::string & own_name)
    {
        const Name key = nameKey(toPath(name));
        const auto taken = m_facts.taken.find(folder);
        const bool is_taken = taken != m_facts.taken.end() && taken->second.contains(key) && key != nameKey(toPath(own_name));
        return !is_taken && !m_used[folder].contains(key);
    }
    std::string choose(const fs::path & folder, const std::string & name, const std::string & own_name)
    {
        size_t & number = m_last_number[folder][nameKey(toPath(name))];
        do
            ++number;
        while (!isFree(folder, withSuffix(name, number), own_name));
        std::string chosen = withSuffix(name, number);
        use(folder, chosen);
        return chosen;
    }
private:
    const NameFacts & m_facts;
    std::map<fs::path, std::unordered_set<Name>> m_used;
    std::map<fs::path, std::unordered_map<Name, size_t>> m_last_number;
};
}

bool PlannedName::isChange() const
{
    return problem == NameProblem::None && photo != new_photo;
}

std::string describe(NameProblem problem)
{
    switch (problem)
    {
    case NameProblem::None: return {};
    case NameProblem::NotFound: return "the file does not exist";
    case NameProblem::Unreadable: return "the photo cannot be read, so its capture time is not known";
    case NameProblem::NoCaptureTime: return "the photo does not say when it was taken";
    case NameProblem::NoNumber: return "its name has no number";
    case NameProblem::NotAllowed: return "the new name is too long, has characters that are not allowed, ends with a dot, or is "
        "used by the system";
    }
    std::unreachable();
}

void readNameFacts(Workspace & workspace, std::vector<PhotoToName> photos, bool with_times,
    std::shared_ptr<const std::atomic<bool>> stop, std::function<void(size_t)> progress,
    std::function<void(model::Result<NameFacts>)> done)
{
    const Services & services = workspace.services();
    const auto reading = std::make_shared<Reading>();
    reading->workers = services.workers.get();
    reading->disk = services.disk;
    reading->source = services.source;
    reading->stop = std::move(stop);
    reading->report = workspace.onMainThread<size_t>([progress = std::move(progress)](size_t count) {
        if (progress)
            progress(count);
    });
    std::set<model::PhotoId> known;
    for (PhotoToName & photo : photos)
        if (known.insert(photo.photo).second)
            reading->facts.photos.push_back({std::move(photo.photo), photo.capture_time});
    reading->facts.has_times = with_times;
    workspace.submit({}, [reading, with_times](Command & command) {
        if (!reading->disk)
            return command.finish(std::unexpected(model::Error{model::ErrorCode::Unsupported,
                "this program cannot rename files"}));
        reading->finish = command.continueWith<bool>([reading](Command & command, bool) {
            const bool is_stopped = reading->stop && *reading->stop;
            command.finish(is_stopped ? model::Result<CommandResult>(std::unexpected(model::Error{model::ErrorCode::Cancelled,
                "nobody needs the names any more"})) : CommandResult());
        });
        reading->workers->run(WorkKind::Load, [reading, with_times] {
            static_cast<void>(withoutExceptions([&] { return readFolders(*reading); }));
            if (!with_times)
                return reading->finish(true);
            for (size_t i = 0; i < THREADS; ++i)
                reading->workers->run(WorkKind::Load, [reading] { readSome(reading); });
        });
    }, [reading, done = std::move(done)](const model::Result<CommandResult> & result) {
        if (done)
            done(result.transform([&](const CommandResult &) { return std::move(reading->facts); }));
    });
}

model::Result<std::vector<PlannedName>> planNames(const NameFacts & facts, const NamePattern & pattern)
{
    if (!pattern.has_date && trimmed(pattern.place).empty() && pattern.number == NumberPart::None)
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue,
            "at least one part of the names is needed: the date, a place or a number"});
    std::vector<PlannedName> plan;
    for (const NameFacts::Photo & photo : facts.photos)
        plan.push_back({photo.photo, photo.photo});
    const std::vector<std::string> wanted = wantedNames(facts, pattern, plan);

    NameChooser chooser(facts);
    std::vector<bool> stays(plan.size());
    const auto keep = [&](size_t i) {
        stays[i] = true;
        chooser.use(plan[i].photo.path.parent_path(), toUtf8(plan[i].photo.path.stem()));
    };
    for (size_t i = 0; i < plan.size(); ++i)
        if (wanted[i].empty() || toUtf8(plan[i].photo.path.stem()) == wanted[i])
            keep(i);
    for (size_t i = 0; i < plan.size(); ++i)
    {
        const std::string name = toUtf8(plan[i].photo.path.stem());
        const fs::path folder = plan[i].photo.path.parent_path();
        if (!stays[i] && name != wanted[i] && withoutSuffix(name) == wanted[i] && !chooser.isUsed(folder, name) &&
            !chooser.isFree(folder, wanted[i], name))
        {
            keep(i);
            plan[i].has_suffix = true;
        }
    }
    for (size_t i = 0; i < plan.size(); ++i)
    {
        if (stays[i])
            continue;
        const fs::path & path = plan[i].photo.path;
        const std::string name = chooser.choose(path.parent_path(), wanted[i], toUtf8(path.stem()));
        plan[i].has_suffix = name != wanted[i];
        plan[i].new_photo.path = path.parent_path() / (toPath(name) += path.extension());
    }
    return plan;
}
}
