#include <picked_trial.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <vector>
#include <unistd.h>
#include <catalog/imported_files.h>
#include <common/program.h>
#include <core/edit_files.h>
#include <core/file_saver.h>
#include <core/import_source.h>
#include <core/photo_import.h>
#include <core/workers.h>
#include <files.h>
#include <picked/picked_files.h>
#include <report.h>

namespace fs = std::filesystem;

namespace measure
{
namespace
{
using model::ErrorCode;

template <typename T>
bool isCode(const model::Result<T> & result, ErrorCode code)
{
    return !result && result.error().code == code;
}

std::set<std::string> names(core::FileSystem & disk, const fs::path & folder)
{
    std::set<std::string> result;
    for (const auto found = disk.fileNames(folder).value_or(std::vector<fs::path>()); const fs::path & name : found)
        result.insert(core::toUtf8(name));
    return result;
}

core::SavedEdit editWith(float exposure)
{
    const auto state = [](float value) {
        return std::make_shared<const model::EditState>(model::EditState{.profile = {"trial", 1}, .tone = {.exposure = value}});
    };
    return {{{state(0.0f), core::Operation::Original}, {state(exposure), model::ParamId::exposure}}, 1};
}

/// The exposure of the saved edit, or a word about what is there instead.
std::string exposureOf(core::EditFiles & edits, const model::PhotoId & photo)
{
    const auto loaded = edits.load(photo);
    return !loaded ? answer(loaded) : loaded->problem ? loaded->problem->message : !loaded->edit ? "no edit" :
        std::format("{}", loaded->edit->history.back().state->tone.exposure);
}

model::Result<core::SaveResult> saveEdit(core::EditFiles & edits, const model::PhotoId & photo, float exposure)
{
    const auto before = edits.load(photo);
    return before ? edits.save(photo, editWith(exposure), before->fingerprint, before->content) : std::unexpected(before.error());
}

model::Result<void> exportOver(std::shared_ptr<core::FileSystem> disk, const fs::path & file, const std::string & text)
{
    return model::saveWhole(core::saver(std::move(disk)), file, std::as_bytes(std::span(text)), model::ExistingFile::Replace);
}

const std::string OLD(100'000, 'o'), NEW(200'000, 'n');

/// Counts the changes of the disk, and one of them fails or ends the program.
class Steps : public picked::PickedFiles
{
public:
    enum class End
    {
        Fail,
        Kill,
        KillInTheMiddle
    };

    Steps(int step, End end) : m_step(step), m_end(end) {}

    int count() const { return m_count; }
    model::Result<void> write(const fs::path & file, std::string_view data) override
    {
        if (isDue())
        {
            if (m_end == End::KillInTheMiddle)
                static_cast<void>(PickedFiles::write(file, data.substr(0, data.size() / 2)));
            return stop();
        }
        return PickedFiles::write(file, data);
    }
    model::Result<void> rename(const fs::path & from, const fs::path & to) override
    {
        return isDue() ? stop() : PickedFiles::rename(from, to);
    }
    model::Result<void> remove(const fs::path & file) override
    {
        return isDue() ? stop() : PickedFiles::remove(file);
    }
    model::Result<std::unique_ptr<core::NewFile>> createFile(const fs::path & file) override
    {
        if (!isDue())
            return PickedFiles::createFile(file);
        if (m_end == End::KillInTheMiddle)
            if (const auto part = PickedFiles::createFile(file))
                static_cast<void>((*part)->append(std::string_view(NEW).substr(0, NEW.size() / 2)));
        return std::unexpected(stop().error());
    }
protected:
    bool isDue() { return m_count++ == m_step; }
    bool endsInTheMiddle() const { return m_end == End::KillInTheMiddle; }
    model::Result<void> stop()
    {
        if (m_end != End::Fail)
            ::kill(::getpid(), SIGKILL);
        return std::unexpected(model::Error{ErrorCode::IoFailure, "on purpose"});
    }

private:
    const int m_step;
    const End m_end;
    int m_count = 0;
};

/// The same for an import: also in the middle of a photo, and between the two steps of a move with another name.
class ImportSteps : public Steps
{
public:
    using Steps::Steps;

