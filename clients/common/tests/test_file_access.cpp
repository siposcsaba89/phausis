#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <regex>
#include <string>
#include <string_view>
#include <vector>
#include <gtest/gtest.h>

namespace fs = std::filesystem;

namespace
{
constexpr std::string_view RULE = "A folder that the user picks on Android has no path, so photos, edits and exports are reached only through the "
    "core::FileSystem of the program: Services::disk, or StartOptions::files before there is a workspace. Files of the program itself, such as "
    "settings, logs and caches, may be used directly. Only for those add the file or a higher number to ALLOWED in test_file_access.cpp.";

struct Allowed
{
    std::string_view file;
    size_t uses;
};

constexpr size_t ANY = std::numeric_limits<size_t>::max();

const std::vector<Allowed> ALLOWED{
    // The file system itself
    {"submodules/core/include/core/file_system.h", ANY},
    {"submodules/core/src/file_system.cpp", ANY},
    {"submodules/core/src/recycle_bin_linux.cpp", ANY},
    {"submodules/core/src/recycle_bin_windows.cpp", ANY},
    // Each program makes one and gives it to common::Program
    {"clients/desktop/src/app/application.h", 1},
    {"clients/mcp/src/main.cpp", 1},
    // Files of the program and of the system
    {"clients/android/src/main.cpp", 1},
    {"clients/common/src/data_lock.cpp", 3},
    {"clients/common/src/problem_report.cpp", 1},
    {"clients/common/src/program.cpp", 1},
    {"clients/common/src/settings_store.cpp", 2},
    {"clients/desktop/src/app/help_tasks.cpp", 1},
    {"clients/desktop/src/app/resources.cpp", 6},
    {"clients/desktop/src/logic/look_credits.cpp", 2},
    {"clients/desktop/src/logic/texts.cpp", 2},
    {"clients/desktop/src/system/process_linux.cpp", 3},
    {"clients/desktop/src/system/screen_colours_windows.cpp", 1},
    {"clients/log/src/crash_linux.cpp", 2},
    {"clients/log/src/crash_windows.cpp", 1},
    {"clients/log/src/log.cpp", 1},
    {"clients/log/src/log_files.cpp", 6},
    {"submodules/catalog/src/cache_file.cpp", 2},
    {"submodules/catalog/src/database.cpp", 1},
    {"submodules/catalog/src/imported_files.cpp", 1},
    {"submodules/rawio/src/lens_list.cpp", 2},
    {"submodules/rawio/src/profile_files.cpp", 3},
    {"submodules/rawio/src/user_look_files.cpp", 5},
    // For the C interface and the example of rawdecode. PixelLight gives it a source of its own
    {"submodules/rawdecode/src/file_source.cpp", 1},
    // Step P4 of docs/two-layouts-plan.md: writing exports and pictures. One in run.cpp makes the file system of the command line
    {"clients/cli/src/run.cpp", 3},
    {"submodules/rawio/src/file_writer.cpp", 7},
    {"submodules/rawio/src/jpeg_files.cpp", 2},
    // Step P5: problem reports, the folder tree, watching, the file manager and cards
    {"clients/common/src/zip_file.cpp", 1},
    {"clients/common/src/zip_file.h", 1},
    {"clients/desktop/src/system/file_browser_windows.cpp", 1},
    {"clients/desktop/src/system/folder_watcher_linux.cpp", 4},
    {"clients/desktop/src/system/folder_watcher_windows.cpp", 1},
    {"clients/desktop/src/system/folders_linux.cpp", 4},
    {"clients/desktop/src/system/folders_windows.cpp", 1},
    {"submodules/core/src/import_places_linux.cpp", 8},
    {"submodules/core/src/import_places_windows.cpp", 1}};

/// Names that are common words count only behind fs:: or ::, because other classes have functions with these names.
const std::regex DIRECT_USE(
    R"(\b(?:fs|filesystem)::(?:exists|remove|remove_all|rename|copy|space|status|equivalent|permissions|canonical|file_size)\b)"
    R"(|\b(?:is_directory|is_regular_file|is_symlink|is_empty|hard_link_count|last_write_time|resize_file|symlink_status)\b|\bfile_size\s*\()"
    R"(|\b(?:weakly_canonical|read_symlink|copy_file|copy_symlink|create_\w*(?:directory|directories|symlink|hard_link))\b)"
    R"(|\b(?:recursive_)?directory_(?:iterator|entry)\b)"
    R"(|\bw?(?:i|o|if|of|)fstream\b|\bw?filebuf\b|\b_?w?fopen(?:_s|64)?\b|\b_wfsopen\b|\b_w?s?open(?:_s)?\b)"
    R"(|(?:^|[^\w>:])::(?:open|openat|creat|stat|lstat|fstatat|statvfs|access|rename|unlink|remove|mkdir|rmdir|link|symlink|opendir)\s*\()"
    R"(|\binotify_add_watch\b|\bopendir\b|\bsqlite3_open\w*)"
    R"(|\b(?:CreateFile|FindFirstFile|GetFileAttributes|SetFileAttributes|DeleteFile|MoveFile|CopyFile|ReplaceFile)(?:Ex|2)?[AW]?\b)"
    R"(|\b(?:CreateDirectory|RemoveDirectory)(?:Ex)?[AW]?\b|\bSHFileOperation[AW]?\b|\bSHCreateItemFromParsingName\b)"
    R"(|\bSDL_(?:IOFromFile|LoadFile|SaveFile|LoadBMP|GetPathInfo|EnumerateDirectory|GlobDirectory|CreateDirectory|RemovePath|RenamePath|CopyFile)\b)"
    R"(|\bDiskFileSystem\b)");

size_t usesIn(const std::string & line)
{
    const size_t start = line.find_first_not_of(" \t");
    if (start == line.npos || line.compare(start, 2, "//") == 0 || line.compare(start, 8, "#include") == 0)
        return 0;
    return size_t(std::distance(std::sregex_iterator(line.begin(), line.end(), DIRECT_USE), std::sregex_iterator()));
}

struct Uses
{
    size_t count = 0;
    std::string lines;
};

bool isSource(const fs::path & file)
{
    return file.extension() == ".cpp" || file.extension() == ".h" || file.extension() == ".mm";
}

/// Not napalm, which knows no photos, and not android_measure, which tries the storage of a tablet.
std::vector<fs::path> sourceFolders()
{
    std::vector<fs::path> folders;
    for (const char * group : {"clients", "submodules"})
        for (const auto & part : fs::directory_iterator(fs::path(REPOSITORY_FOLDER) / group))
            if (part.path().filename() != "napalm" && part.path().filename() != "android_measure")
                for (const char * inside : {"src", "include"})
                    if (fs::is_directory(part.path() / inside))
                        folders.push_back(part.path() / inside);
    return folders;
}
}

