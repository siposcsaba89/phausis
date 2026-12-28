#include <files.h>

#include <atomic>
#include <chrono>
#include <fstream>
#include <initializer_list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#ifndef _WIN32
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#endif
#include <core/edit_files.h>
#include <core/export_files.h>
#include <core/file_saver.h>
#include <core/file_system.h>
#include <rawio/jpeg_files.h>
#include <report.h>

namespace fs = std::filesystem;

namespace measure
{
namespace
{
using model::ErrorCode;

class Trial
{
public:
    Trial(std::shared_ptr<core::FileSystem> disk, const fs::path & shared, const fs::path & own) :
        m_folder(shared / std::format("trial_{}", std::chrono::steady_clock::now().time_since_epoch().count())), m_own(own / m_folder.filename()),
        m_disk(std::move(disk))
    {
        static_cast<void>(m_disk->createFolders(m_folder / "other"));
        static_cast<void>(m_disk->createFolders(m_own));
    }
    ~Trial()
    {
        std::error_code error;
        fs::remove_all(m_folder, error);
        fs::remove_all(m_own, error);
    }

    void replacing()
    {
        const fs::path from = m_folder / "from.txt", to = m_folder / "to.txt";
        put(from, "new"), put(to, "old");
        const auto replaced = m_disk->replace(from, to);
        check("replace a file", !fs::exists(from) && get(to) == "new", answer(replaced));

        put(from, "new"), put(to, "old");
        const auto renamed = m_disk->rename(from, to);
        check("rename never replaces", get(from) == "new" && get(to) == "old" && isCode(renamed, ErrorCode::AlreadyExists), answer(renamed));

        const auto free = m_disk->rename(from, m_folder / "free.txt");
        check("rename to a free name", !fs::exists(from) && get(m_folder / "free.txt") == "new", answer(free));

        const auto case_only = m_disk->rename(m_folder / "free.txt", m_folder / "Free.txt");
        check("a rename only in upper and lower case loses nothing", get(m_folder / "Free.txt") == "new" || get(m_folder / "free.txt") == "new",
            answer(case_only));
        report("        upper and lower case are the same here: {}", fs::exists(m_folder / "FREE.TXT"));

        const auto new_file = core::writeNewFile(*m_disk, to, "newer");
        check("a new file never replaces", get(to) == "old" && isCode(new_file, ErrorCode::AlreadyExists), answer(new_file));

        const auto removed = m_disk->remove(to);
        check("remove", !fs::exists(to), answer(removed));
        check("no file is left over", names(m_folder).size() == 2, "looked");
    }

    void systemCalls()
    {
#ifndef _WIN32
        const auto name = [](int result) { return result == 0 ? std::string("works") : std::format("error {}", errno); };
        const fs::path from = m_folder / "call.txt", to = m_folder / "call2.txt";
        put(from, "x");
        report("        renameat2 without replacing {}", name(::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE)));
        put(from, "y");
        report("        and to a taken name {}", name(::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE)));
        report("        a hard link {}", name(::link(from.c_str(), (m_folder / "link.txt").c_str())));
#endif
    }

    void oneStep()
    {
        const fs::path file = m_folder / "step.txt";
        const std::string first(200'000, 'a'), second(300'000, 'b');
        put(file, first);
        std::atomic<bool> stop = false;
        std::atomic<int> reads = 0, missing = 0, broken = 0;
        std::jthread reader([&] {
            while (!stop)
            {
                const auto text = m_disk->read(file, SIZE_MAX);
                ++reads;
                missing += !text;
                broken += text && *text != first && *text != second;
            }
        });
        int failed = 0;
        for (int i = 0; i < 300; ++i)
            failed += !core::writeInOneStep(*m_disk, file, i % 2 ? first : second);
        stop = true;
        reader.join();
        check("300 replacements while another thread reads", failed == 0 && missing == 0 && broken == 0,
            std::format("{} failed, of {} reads {} found no file and {} a part of one", failed, reads.load(), missing.load(), broken.load()));
    }