    model::Result<std::unique_ptr<core::NewFile>> createFile(const fs::path & file) override
    {
        if (isDue())
            return std::unexpected(stop().error());
        return PickedFiles::createFile(file).transform([&](std::unique_ptr<core::NewFile> && made) -> std::unique_ptr<core::NewFile> {
            return std::make_unique<Writer>(*this, std::move(made));
        });
    }
    model::Result<void> rename(const fs::path & from, const fs::path & to) override
    {
        if (!isDue())
            return PickedFiles::rename(from, to);
        if (endsInTheMiddle())
            static_cast<void>(PickedFiles::rename(from, to.parent_path() / from.filename()));
        return stop();
    }
    model::Result<void> createFolder(const fs::path & folder) override
    {
        return isDue() ? stop() : PickedFiles::createFolder(folder);
    }
private:
    class Writer : public core::NewFile
    {
    public:
        Writer(ImportSteps & steps, std::unique_ptr<core::NewFile> file) : m_steps(steps), m_file(std::move(file)) {}
        model::Result<void> append(std::string_view data) override
        {
            const bool is_second = ++m_pieces == 2;
            if (!is_second || !m_steps.isDue())
                return m_file->append(data);
            static_cast<void>(m_file->append(data.substr(0, data.size() / 2)));
            return m_steps.stop();
        }
        model::Result<void> rewriteStart(std::string_view data) override { return m_file->rewriteStart(data); }
        model::Result<void> finish(const core::FileTimes & times) override
        {
            return m_steps.isDue() ? m_steps.stop() : m_file->finish(times);
        }
    private:
        ImportSteps & m_steps;
        std::unique_ptr<core::NewFile> m_file;
        int m_pieces = 0;
    };
};

std::string contentOf(core::FileSystem & disk, const fs::path & file)
{
    return disk.read(file).value_or("unreadable " + core::toUtf8(file));
}

/// Everything below the folder by its name alone.
std::map<std::string, fs::path> filesBelow(core::FileSystem & disk, const fs::path & folder)
{
    std::map<std::string, fs::path> result;
    for (const auto found = disk.listFiles(folder).value_or(std::vector<core::ListedFile>()); const core::ListedFile & file : found)
        if (file.is_folder)
            result.merge(filesBelow(disk, folder / file.name));
        else
            result.emplace(core::toUtf8(file.name), folder / file.name);
    return result;
}

/// What was offered as new and what became of all files, or the first problem.
std::string importFrom(const std::shared_ptr<core::FileSystem> & disk, const fs::path & card, const fs::path & folder, const fs::path & entries)
{
    const auto photos = common::openPhotoFiles(disk);
    core::Workspace workspace({.source = photos, .files = std::make_shared<core::EditFiles>(disk, fs::path()),
        .workers = std::make_shared<core::WorkerThreads>(2), .disk = disk, .imported = catalog::openImportedFiles(entries)});
    const auto wait = [&](const auto & is_done) {
        while (!is_done())
        {
            workspace.runPending();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    const std::shared_ptr<core::ImportSource> source = core::openFolderSource(disk, photos, card);
    std::optional<model::Result<core::ImportList>> list;
    core::listImport(workspace, source, {folder}, nullptr, nullptr, [&](auto found) { list = std::move(found); });
    wait([&] { return list.has_value(); });
    if (!*list)
        return answer(*list);
    std::optional<model::Result<uint64_t>> job;
    core::startImport(workspace, source, core::choosePhotos(**list, {.again = true}), {{folder}, true}, [&](auto number) { job = number; });
    wait([&] { return job.has_value(); });
    if (!*job)
        return answer(*job);
    wait([&] { return workspace.jobs().find(**job)->isFinished(); });
    size_t copied = 0, there = 0;
    for (const core::JobItem & item : workspace.jobs().find(**job)->items)
    {
        if (!*item.result)
            return answer(*item.result);
        ++((*item.result)->was_there ? there : copied);
    }
    return std::format("{} new, {} copied, {} there", (*list)->counts.newFiles().chosen(core::PairChoice::Both).files, copied, there);
}

/// Every photo of the card is there and the same, and nothing else.
bool hasAll(core::FileSystem & disk, const fs::path & card, const fs::path & folder)
{
    const auto originals = filesBelow(disk, card), copies = filesBelow(disk, folder);
    return !originals.empty() && std::ranges::equal(originals, copies, [&](const auto & original, const auto & copy) {
        return original.first == copy.first && contentOf(disk, original.second) == contentOf(disk, copy.second);
    });
}

fs::path entriesOf(const fs::path & card)
{
    return card.parent_path() / "trial_imported.db";
}

void promises(picked::PickedFiles & disk, const fs::path & folder, const fs::path & own)
{
    const auto text = [&](const fs::path & name) { return disk.read(folder / name, 1000).value_or("nothing"); };
    const auto put = [&](const fs::path & name, std::string_view content) { return disk.write(folder / name, content); };
    check("write a new file", put("a.txt", "a").has_value() && text("a.txt") == "a", text("a.txt"));
    static_cast<void>(put("a.txt", "a longer text"));
    const auto shorter = put("a.txt", "short");
    check("write over it", text("a.txt") == "short" && names(disk, folder) == std::set<std::string>{"a.txt"}, answer(shorter));
    static_cast<void>(put("b.txt", "b"));
    const auto taken = disk.rename(folder / "a.txt", folder / "b.txt");
    check("a rename to a taken name", isCode(taken, ErrorCode::AlreadyExists) && text("a.txt") == "short" && text("b.txt") == "b" &&
        names(disk, folder).size() == 2, answer(taken));
    const auto created = disk.createFile(folder / "b.txt");
    check("a new file with a taken name", isCode(created, ErrorCode::AlreadyExists) && text("b.txt") == "b" && names(disk, folder).size() == 2, answer(created));
    for (const char * other : {"B.txt", "B.TXT"})
    {
        const auto capital = disk.rename(folder / "a.txt", folder / other);
        check("a taken name in capital letters loses nothing", text("a.txt") == "short" && text("b.txt") == "b", answer(capital));
    }
    const auto free = disk.rename(folder / "a.txt", folder / "c.txt");
    check("a rename to a free name", free && text("c.txt") == "short" && !disk.exists(folder / "a.txt"), answer(free));
    const auto from_nothing = disk.rename(folder / "none.txt", folder / "d.txt");
    check("a rename of a missing file", isCode(from_nothing, ErrorCode::NotFound), answer(from_nothing));
    check("nothing is found where nothing is", isCode(disk.read(folder / "none.txt", 10), ErrorCode::NotFound) &&
        isCode(disk.open(folder / "none" / "a.CR2"), ErrorCode::NotFound) && isCode(disk.open(folder / "b.txt" / "a.CR2"), ErrorCode::NotFound) &&
        isCode(disk.size(folder / "none.txt"), ErrorCode::NotFound) && isCode(disk.remove(folder / "none.txt"), ErrorCode::NotFound) &&
        isCode(disk.write(folder / "none" / "a.txt", "x"), ErrorCode::NotFound) && isCode(disk.listFiles(folder / "none"), ErrorCode::NotFound) &&
        isCode(disk.createFolder(folder / "none" / "x"), ErrorCode::NotFound) && isCode(disk.stamp(folder / "none.txt"), ErrorCode::NotFound),
        answer(disk.read(folder / "none.txt", 10)));
    const auto strange = put("a:b?.txt", "x");
    check("a name that Android changes is not left", !strange && names(disk, folder) == std::set<std::string>{"b.txt", "c.txt"}, answer(strange));
    const auto strange_name = disk.rename(folder / "b.txt", folder / "a:b?.txt");
    check("and not given", !strange_name && text("b.txt") == "b" && names(disk, folder).size() == 2, answer(strange_name));
    for (const char8_t * name : {u8"\u0151rs\u00e9g \U0001F4F7.txt", u8".hidden", u8"no ending", u8"two.dots.CR2.pixellight.json.tmp", u8"100% #1&2.txt"})
    {
        const auto written = put(name, "name");
        const auto renamed = disk.rename(folder / name, folder / (fs::path(name) += "2"));
        check("the name " + core::toUtf8(name), written && renamed && names(disk, folder).contains(core::toUtf8(fs::path(name) += "2")), answer(renamed));
    }

    const auto inside = disk.createFolders(folder / "one" / "two");
    check("folders", inside && disk.isFolder(folder / "one" / "two") && isCode(disk.createFolder(folder / "one"), ErrorCode::AlreadyExists), answer(inside));
    static_cast<void>(put("one/file.txt", "inside"));
    const auto removed = disk.remove(folder / "one");
    const auto emptied = disk.removeEmptyFolder(folder / "one");
    check("a folder is never deleted with its content", !removed && !emptied && text("one/file.txt") == "inside", answer(removed));
    check("a folder cannot be opened as a file", isCode(disk.open(folder / "one"), ErrorCode::Unsupported), answer(disk.open(folder / "one")));
    const auto moved = disk.rename(folder / "c.txt", folder / "one" / "c.txt");
    check("a move to another folder", moved && text("one/c.txt") == "short" && !disk.exists(folder / "c.txt"), answer(moved));
    static_cast<void>(put("c.txt", "second"));
    const auto refused = disk.rename(folder / "c.txt", folder / "one" / "c.txt");
    check("a move to a taken name", isCode(refused, ErrorCode::AlreadyExists) && text("one/c.txt") == "short" && text("c.txt") == "second", answer(refused));
    check("only folders are folders", disk.folderNames(folder).value_or(std::vector<fs::path>()) == std::vector<fs::path>{"one"}, "looked");
    check("names with a start", disk.fileNames(folder, "NO E").value_or(std::vector<fs::path>()) == std::vector<fs::path>{"no ending2"}, "looked");
    const auto times = disk.listFiles(folder);
    check("lists and questions give the same time", times && std::ranges::all_of(*times, [&](const core::ListedFile & file) {
        return file.is_folder || (disk.modified(folder / file.name).value_or(0) == file.times.modified.value_or(1) && disk.size(folder / file.name) == file.size);
    }), answer(times));
    {
        auto file = disk.createFile(folder / "start.tif");
        check("the start is written again", file && (*file)->append("????end") && (*file)->rewriteStart("head") && (*file)->finish({}) &&
            text("start.tif") == "headend", text("start.tif"));
    }
    static_cast<void>(core::DiskFileSystem().write(own / "copy.CR2", OLD));
    const auto copied = disk.copy(own / "copy.CR2", folder / "copy.CR2", [](uint64_t) { return true; });
    check("a copy cannot get its time, so it is refused", isCode(copied, ErrorCode::AccessDenied) && !disk.keepsDates(folder) && disk.keepsDates(own) &&
        disk.exists(own / "copy.CR2") && !disk.exists(folder / "copy.CR2"), answer(copied));
    static_cast<void>(put("d.txt", "both"));
    const auto both = disk.rename(folder / "d.txt", folder / "one" / "e.txt");
    check("a move with another name", both && text("one/e.txt") == "both" && !disk.exists(folder / "d.txt") && !disk.exists(folder / "one" / "d.txt"), answer(both));
    static_cast<void>(put("d.txt", "third"));
    const auto wrong_name = disk.rename(folder / "d.txt", folder / "one" / "a:b?.txt");
    check("a move with a name that Android changes is taken back", !wrong_name && text("d.txt") == "third" && names(disk, folder / "one") == std::set<std::string>{"c.txt", "e.txt", "file.txt", "two"}, answer(wrong_name));
    const auto taken_name = disk.rename(folder / "d.txt", folder / "one" / "e.txt");
    check("a move with a taken name", isCode(taken_name, ErrorCode::AlreadyExists) && text("d.txt") == "third" && text("one/e.txt") == "both", answer(taken_name));
    const auto space = disk.freeSpace(folder);
    check("free space", space && *space > 0, space ? std::to_string(*space >> 20) + " MB" : answer(space));
    const auto bin = disk.canRecycle(folder / "b.txt");
    check("no recycle bin", isCode(bin, ErrorCode::Unsupported), answer(bin));
    const auto elsewhere = disk.read("/picked/primary/never picked/a.txt", 10);
    check("a folder that was not picked", isCode(elsewhere, ErrorCode::AccessDenied), answer(elsewhere));
}

void threadsForOneName(picked::PickedFiles & disk, const fs::path & folder)
{
    constexpr int THREADS = 8, ROUNDS = 5;
    int wrong = 0;
    for (int round = 0; round < ROUNDS; ++round)
    {
        std::atomic<int> winners = 0;
        const fs::path target = folder / std::format("target {}.txt", round);
        {
            std::vector<std::jthread> threads;
            for (int i = 0; i < THREADS; ++i)
                threads.emplace_back([&, i] {
                    const fs::path own = folder / std::format("own {} {}.txt", round, i);
                    static_cast<void>(disk.write(own, std::to_string(i)));
                    winners += i % 2 ? disk.rename(own, target).has_value() : disk.createFile(target).has_value();
                });
        }
        wrong += winners != 1;
    }
    const auto found = names(disk, folder);
    check("threads that want one name", wrong == 0 && std::ranges::none_of(found, [](const std::string & name) { return name.contains("(1)"); }),
        std::format("{} of {} rounds wrong, {} files", wrong, ROUNDS, found.size()));
}

void failures(const fs::path & folder)
{
    const std::shared_ptr<core::FileSystem> plain = std::make_shared<picked::PickedFiles>();
    const model::PhotoId photo{folder / "fail.CR2"};
    const fs::path picture = folder / "fail.jpg";
    static_cast<void>(plain->write(photo.path, std::string(100'000, 'r')));
    core::EditFiles edits(plain, {});
    static_cast<void>(saveEdit(edits, photo, 1.0f));
    static_cast<void>(exportOver(plain, picture, OLD));
    const auto count = std::make_shared<Steps>(-1, Steps::End::Fail);
    core::EditFiles counted(count, {});
    static_cast<void>(saveEdit(counted, photo, 2.0f));
    int steps = count->count(), wrong = 0;
    for (int step = 0; step < steps; ++step)
    {
        const auto ready = saveEdit(edits, photo, 1.0f);
        const auto disk = std::make_shared<Steps>(step, Steps::End::Fail);
        core::EditFiles failing(disk, {});
        const auto saved = saveEdit(failing, photo, 2.0f);
        const std::string found = exposureOf(edits, photo);
        wrong += !ready || !(found == "2" || (!saved && found == "1"));
    }
    check("one step of saving an edit fails", wrong == 0 && steps > 3, std::format("{} steps, {} wrong", steps, wrong));
    static_cast<void>(exportOver(count, picture, NEW));
    steps = count->count() - steps;
    for (int step = 0; step < steps; ++step)
    {
        const auto ready = exportOver(plain, picture, OLD);
        const auto disk = std::make_shared<Steps>(step, Steps::End::Fail);
        const auto written = exportOver(disk, picture, NEW);
        const auto found = plain->read(picture);
        wrong += !ready || !(found == NEW || (!written && found == OLD));
    }
    check("one step of an export fails", wrong == 0 && steps > 3, std::format("{} steps, {} wrong", steps, wrong));
}
}

void pickedFiles(const fs::path & folder, const fs::path & own)
{
    const auto disk = std::make_shared<picked::PickedFiles>();
    const auto fresh = [&](const char * name) {
        const fs::path made = folder / std::format("{}_{}", name, std::chrono::steady_clock::now().time_since_epoch().count());
        check("make a folder", disk->createFolders(made).has_value(), core::toUtf8(made));
        return made;
    };
    static_cast<void>(disk->createFolders(own));
    promises(*disk, fresh("promises"), own);
    threadsForOneName(*disk, fresh("threads"));
    failures(fresh("failures"));
    filesWithoutReplacing(disk, folder, own);
}

void pickedKill(const fs::path & folder, int step, bool in_the_middle)
{
    const std::shared_ptr<core::FileSystem> plain = std::make_shared<picked::PickedFiles>();
    const model::PhotoId photo{folder / "kill.CR2"};
    static_cast<void>(plain->createFolders(folder));
    static_cast<void>(plain->write(photo.path, std::string(100'000, 'r')));
    core::EditFiles edits(plain, {});
    const auto edit = saveEdit(edits, photo, 1.0f);
    const auto picture = exportOver(plain, folder / "kill.jpg", OLD);
    check("before the kill", edit && picture, answer(edit));
    std::fflush(nullptr);
    const auto disk = std::make_shared<Steps>(step, in_the_middle ? Steps::End::KillInTheMiddle : Steps::End::Kill);
    core::EditFiles killed(disk, {});
    static_cast<void>(saveEdit(killed, photo, 2.0f));
    static_cast<void>(exportOver(disk, folder / "kill.jpg", NEW));
    report("  not killed, there are only {} steps", disk->count());
}

void pickedAfterKill(const fs::path & folder)
{
    const std::shared_ptr<core::FileSystem> disk = std::make_shared<picked::PickedFiles>();
    std::string left;
    for (const std::string & name : names(*disk, folder))
        left += name + " ";
    report("  left: {}", left);
    const model::PhotoId photo{folder / "kill.CR2"};
    core::EditFiles edits(disk, {});
    const std::string exposure = exposureOf(edits, photo);
    check("the edit is whole", exposure == "1" || exposure == "2", exposure);
    const auto saved = saveEdit(edits, photo, 3.0f);
    check("the next save works", saved && exposureOf(edits, photo) == "3", answer(saved));
    static_cast<void>(core::saver(disk)(folder / "kill.jpg", model::ExistingFile::Keep));
    const auto picture = disk->read(folder / "kill.jpg");
    check("the export is whole", picture == OLD || picture == NEW, picture ? std::to_string(picture->size()) + " bytes" : answer(picture));
    check("nothing old is left", std::ranges::none_of(names(*disk, folder), [](const std::string & name) {
        return name.ends_with(".pixellight-old") || name.ends_with(".json.tmp");
    }), "looked");
}

void pickedImport(const fs::path & card, const fs::path & folder, int step, bool in_the_middle)
{
    const auto disk = std::make_shared<ImportSteps>(step, in_the_middle ? Steps::End::KillInTheMiddle : Steps::End::Kill);
    static_cast<void>(picked::createFolder(folder));
    std::error_code ignored;
    fs::remove(entriesOf(card), ignored);
    Stopwatch watch;
    check("before the kill", true, "");
    std::fflush(nullptr);
    const std::string copied = importFrom(disk, card, folder, entriesOf(card));
    const double time = watch.lap();
    check("an import keeps all names", hasAll(*disk, card, folder), std::format("{} in {:.0f} ms, {} steps", copied, time, disk->count()));
    if (step >= 0)
        return report("  not killed, there are only {} steps", disk->count());
    fs::remove(entriesOf(card), ignored);
    const std::string again = importFrom(disk, card, folder, entriesOf(card));
    check("a second import without the record copies nothing", hasAll(*disk, card, folder) && again.contains(" 0 copied"), again);
}

void pickedImportOfOther(const fs::path & card, const fs::path & folder)
{
    const auto disk = std::make_shared<picked::PickedFiles>();
    const auto before = filesBelow(*disk, folder), originals = filesBelow(*disk, card);
    std::map<std::string, std::string> contents;
    for (const auto & [name, file] : before)
        contents[name] = contentOf(*disk, file);
    for (const bool is_second : {false, true})
    {
        std::error_code ignored;
        fs::remove(entriesOf(card), ignored);
        const std::string copied = importFrom(disk, card, folder, entriesOf(card));
        auto expected = contents;
        for (const auto & [name, file] : originals)
            expected[contents.contains(name) ? std::format("{} (2){}", fs::path(name).stem().string(), fs::path(name).extension().string()) : name] =
                contentOf(*disk, file);
        const auto now = filesBelow(*disk, folder);
        check(is_second ? "and nothing comes twice" : "other photos with taken names get a number", std::ranges::equal(expected, now,
            [&](const auto & wanted, const auto & found) { return wanted.first == found.first && wanted.second == contentOf(*disk, found.second); }), copied);
    }
}

void pickedImportAfterKill(const fs::path & card, const fs::path & folder)
{
    const auto disk = std::make_shared<picked::PickedFiles>();
    const auto originals = filesBelow(*disk, card);
    std::string left;
    bool is_whole = true;
    for (const auto & [name, file] : filesBelow(*disk, folder))
    {
        left += name + " ";
        if (!name.ends_with(".pixellight-copying"))
            is_whole = is_whole && originals.contains(name) && contentOf(*disk, file) == contentOf(*disk, originals.at(name));
    }
    report("  left: {}", left);
    check("no half photo has its name", is_whole, left);
    const std::string copied = importFrom(disk, card, folder, entriesOf(card));
    check("the next import brings the rest and leaves nothing old", hasAll(*disk, card, folder), copied);
}

void pickedTimes(const fs::path & folder, const fs::path & photo)
{
    Stopwatch watch;
    Series lists, gallery, questions, opening, reading, saving;
    size_t count = 0;
    for (int i = 0; i < 5; ++i)
    {
        const auto disk = std::make_shared<picked::PickedFiles>();
        core::EditFiles edits(disk, {});
        watch.lap();
        count = picked::list(folder).value().size();
        lists.add(watch.lap());
        static_cast<void>(edits.listPhotos(folder));
        gallery.add(watch.lap());
        static_cast<void>(disk->exists(photo));
        questions.add(watch.lap());
        const auto file = disk->open(photo).value();
        opening.add(watch.lap());
        std::vector<std::byte> data(file->size());
        static_cast<void>(file->read(0, data));
        reading.add(watch.lap());
        static_cast<void>(core::writeInOneStep(*disk, fs::path(photo) += ".trial", "edit"));
        saving.add(watch.lap());
        static_cast<void>(disk->remove(fs::path(photo) += ".trial"));
    }
    report("{} files", count);
    report("  one list          {}", lists.text());
    report("  as the gallery    {}", gallery.text());
    report("  is it there       {}", questions.text());
    report("  open a photo      {}", opening.text());
    report("  read all of it    {}", reading.text());
    report("  save safely       {}", saving.text());
}
}