TEST(FileAccess, TheSearchFindsDirectUse)
{
    for (const char * line : {"if (fs::exists(file, error))", "std::filesystem::canonical(file)", "    std::ofstream stream(file);",
             "std::fstream(file)", "return ::open(name, O_RDONLY);", "FILE * f = fopen(name, \"rb\");", "_wfopen(name, L\"rb\")", "is_directory(path)",
             "entry.file_size()", "CreateFileW(name)", "FindFirstFileExW(name)", "core::DiskFileSystem disk;", "fs::create_directory(folder)"})
        EXPECT_EQ(usesIn(line), 1u) << line;
    for (const char * line : {"disk->exists(file)", "files.rename(from, to)", "void Editor::open(const std::filesystem::path & file)",
             "uint64_t file_size)", "#include <fstream>", "/// like fs::exists", "std::ranges::copy(a, b)", "using std::filesystem::path;", "Status RawFile::open(path)"})
        EXPECT_EQ(usesIn(line), 0u) << line;
}

TEST(FileAccess, PhotoFoldersAreReachedOnlyThroughTheFileSystem)
{
    std::map<std::string, Uses> found;
    size_t files = 0;
    for (const fs::path & folder : sourceFolders())
        for (const auto & entry : fs::recursive_directory_iterator(folder))
        {
            if (!isSource(entry.path()))
                continue;
            ++files;
            const std::string name = entry.path().lexically_relative(REPOSITORY_FOLDER).generic_string();
            std::ifstream stream(entry.path());
            std::string line;
            for (int number = 1; std::getline(stream, line); ++number)
                if (const size_t count = usesIn(line))
                {
                    Uses & uses = found[name];
                    uses.count += count;
                    uses.lines += std::format("\n  {}:{}: {}", name, number, line.substr(line.find_first_not_of(" \t")));
                }
        }
    ASSERT_GT(files, 400u) << "the source is not at " << REPOSITORY_FOLDER;

    std::map<std::string, size_t> allowed;
    for (const Allowed & entry : ALLOWED)
        EXPECT_TRUE(allowed.emplace(entry.file, entry.uses).second) << entry.file << " is twice in ALLOWED";
    for (const auto & [name, uses] : found)
        if (const size_t most = allowed[name]; uses.count > most)
            ADD_FAILURE() << name << " goes to the disk directly " << uses.count << " times, allowed are " << most << "." << uses.lines
                << "\n" << RULE;
    for (const auto & [name, most] : allowed)
        if (const size_t count = found[name].count; most != ANY && count < most)
            ADD_FAILURE() << name << " goes to the disk directly only " << count << " times now. Good: write that number instead of " << most
                << " into ALLOWED in test_file_access.cpp" << (count == 0 ? ", or remove the line." : ".");
}