    void exporting()
    {
        rawio::JpegFiles writer(core::saver(m_disk));
        const model::Image image{{64, 48}, model::OutputFormat::Rgb8, std::vector<std::byte>(64 * 48 * 3, std::byte(90))};
        const model::Image deep{{64, 48}, model::OutputFormat::Rgb16, std::vector<std::byte>(64 * 48 * 6, std::byte(90))};
        const fs::path file = m_folder / "picture.jpg";
        const auto fresh = writer.writeJpeg(image, file, {});
        check("write a new JPEG", sizeOf(file) > 0, answer(fresh));
        const auto tiff = writer.writeTiff(deep, m_folder / "picture.tif", {});
        check("write a new TIFF", m_disk->exists(m_folder / "picture.tif"), answer(tiff));
        put(file, "of the user");
        const auto taken = writer.writeJpeg(image, file, {});
        check("an export never replaces", get(file) == "of the user" && isCode(taken, ErrorCode::AlreadyExists), answer(taken));
        const auto wanted = writer.writeJpeg(image, file, {}, model::ExistingFile::Replace);
        check("an export replaces when asked", sizeOf(file) > 100, answer(wanted));

        put(file, "of the user");
        core::ExportFiles exports(m_disk, m_own / "exports.json");
        std::set<fs::path> keep;
        const auto numbered = exports.write(writer, image, model::JpegOptions{}, {m_folder, "picture", true}, keep);
        check("an export beside a foreign file gets a number", get(file) == "of the user" && m_disk->exists(m_folder / "picture (2).jpg"),
            numbered ? core::toUtf8(numbered->filename()) : answer(numbered));
        keep.clear();
        const auto again = exports.write(writer, image, model::JpegOptions{}, {m_folder, "picture", true}, keep);
        check("an own export is replaced", names(m_folder) == std::set<std::string>{"other", "picture.jpg", "picture (2).jpg", "picture.tif"},
            again ? core::toUtf8(again->filename()) : answer(again));
    }

