#include "core/file_changes.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <file_replacing.h>
#include <model/program_name.h>
#include "core/edit_files.h"
#include "drive_copy.h"
#include "exceptions.h"
#include "file_names.h"
#include "rename_steps.h"
#include <model/append.h>

namespace fs = std::filesystem;

namespace core
{
bool MovedFiles::isComplete() const
{
    return std::ranges::none_of(left, &LeftFile::failed);
}

namespace
{
std::unexpected<model::Error> error(model::ErrorCode code, std::string message)
{
    return std::unexpected(model::Error{code, std::move(message)});
}

fs::path operator+(fs::path path, const fs::path & text)
{
    return path += text;
}

/// The files beside a photo that belong to it, except its edit.
struct Companions
{
    std::vector<fs::path> files;
    std::vector<LeftFile> left;
};

/// Where the companions of a photo go.
struct NewPlaces
{
    std::vector<std::pair<fs::path, fs::path>> files;
    fs::path new_subfolder; /// must be made for the JPEG, or empty
};

const std::string UNREADABLE_EDIT = std::string(model::EDIT_ENDING) + ".corrupt";

bool startsWith(const fs::path & name, const fs::path & start)
{
    return isSameName(name.native().substr(0, start.native().size()), start);
}

model::Error withLeftCopies(model::Error problem, const std::vector<fs::path> & left)
{
    for (const fs::path & file : left)
        problem.message += std::format(". A copy was left at {}", toUtf8(file));
    return problem;
}

std::vector<LeftFile> uncertainEdits(const std::vector<fs::path> & files)
{
    std::vector<LeftFile> left;
    for (const fs::path & file : files)
        left.push_back({file, "this saved edit is perhaps of another photo that was in the same place before", true});
    return left;
}

const uint64_t SPARE_SPACE = 16 << 20;
const std::chrono::milliseconds BETWEEN_REPORTS{100};

/// Before the first photo goes to another drive, whether all have room there.
struct SpaceCheck
{
    std::set<model::PhotoId> photos;
    std::optional<model::Result<void>> result = {};
};

/// A photo on its way to another drive. Its files are there under temporary names.
struct DriveMove
{
    DriveMove(model::PhotoId from, model::PhotoId to, std::vector<std::pair<fs::path, fs::path>> others,
        std::shared_ptr<FileSystem> disk) :
        photo(std::move(from)), new_photo(std::move(to)), files(std::move(others)),
        copy(std::move(disk), new_photo.path.parent_path())
    {
    }

    model::PhotoId photo, new_photo;
    std::vector<std::pair<fs::path, fs::path>> files;
    DriveCopy copy;
};

/// How far a copy is, and whether it goes on.
struct Progress
{
    std::shared_ptr<const std::atomic<bool>> stop;
    std::function<void(float)> report;
};

/// The work with the files, on a worker.
class PhotoMover
{
public:
    explicit PhotoMover(const Services & services) :
        m_disk(services.disk), m_edits(services.files), m_pairs(services.disk, services.source, services.exports)
    {
    }

    model::Result<MovedFiles> move(const model::PhotoId & photo, const model::PhotoId & new_photo, LostEdits * lost_edits = nullptr);
    model::Result<RenamedFiles> rename(const RenameStep & step);
    /// The long part of a move to another drive, which changes nothing in the old place and does not touch the edit. Null when
    /// it is the same drive.
    model::Result<std::shared_ptr<DriveMove>> copyToDrive(const model::PhotoId & photo, const model::PhotoId & new_photo,
        SpaceCheck & space, const Progress & progress);
    model::Result<MovedFiles> finishDriveMove(DriveMove & move);
    model::Result<MovedFiles> recycle(const model::PhotoId & photo);
    model::Result<MovedFiles> moveJpeg(const fs::path & jpeg, const fs::path & subfolder);
private:
    model::Result<void> checkPhoto(const model::PhotoId & photo);
    model::Result<void> checkNewPlace(const model::PhotoId & new_photo);
    model::Result<void> checkFolder(const fs::path & folder);
    model::Result<void> checkSameDrive(const fs::path & file, const fs::path & folder);
    model::Result<void> checkSpace(uint64_t size, const fs::path & folder);
    model::Result<void> checkFree(const fs::path & file);
    model::Result<Companions> findCompanions(const model::PhotoId & photo);
    model::Result<NewPlaces> findPlaces(const std::vector<fs::path> & files, const model::PhotoId & photo,
        const model::PhotoId & new_photo);
    bool hasMoved(const fs::path & from, const fs::path & to);

    std::shared_ptr<FileSystem> m_disk;
    std::shared_ptr<EditFiles> m_edits;
    JpegPairs m_pairs;
};

model::Result<void> PhotoMover::checkPhoto(const model::PhotoId & photo)
{
    const auto real = m_disk->realPath(photo.path);
    if (!real)
        return std::unexpected(real.error());
    const bool is_jpeg = isJpegPhotoName(photo.path.filename());
    if (*real != photo.path || (!is_jpeg && !isPhotoName(photo.path.filename())))
        return error(model::ErrorCode::Unsupported, toUtf8(photo.path) + " is not a photo or only a link to one");
    return is_jpeg ? checkLoneJpeg(*m_disk, photo.path) : model::Result<void>();
}

/// A JPEG must not look like the one of another photo in its new place.
model::Result<void> PhotoMover::checkNewPlace(const model::PhotoId & new_photo)
{
    if (const auto checked = checkFolder(new_photo.path.parent_path()); !checked)
        return checked;
    if (!isJpegName(new_photo.path))
        return {};
    return checkLoneJpeg(*m_disk, new_photo.path).transform_error([](model::Error problem) {
        return problem.code != model::ErrorCode::InvalidValue ? problem :
            model::Error{model::ErrorCode::AlreadyExists, "in the new place, " + problem.message};
    });
}

model::Result<void> PhotoMover::checkFolder(const fs::path & folder)
{
    const auto real = m_disk->realPath(folder);
    if (!real)
        return std::unexpected(real.error());
    if (*real != folder)
        return error(model::ErrorCode::Unsupported, toUtf8(folder) + " is only a link to another folder");
    return {};
}

model::Result<void> PhotoMover::checkSameDrive(const fs::path & file, const fs::path & folder)
{
    const auto same_drive = m_disk->isSameDrive(file, folder);
    if (!same_drive)
        return std::unexpected(same_drive.error());
    if (!*same_drive)
        return error(model::ErrorCode::Unsupported, toUtf8(folder) + " is on another drive");
    return {};
}

model::Result<void> PhotoMover::checkSpace(uint64_t size, const fs::path & folder)
{
    const auto free = m_disk->freeSpace(folder);
    if (!free)
        return std::unexpected(free.error());
    if (*free < size + SPARE_SPACE)
        return error(model::ErrorCode::IoFailure, std::format("{} has not enough free space: {} MB are needed and {} MB free, "
            "so nothing was moved", toUtf8(folder), (size + SPARE_SPACE) / 1'000'000, *free / 1'000'000));
    return {};
}

model::Result<void> PhotoMover::checkFree(const fs::path & file)
{
    if (m_disk->exists(file))
        return error(model::ErrorCode::AlreadyExists, toUtf8(file) + " exists already, so nothing was moved");
    return {};
}

model::Result<Companions> PhotoMover::findCompanions(const model::PhotoId & photo)
{
    const fs::path folder = photo.path.parent_path(), own_name = photo.path.filename(), stem = photo.path.stem();
    auto names = m_disk->fileNames(folder, stem);
    if (!names)
        return std::unexpected(names.error());
    bringBackAll(*m_disk, folder, *names);
    const bool is_jpeg = isJpegName(own_name);
    const bool is_shared = std::ranges::any_of(*names, [&](const fs::path & name) {
        return name != own_name && (isRawName(name) || (is_jpeg && !isSameName(name.extension(), ".xmp"))) &&
            isSameName(name.stem(), stem);
    });
    Companions result;
    const auto pairs = is_jpeg ? std::vector<PairedJpeg>() : m_pairs.findWithTidied(photo, *names);
    if (!pairs)
        return std::unexpected(pairs.error());
    for (const PairedJpeg & pair : *pairs)
    {
        if (pair.doubt)
            result.left.push_back({pair.jpeg, std::format("it is perhaps not the JPEG of this photo: {}",
                describe(*pair.doubt))});
        else
            result.files.push_back(pair.jpeg);
    }
    for (const fs::path & name : *names)
    {
        if (startsWith(name, own_name + UNREADABLE_EDIT) || isSameName(name, nameOfOld(own_name)) ||
            isSameName(name, nameOfOld(own_name + model::EDIT_ENDING)))
            result.files.push_back(folder / name);
        else if (!isSameName(name.extension(), ".xmp"))
        {
            if (isSameName(name.stem(), own_name) && !isSameName(name, own_name))
                result.left.push_back({folder / name, "Phausis does not know this kind of file"});
        }
        else if (isSameName(name.stem(), own_name))
            result.files.push_back(folder / name);
        else if (isSameName(name.stem(), stem) && is_shared)
            result.left.push_back({folder / name, "another photo has the same name, so it can belong to that one"});
        else if (isSameName(name.stem(), stem))
            result.files.push_back(folder / name);
    }
    return result;
}

model::Result<NewPlaces> PhotoMover::findPlaces(const std::vector<fs::path> & files, const model::PhotoId & photo,
    const model::PhotoId & new_photo)
{
    const fs::path folder = photo.path.parent_path(), new_folder = new_photo.path.parent_path();
    NewPlaces result;
    fs::path subfolder;
    for (const fs::path & file : files)
    {
        if (file.parent_path() == new_folder && folder != new_folder) // a photo that moves to its tidied JPEG
            continue;
        if (file.parent_path() != folder && subfolder.empty())
        {
            auto found = findJpegSubfolder(*m_disk, new_folder);
            if (!found)
                return std::unexpected(found.error());
            subfolder = found->empty() ? new_folder / JPEG_SUBFOLDER : std::move(*found);
            if (found->empty())
                result.new_subfolder = subfolder;
        }
        const fs::path name = file.filename();
        const bool has_whole_name = startsWith(name, photo.path.filename() + ".");
        const fs::path start = has_whole_name ? photo.path.filename() : photo.path.stem();
        const fs::path new_start = has_whole_name ? new_photo.path.filename() : new_photo.path.stem();
        result.files.emplace_back(file, (file.parent_path() == folder ? new_folder : subfolder) /
            (new_start + name.native().substr(start.native().size())));
    }
    for (const fs::path & place : {new_photo.path, result.new_subfolder})
        if (const auto checked = place.empty() ? model::Result<void>() : checkFree(place); !checked)
            return std::unexpected(checked.error());
    for (const auto & [from, to] : result.files)
        if (const auto checked = checkFree(to); !checked)
            return std::unexpected(checked.error());
    return result;
}

/// Some network drives report a failure for a move they have made.
bool PhotoMover::hasMoved(const fs::path & from, const fs::path & to)
{
    return !m_disk->exists(from) && m_disk->exists(to);
}

model::Result<MovedFiles> PhotoMover::move(const model::PhotoId & photo, const model::PhotoId & new_photo, LostEdits * lost_edits)
{
    if (const auto checked = checkPhoto(photo); !checked)
        return std::unexpected(checked.error());
    if (const auto checked = checkNewPlace(new_photo); !checked)
        return std::unexpected(checked.error());
    if (const auto checked = checkSameDrive(photo.path, new_photo.path.parent_path()); !checked)
        return std::unexpected(checked.error());
    auto companions = findCompanions(photo);
    if (!companions)
        return std::unexpected(companions.error());

    const auto places = findPlaces(companions->files, photo, new_photo);
    if (!places)
        return std::unexpected(places.error());

    const auto copy = m_edits->copyForMove(photo, new_photo, lost_edits);
    if (!copy)
        return std::unexpected(copy.error());
    const auto moved = withoutExceptions([&] { return m_disk->rename(photo.path, new_photo.path); });
    if (!moved && !hasMoved(photo.path, new_photo.path))
    {
        if (const auto removed = m_edits->removeCopy(*copy); !removed)
            return error(moved.error().code, std::format("{}. A copy of its edit was left at {}", moved.error().message,
                toUtf8(copy->file)));
        return std::unexpected(moved.error());
    }

    MovedFiles result{new_photo.path, {}, std::move(companions->left)};
    model::append(result.left, uncertainEdits(copy->uncertain));
    if (!copy->file.empty())
        result.others.push_back(copy->file);
    const auto cleaned = withoutExceptions([&]() -> model::Result<void> {
        for (const fs::path & file : m_edits->removeOriginals(*copy))
            result.left.push_back({file, "the photo has a copy of this edit, but the old file could not be removed", true});
        return {};
    });
    if (!cleaned)
        for (const auto & original : copy->originals)
            result.left.push_back({original.file, cleaned.error().message, true});
    if (!places->new_subfolder.empty())
        static_cast<void>(withoutExceptions([&] { return m_disk->createFolder(places->new_subfolder); }));
    for (const auto & [from, to] : places->files)
    {
        const auto followed = withoutExceptions([&] { return m_disk->rename(from, to); });
        if (followed || hasMoved(from, to))
            result.others.push_back(to);
        else
            result.left.push_back({from, followed.error().message, true});
    }
    return result;
}

model::Result<RenamedFiles> PhotoMover::rename(const RenameStep & step)
{
    const auto stamp = m_disk->stamp(step.photo.path);
    if (!stamp)
        return std::unexpected(stamp.error());
    if (step.expected && (stamp->size != step.expected->size || stamp->time != step.expected->time))
        return error(model::ErrorCode::StaleRevision, toUtf8(step.photo.path) + " is another file now");
    if (!step.by_way_of)
        return move(step.photo, step.new_photo, step.lost_edits.get()).transform([&](MovedFiles && moved) {
            return RenamedFiles{std::move(moved), *stamp};
        });

    auto first = move(step.photo, *step.by_way_of, step.lost_edits.get());
    if (!first)
        return std::unexpected(first.error());
    auto second = move(*step.by_way_of, step.new_photo, step.lost_edits.get());
    if (!second)
    {
        if (move(*step.by_way_of, step.photo, step.lost_edits.get()))
            return std::unexpected(second.error());
        first->has_other_name = true;
        return RenamedFiles{std::move(*first), *stamp};
    }
    second->left.insert(second->left.begin(), first->left.begin(), first->left.end());
    return RenamedFiles{std::move(*second), *stamp};
}

model::Result<std::shared_ptr<DriveMove>> PhotoMover::copyToDrive(const model::PhotoId & photo,
    const model::PhotoId & new_photo, SpaceCheck & space, const Progress & progress)
{
    const fs::path folder = new_photo.path.parent_path();
    if (const auto checked = checkPhoto(photo); !checked)
        return std::unexpected(checked.error());
    if (const auto checked = checkNewPlace(new_photo); !checked)
        return std::unexpected(checked.error());
    const auto same_drive = m_disk->isSameDrive(photo.path, folder);
    if (!same_drive)
        return std::unexpected(same_drive.error());
    if (*same_drive)
        return nullptr;
    const auto companions = findCompanions(photo);
    if (!companions)
        return std::unexpected(companions.error());
    const auto places = findPlaces(companions->files, photo, new_photo);
    if (!places)
        return std::unexpected(places.error());
    if (const auto edit = m_edits->planMove(photo, new_photo); !edit)
        return std::unexpected(edit.error());

    if (!space.result)
    {
        uint64_t size = 0;
        for (const model::PhotoId & other : space.photos)
            if (!m_disk->isSameDrive(other.path, folder).value_or(true))
                size += m_disk->size(other.path).value_or(0);
        space.result = checkSpace(size, folder);
    }
    if (!*space.result)
        return std::unexpected(space.result->error());
    std::vector<std::pair<fs::path, fs::path>> files{{photo.path, new_photo.path}};
    model::append(files, places->files);
    uint64_t size = 0;
    for (const auto & [from, to] : files)
        size += m_disk->size(from).value_or(0);
    if (const auto checked = checkSpace(size, folder); !checked)
        return std::unexpected(checked.error());

    const auto move = std::make_shared<DriveMove>(photo, new_photo, places->files, m_disk);
    uint64_t done = 0;
    auto reported = std::chrono::steady_clock::now();
    const auto count = [&](uint64_t bytes) {
        done += bytes;
        if (const auto now = std::chrono::steady_clock::now(); now - reported >= BETWEEN_REPORTS)
        {
            reported = now;
            progress.report(std::min(1.0f, float(double(done) / double(std::max<uint64_t>(2 * size, 1)))));
        }
        return !*progress.stop;
    };
    for (const auto & [from, to] : files)
        if (const auto copied = withoutExceptions([&] { return move->copy.add(from, to, count); }); !copied)
            return std::unexpected(withLeftCopies(copied.error(), move->copy.undo()));
    return move;
}

model::Result<MovedFiles> PhotoMover::finishDriveMove(DriveMove & move)
{
    if (const auto checked = checkPhoto(move.photo); !checked)
        return std::unexpected(checked.error());
    if (const auto checked = checkNewPlace(move.new_photo); !checked)
        return std::unexpected(checked.error());
    auto companions = findCompanions(move.photo);
    if (!companions)
        return std::unexpected(companions.error());
    const auto places = findPlaces(companions->files, move.photo, move.new_photo);
    if (!places)
        return std::unexpected(places.error());
    if (places->files != move.files)
        return error(model::ErrorCode::Busy, "the files of the photo have changed while they were copied");
    auto edit = m_edits->planMove(move.photo, move.new_photo);
    if (!edit)
        return std::unexpected(edit.error());
    if (!edit->file.empty())
        if (const auto copied = move.copy.add(edit->originals.front().file, edit->file, [](uint64_t) { return true; }); !copied)
            return std::unexpected(copied.error());
    if (const auto named = move.copy.nameAll(places->new_subfolder); !named)
        return std::unexpected(named.error());

    MovedFiles result{move.new_photo.path, {}, move.copy.removeOriginals()};
    result.is_copy = std::ranges::contains(result.left, move.photo.path, &LeftFile::file);
    if (!edit->file.empty())
        result.others.push_back(edit->file);
    for (const auto & [from, to] : move.files)
        result.others.push_back(to);
    static_cast<void>(withoutExceptions([&]() -> model::Result<void> {
        if (!result.is_copy && !edit->originals.empty())
        {
            edit->originals.erase(edit->originals.begin());
            for (const fs::path & file : m_edits->removeOriginals(*edit))
                result.left.push_back({file, "an older version of the edit, which could not be removed", true});
        }
        model::append(result.left, companions->left);
        model::append(result.left, uncertainEdits(edit->uncertain));
        for (const fs::path & file : move.copy.removeOldCopies())
            result.left.push_back({file, "an unfinished copy from an earlier time"});
        return {};
    }));
    return result;
}

model::Result<MovedFiles> PhotoMover::recycle(const model::PhotoId & photo)
{
    if (const auto checked = checkPhoto(photo); !checked)
        return std::unexpected(checked.error());
    auto companions = findCompanions(photo);
    if (!companions)
        return std::unexpected(companions.error());
    const auto edits = m_edits->filesOf(photo);
    if (!edits)
        return std::unexpected(edits.error());
    std::vector<fs::path> files{photo.path};
    model::append(files, edits->files);
    model::append(files, companions->files);
    for (const fs::path & file : files)
        if (const auto possible = m_disk->canRecycle(file); !possible)
            return std::unexpected(possible.error());

    MovedFiles result{{}, {}, std::move(companions->left)};
    model::append(result.left, uncertainEdits(edits->uncertain));
    for (const fs::path & file : files)
    {
        const auto second_name = withoutExceptions([&] { return m_disk->recycle(file); });
        if (!second_name && file == photo.path)
            return std::unexpected(second_name.error());
        if (!second_name)
        {
            result.left.push_back({file, second_name.error().message, true});
            continue;
        }
        if (file != photo.path)
            result.others.push_back(file);
        if (!second_name->empty())
            result.left.push_back({*second_name, "the file is in the recycle bin, but this second name of it could not be "
                "removed", true});
    }
    return result;
}

model::Result<MovedFiles> PhotoMover::moveJpeg(const fs::path & jpeg, const fs::path & subfolder)
{
    const auto pair = m_pairs.check(jpeg);
    if (!pair)
        return std::unexpected(pair.error());
    if (pair->doubt)
        return error(model::ErrorCode::InvalidValue, std::format("{} stays where it is, because {}", toUtf8(jpeg),
            describe(*pair->doubt)));
    const fs::path folder = jpeg.parent_path() / subfolder, target = folder / jpeg.filename();
    if (const auto created = m_disk->exists(folder) ? model::Result<void>() : m_disk->createFolders(folder); !created)
        return std::unexpected(created.error());
    if (const auto checked = checkFolder(folder); !checked)
        return std::unexpected(checked.error());
    if (const auto checked = checkSameDrive(jpeg, folder); !checked)
        return std::unexpected(checked.error());
    if (const auto checked = checkFree(target); !checked)
        return std::unexpected(checked.error());
    if (const auto moved = m_disk->rename(jpeg, target); !moved && !hasMoved(jpeg, target))
        return std::unexpected(moved.error());
    return MovedFiles{target};
}

model::Result<void> checkServices(const Services & services)
{
    if (!services.disk)
        return error(model::ErrorCode::Unsupported, "this program cannot move files");
    return {};
}

/// The error arrives as from every other command.
void refuse(Workspace & workspace, model::Error problem, FilesMoved done)
{
    workspace.submit({}, [problem = std::move(problem)](Command & command) { command.finish(std::unexpected(problem)); },
        [done = std::move(done)](const model::Result<CommandResult> & result) {
            if (done)
                done(std::unexpected(result.error()));
        });
}

model::Error hasNameAlready(const model::PhotoId & photo)
{
    return {model::ErrorCode::AlreadyExists, std::format("{} has this place and name already, at most with other upper and "
        "lower case", toUtf8(photo.path))};
}

void movePhoto(Workspace & workspace, const model::PhotoId & photo, const model::PhotoId & new_photo, FilesMoved done)
{
    if (isSameName(photo.path, new_photo.path))
        return refuse(workspace, hasNameAlready(photo), std::move(done));
    workspace.submitMove(photo, new_photo, [mover = std::make_shared<PhotoMover>(workspace.services()), photo, new_photo] {
        return mover->move(photo, new_photo);
    }, std::move(done));
}

template <typename Move>
uint64_t startJob(Workspace & workspace, JobKind kind, const std::vector<model::PhotoId> & photos, Move move)
{
    std::set<model::PhotoId> known;
    std::vector<model::PhotoId> different;
    for (const model::PhotoId & photo : photos)
        if (known.insert(photo).second)
            different.push_back(photo);
    return workspace.jobs().start(kind, std::move(different), [move = std::move(move)](JobStep step) {
        if (!step.startWriting())
            return;
        move(step, [step](model::Result<MovedFiles> result) mutable {
            step.finish(std::move(result).transform([](MovedFiles && moved) {
                return JobResult{moved.photo, true, {}, std::move(moved)};
            }));
        });
    });
}

void giveUp(Workspace & workspace, const std::shared_ptr<DriveMove> & move, const model::Error & problem, const FilesMoved & done)
{
    workspace.services().workers->run(WorkKind::Save, [move, problem,
        finish = workspace.onMainThread<model::Error>([done](model::Error error) { done(std::unexpected(error)); })] {
        finish(withLeftCopies(problem, move->copy.undo()));
    });
}

void moveToDrive(Workspace & workspace, const std::shared_ptr<PhotoMover> & mover, const std::shared_ptr<DriveMove> & move,
    FilesMoved done)
{
    workspace.submitMove(move->photo, move->new_photo, [mover, move] { return mover->finishDriveMove(*move); },
        [&workspace, move, done = std::move(done)](model::Result<MovedFiles> result) {
            if (result)
                return done(std::move(result));
            giveUp(workspace, move, result.error(), done);
        });
}

void moveInJob(Workspace & workspace, JobStep step, const model::PhotoId & new_photo, const std::shared_ptr<SpaceCheck> & space,
    FilesMoved done)
{
    if (isSameName(step.photo().path, new_photo.path))
        return movePhoto(workspace, step.photo(), new_photo, std::move(done));
    const auto mover = std::make_shared<PhotoMover>(workspace.services());
    const Progress progress{step.stopFlag(), workspace.onMainThread<float>([step](float part) mutable { step.report(part); })};
    using Copied = model::Result<std::shared_ptr<DriveMove>>;
    workspace.services().workers->run(WorkKind::Load, [mover, photo = step.photo(), new_photo, space, progress,
        resume = workspace.onMainThread<Copied>([&workspace, step, mover, new_photo, done](Copied copied) {
            if (!copied)
                return done(std::unexpected(copied.error()));
            const model::Error cancelled{model::ErrorCode::Cancelled, "the job was cancelled"};
            if (!step.isWanted())
                return *copied ? giveUp(workspace, *copied, cancelled, done) : done(std::unexpected(cancelled));
            if (*copied)
                return moveToDrive(workspace, mover, *copied, done);
            movePhoto(workspace, step.photo(), new_photo, done);
        })] { resume(withoutExceptions([&] { return mover->copyToDrive(photo, new_photo, *space, progress); })); });
}

struct PairSearch
{
    std::deque<fs::path> folders;
    bool with_subfolders = false;
    JpegPairs pairs;
    std::shared_ptr<FileSystem> disk;
    PairedJpegs result = {};
};

struct FoundInFolder
{
    std::vector<PairedJpeg> pairs;
    std::vector<fs::path> subfolders;
};

model::Result<FoundInFolder> searchFolder(PairSearch & search, const fs::path & folder)
{
    auto pairs = search.pairs.find(folder);
    if (!pairs)
        return std::unexpected(pairs.error());
    FoundInFolder found{std::move(*pairs)};
    if (!search.with_subfolders)
        return found;
    const auto names = search.disk->folderNames(folder);
    if (!names)
        return std::unexpected(names.error());
    for (const fs::path & name : *names)
        if (!name.native().starts_with('$')) // the recycle bin and other folders of Windows
            found.subfolders.push_back(folder / name);
    std::ranges::sort(found.subfolders);
    return found;
}

/// One folder at a time, so that the worker can do other work in between and closing does not wait for the end.
void searchNext(Workspace & workspace, Command & command, const std::shared_ptr<PairSearch> & search, bool is_first)
{
    if (search->folders.empty())
        return command.finish(CommandResult());
    const fs::path folder = std::move(search->folders.front());
    search->folders.pop_front();
    using Found = model::Result<FoundInFolder>;
    workspace.services().workers->run(WorkKind::Load, [search, folder, resume = command.continueWith<Found>(
        [&workspace, search, folder, is_first](Command & command, Found found) {
            if (!found && is_first)
                return command.finish(std::unexpected(found.error()));
            if (!found)
                search->result.unread_folders.push_back(folder);
            else
            {
                std::ranges::move(found->pairs, std::back_inserter(search->result.pairs));
                search->folders.insert(search->folders.begin(), found->subfolders.begin(), found->subfolders.end());
            }
            searchNext(workspace, command, search, false);
        })] { resume(withoutExceptions([&] { return searchFolder(*search, folder); })); });
}

void listPairs(Workspace & workspace, std::deque<fs::path> folders, bool with_subfolders,
    std::function<void(model::Result<PairedJpegs>)> done)
{
    const Services & services = workspace.services();
    const auto search = std::make_shared<PairSearch>(std::move(folders), with_subfolders,
        JpegPairs(services.disk, services.source, services.exports), services.disk);
    workspace.submit({}, [&workspace, search](Command & command) {
        if (const auto checked = checkServices(workspace.services()); !checked)
            return command.finish(std::unexpected(checked.error()));
        searchNext(workspace, command, search, true);
    }, [search, done = std::move(done)](const model::Result<CommandResult> & result) {
        if (done)
            done(result.transform([&](const CommandResult &) { return std::move(search->result); }));
    });
}
}

void renameFiles(Workspace & workspace, const RenameStep & step, std::function<void(model::Result<RenamedFiles>)> done)
{
    const auto stamp = std::make_shared<FileStamp>();
    workspace.submitMove(step.photo, step.new_photo,
        [mover = std::make_shared<PhotoMover>(workspace.services()), step, stamp] {
            return mover->rename(step).transform([&](RenamedFiles && renamed) {
                *stamp = renamed.stamp;
                return std::move(renamed.files);
            });
        }, [stamp, done = std::move(done)](model::Result<MovedFiles> result) {
            done(std::move(result).transform([&](MovedFiles && files) { return RenamedFiles{std::move(files), *stamp}; }));
        }, step.runs_while_closing);
}

void renamePhoto(Workspace & workspace, model::PhotoId photo, std::string name, FilesMoved done)
{
    const auto fail = [&](model::Error problem) { refuse(workspace, std::move(problem), std::move(done)); };
    if (const auto checked = checkServices(workspace.services()); !checked)
        return fail(checked.error());
    const fs::path extension = photo.path.extension();
    const auto new_name = checkedName(name, toUtf8(extension));
    if (!new_name)
        return fail(new_name.error());
    if (isSameName(fs::path(std::u8string(name.begin(), name.end())).extension(), extension))
        return fail({model::ErrorCode::InvalidValue, "give the new name without the extension"});
    const model::PhotoId new_photo{photo.path.parent_path() / *new_name};
    if (isSameName(photo.path, new_photo.path))
        return fail(hasNameAlready(photo));
    renameFiles(workspace, {.photo = photo, .new_photo = new_photo, .runs_while_closing = false},
        [gallery = workspace.services().gallery, photo, new_photo, done = std::move(done)](model::Result<RenamedFiles> renamed) {
            if (renamed)
            {
                const GroupId group = randomGroupId();
                gallery->begin(group);
                gallery->add(group, {new_photo, {}, NameChange{photo, new_photo, renamed->stamp}});
                renamed->files.group = group;
            }
            if (done)
                done(std::move(renamed).transform([](RenamedFiles && files) { return std::move(files.files); }));
        });
}

model::Result<uint64_t> startMoving(Workspace & workspace, std::vector<model::PhotoId> photos, fs::path folder)
{
    return checkServices(workspace.services()).transform([&] {
        const auto space = std::make_shared<SpaceCheck>(std::set(photos.begin(), photos.end()));
        return startJob(workspace, JobKind::Move, photos,
            [&workspace, folder = std::move(folder), space](const JobStep & step, FilesMoved done) {
                moveInJob(workspace, step, {folder / step.photo().path.filename()}, space, std::move(done));
            });
    });
}

model::Result<uint64_t> startRecycling(Workspace & workspace, std::vector<model::PhotoId> photos)
{
    return checkServices(workspace.services()).transform([&] {
        return startJob(workspace, JobKind::Recycle, photos, [&workspace](const JobStep & step, FilesMoved done) {
            const model::PhotoId photo = step.photo();
            workspace.submitMove(photo, std::nullopt, [mover = std::make_shared<PhotoMover>(workspace.services()), photo] {
                return mover->recycle(photo);
            }, std::move(done));
        });
    });
}

void listPairedJpegs(Workspace & workspace, fs::path folder, bool with_subfolders,
    std::function<void(model::Result<PairedJpegs>)> done)
{
    listPairs(workspace, {std::move(folder)}, with_subfolders, std::move(done));
}

void listPairedJpegs(Workspace & workspace, std::vector<fs::path> folders, std::function<void(model::Result<PairedJpegs>)> done)
{
    listPairs(workspace, std::deque<fs::path>(folders.begin(), folders.end()), false, std::move(done));
}

model::Result<uint64_t> startMovingJpegs(Workspace & workspace, std::vector<fs::path> jpegs, std::string subfolder)
{
    if (const auto checked = checkServices(workspace.services()); !checked)
        return std::unexpected(checked.error());
    const auto name = checkedName(subfolder);
    if (!name)
        return std::unexpected(name.error());
    std::vector<model::PhotoId> files;
    for (fs::path & jpeg : jpegs)
        files.push_back({std::move(jpeg)});
    return startJob(workspace, JobKind::MoveJpegs, files,
        [&workspace, name = *name, mover = std::make_shared<PhotoMover>(workspace.services())](const JobStep & step,
            FilesMoved done) {
            workspace.services().workers->run(WorkKind::Save, [mover, jpeg = step.photo().path, name,
                finish = workspace.onMainThread<model::Result<MovedFiles>>(std::move(done))] {
                finish(withoutExceptions([&] { return mover->moveJpeg(jpeg, name); }));
            });
        });
}
}