    void edits()
    {
        const model::PhotoId photo{m_folder / "photo.CR2"}, moved{m_folder / "other" / "photo.CR2"};
        put(photo.path, std::string(100'000, 'r'));
        core::EditFiles edits(m_disk, m_own / "edits");
        const auto state = [](float exposure) {
            return std::make_shared<const model::EditState>(model::EditState{.profile = {"trial", 1}, .tone = {.exposure = exposure}});
        };
        core::SavedEdit edit{{{state(0.0f), core::Operation::Original}, {state(1.0f), model::ParamId::exposure}}, 1};
        const auto empty = edits.load(photo);
        const auto saved = edits.save(photo, edit, empty ? empty->fingerprint : std::nullopt, std::nullopt);
        check("an edit lies beside the photo", names(m_folder).contains("photo.CR2.pixellight.json"), answer(saved));
        const auto back = edits.load(photo);
        check("it is read again", back && back->edit && back->edit->history.back().state->tone.exposure == 1.0f, answer(back));
        edit.history.back().state = state(2.0f);
        const auto changed = edits.save(photo, edit, back ? back->fingerprint : std::nullopt, back ? back->content : std::nullopt);
        const auto newer = edits.load(photo);
        check("it is replaced", newer && newer->edit && newer->edit->history.back().state->tone.exposure == 2.0f, answer(changed));
        const auto copied = edits.copyForMove(photo, moved);
        check("a move gives it to the new place first", names(m_folder / "other").contains("photo.CR2.pixellight.json"), answer(copied));
        if (copied)
            check("then the old one goes", edits.removeOriginals(*copied).empty() && !names(m_folder).contains("photo.CR2.pixellight.json"), "done");
    }

    void copies()
    {
        const fs::path photo = m_folder / "copy.CR2", other = m_own / "copy.CR2";
        put(photo, std::string(5'000'000, 'c'));
        std::error_code no_path;
        fs::last_write_time(photo, fs::file_time_type::clock::now() - std::chrono::hours(1000), no_path);
        const int64_t time = m_disk->modified(photo).value();
        const auto same = m_disk->isSameDrive(photo, m_own);
        check("the private storage is another drive", same && !*same, same ? *same ? "the same" : "another" : answer(same));
        const auto across = m_disk->rename(photo, other);
        check("a rename to there loses nothing", m_disk->exists(photo) != m_disk->exists(other), answer(across));
        if (across)
            static_cast<void>(m_disk->rename(other, photo));
        const auto progress = [](uint64_t) { return true; };
        const auto copied = m_disk->copy(photo, other, progress);
        check("a copy has the content and the time", m_disk->exists(other) && get(other) == get(photo) && m_disk->modified(other).value_or(0) == time, answer(copied));
        const auto equal = m_disk->countEqual(photo, other, progress);
        check("it is compared", equal && *equal == 5'000'000, answer(equal));
        static_cast<void>(m_disk->remove(photo));
        const auto returned = m_disk->copy(other, photo, progress);
        check("and back again with its time", m_disk->exists(photo) && m_disk->modified(photo).value_or(0) == time, answer(returned));
        const auto taken = m_disk->copy(other, photo, progress);
        check("a copy never replaces", isCode(taken, ErrorCode::AlreadyExists), answer(taken));
    }

    void folders()
    {
        put(m_folder / "full" / "file.txt", "x");
        const auto full = m_disk->removeEmptyFolder(m_folder / "full");
        check("a folder with content stays", fs::exists(m_folder / "full" / "file.txt") && isCode(full, ErrorCode::NotEmpty), answer(full));
        static_cast<void>(m_disk->remove(m_folder / "full" / "file.txt"));
        const auto empty = m_disk->removeEmptyFolder(m_folder / "full");
        check("an empty one goes", !fs::exists(m_folder / "full"), answer(empty));
        const auto colon = m_disk->write(m_folder / "a:b?.txt", "x");
        report("        names with : and ? are {}", answer(colon));
        static_cast<void>(m_disk->remove(m_folder / "a:b?.txt"));
        const auto real = m_disk->realPath(m_folder);
        report("        the real path is {}", real ? core::toUtf8(*real) : answer(real));
        const auto space = m_disk->freeSpace(m_folder);
        report("        free space {}", space ? std::format("{:.0f} GB", double(*space) / 1e9) : answer(space));
        put(m_folder / "bin.CR2", "x");
        const auto bin = m_disk->recycle(m_folder / "bin.CR2");
        check("the recycle bin refuses and keeps the file", fs::exists(m_folder / "bin.CR2") && !bin, answer(bin));
    }
private:
    void put(const fs::path & file, const std::string & text)
    {
        static_cast<void>(m_disk->createFolders(file.parent_path()));
        static_cast<void>(m_disk->write(file, text));
    }

    std::string get(const fs::path & file)
    {
        return m_disk->read(file).value_or("");
    }

    uint64_t sizeOf(const fs::path & file)
    {
        return m_disk->size(file).value_or(0);
    }

    std::set<std::string> names(const fs::path & folder)
    {
        std::set<std::string> result;
        for (const auto names = m_disk->fileNames(folder).value_or(std::vector<fs::path>()); const fs::path & name : names)
            result.insert(core::toUtf8(name));
        return result;
    }

    template <typename T>
    static bool isCode(const model::Result<T> & result, ErrorCode code)
    {
        return !result && result.error().code == code;
    }

    const fs::path m_folder;
    const fs::path m_own;
    const std::shared_ptr<core::FileSystem> m_disk;
};
}

void tryParts(std::shared_ptr<core::FileSystem> disk, const fs::path & shared, const fs::path & own, std::initializer_list<void (Trial::*)()> parts)
{
    for (const auto part : parts)
    {
        try
        {
            Trial trial(disk, shared, own);
            (trial.*part)();
        }
        catch (const std::exception & error)
        {
            report("  WRONG stopped by {}", error.what());
        }
    }
}

void files(const fs::path & shared, const fs::path & own)
{
    report("files in {}, moved to {}", core::toUtf8(shared), core::toUtf8(own));
    tryParts(std::make_shared<core::DiskFileSystem>(), shared, own,
        {&Trial::systemCalls, &Trial::replacing, &Trial::oneStep, &Trial::exporting, &Trial::edits, &Trial::copies, &Trial::folders});
}

void filesWithoutReplacing(std::shared_ptr<core::FileSystem> disk, const fs::path & shared, const fs::path & own)
{
    tryParts(std::move(disk), shared, own, {&Trial::exporting, &Trial::edits});
}

void folder(int count, const fs::path & parent)
{
    const fs::path folder = parent / "many";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const auto disk = std::make_shared<core::DiskFileSystem>();
    Stopwatch watch;
    for (int i = 0; i < count; ++i)
        std::ofstream(folder / std::format("IMG_{:05}.CR2", i), std::ios::binary) << std::string(1000, char('a' + i % 26));
    report("folder {} with {} photos, made in {:.0f} ms", core::toUtf8(folder), count, watch.lap());
    core::EditFiles edits(disk, parent / "many_edits");
    Series names, data, photos;
    for (int i = 0; i < 20; ++i)
    {
        watch.lap();
        const bool complete = disk->fileNames(folder)->size() == size_t(count);
        names.add(watch.lap());
        const bool described = disk->listFiles(folder)->size() == size_t(count);
        data.add(watch.lap());
        const bool listed = edits.listPhotos(folder)->size() == size_t(count);
        photos.add(watch.lap());
        if (!complete || !described || !listed)
            report("  WRONG files are missing");
    }
    report("  names            {}", names.text());
    report("  names with data  {}", data.text());
    report("  as the gallery   {}", photos.text());
    fs::remove_all(folder);
    fs::remove_all(parent / "many_edits");
}

void watch(double seconds, const fs::path & folder)
{
    core::DiskFileSystem disk;
    const auto look = [&] {
        std::map<std::string, std::pair<uint64_t, int64_t>> found;
        if (const auto listed = disk.listFiles(folder))
            for (const core::ListedFile & file : *listed)
                found[core::toUtf8(file.name)] = {file.size, file.times.modified.value_or(0)};
        return found;
    };
    report("watch {}", core::toUtf8(folder));
    auto known = look();
    for (Stopwatch watch; seconds > 0; seconds -= watch.lap() / 1000)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        auto now = look();
        for (const auto & [name, data] : now)
            if (const auto old = known.find(name); old == known.end())
                report("  new: {}, {} bytes", name, data.first);
            else if (old->second != data)
                report("  changed: {}, {} bytes, time {} -> {}", name, data.first, old->second.second, data.second);
        for (const auto & [name, data] : known)
            if (!now.contains(name))
                report("  gone: {}", name);
        known = std::move(now);
    }
    report("watch ended");
}
}
