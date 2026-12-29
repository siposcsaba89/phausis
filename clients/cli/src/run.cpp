#include "run.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <common/backup.h>
#include <common/json_value.h>
#include <common/problem_report.h>
#include <common/program.h>
#include <common/real_paths.h>
#include <common/settings.h>
#include <common/start_log.h>
#include <common/version.h>
#include <core/file_saver.h>
#include <log/log.h>
#include <render/gpu_renderer.h>
#include "call.h"
#include "help.h"
#include "output.h"

namespace fs = std::filesystem;

namespace cli
{
namespace
{
using core::Value;

enum ExitCode
{
    Done = 0,
    Failed = 1,
    WrongUse = 2,
    AlreadyRunning = 3
};

std::atomic<bool> interrupted = false;

void interrupt(int)
{
    interrupted = true;
}

class Signal
{
public:
    void give()
    {
        const std::lock_guard lock(m_mutex);
        m_given = true;
        m_changed.notify_one();
    }
    /// Also ends after a short time, because the signal of Ctrl+C cannot use a mutex.
    void wait()
    {
        std::unique_lock lock(m_mutex);
        m_changed.wait_for(lock, std::chrono::milliseconds(200), [this] { return m_given; });
        m_given = false;
    }
private:
    std::mutex m_mutex;
    std::condition_variable m_changed;
    bool m_given = false;
};

fs::path toPath(const std::string & text)
{
    return std::u8string(text.begin(), text.end());
}

int fail(const Call & call, const model::Error & error, int code = Failed)
{
    if (call.json)
        std::cout << common::toText({{"error", {{"code", common::nameOf(error.code)}, {"message", error.message}}}}) << "\n";
    std::cerr << "Error: " << error.message << "\n";
    logging::error("{} ({})", error.message, common::nameOf(error.code));
    return code;
}

void print(const Call & call, const Value & result)
{
    std::cout << (call.json ? common::toText(common::toJson(result)) + "\n" : toLines(result));
}

int changeSettings(const Call & call, core::FileSystem & files)
{
    const fs::path file = common::defaultSettingsFile();
    const auto change = [&](common::Settings & settings) -> model::Result<void> {
        const fs::path given = toPath(std::get<std::string>(core::find(call.arguments, "folder")->data));
        const auto real = files.realPath(given);
        if (call.command->name == ALLOW_MCP_FOLDER)
        {
            if (!real || !files.isFolder(*real))
                return std::unexpected(model::Error{model::ErrorCode::NotFound, "there is no such folder"});
            if (!std::ranges::contains(settings.mcp_folders, *real))
                settings.mcp_folders.push_back(*real);
        }
        else if (std::erase_if(settings.mcp_folders,
            [&](const fs::path & folder) { return folder == given || (real && folder == *real); }) == 0)
            return std::unexpected(model::Error{model::ErrorCode::NotFound, "this folder was not allowed"});
        return {};
    };
    const auto settings = call.command->name == LIST_MCP_FOLDERS ? common::readSettings(files, file) :
        common::changeSettings(files, file, change);
    if (!settings)
        return fail(call, settings.error());
    Value::List folders;
    for (const fs::path & folder : settings->mcp_folders)
        folders.push_back(core::toUtf8(folder));
    print(call, Value::Object{{"allowed_folders", std::move(folders)}});
    return Done;
}

int writeReport(const Call & call, const std::shared_ptr<core::FileSystem> & files)
{
    const auto pathOf = [&](std::string_view name) {
        const Value * value = core::find(call.arguments, name);
        return value ? fs::absolute(toPath(std::get<std::string>(value->data))) : fs::path();
    };
    common::ReportOptions options{.settings_file = common::defaultSettingsFile(), .folder = pathOf("folder")};
    if (options.folder.empty())
        options.folder = common::desktopFolder();
    if (const fs::path photo = pathOf("photo"); !photo.empty())
    {
        if (!core::isPhotoName(photo) && !core::isJpegPhotoName(photo))
            return fail(call, {model::ErrorCode::InvalidValue, core::toUtf8(photo) + " is no photo"}, WrongUse);
        const auto real = files->realPath(photo);
        if (!real)
            return fail(call, real.error());
        options.photo = model::PhotoId{*real};
    }
    const auto report = common::writeProblemReport(options, files);
    if (!report)
        return fail(call, report.error());
    print(call, Value::Object{{"file", core::toUtf8(*report)}});
    return Done;
}

int backUp(const Call & call, const std::shared_ptr<core::FileSystem> & files)
{
    const Value * folder = core::find(call.arguments, "folder");
    if (!folder)
        return fail(call, {model::ErrorCode::InvalidValue, "folder is missing"}, WrongUse);
    const auto lock = common::DataLock::take();
    if (!lock)
        return fail(call, lock.error(), lock.error().code == model::ErrorCode::AccessDenied ? AlreadyRunning : Failed);
    const auto backup = common::writeBackup({}, fs::absolute(toPath(std::get<std::string>(folder->data))), files);
    if (!backup)
        return fail(call, backup.error());
    const common::Backup & content = backup->content;
    print(call, Value::Object{{"file", core::toUtf8(backup->file)}, {"edits", int64_t(content.edits.size())},
        {"presets", int64_t(content.presets.size())}, {"looks", int64_t(content.looks.size())},
        {"imported_photos", int64_t(content.imported.size())}, {"settings", content.settings.has_value()},
        {"left_out", int64_t(backup->left_out)}});
    return Done;
}

int restoreBackup(const Call & call, core::FileSystem & files)
{
    const Value * file = core::find(call.arguments, "file");
    if (!file)
        return fail(call, {model::ErrorCode::InvalidValue, "file is missing"}, WrongUse);
    const auto lock = common::DataLock::take();
    if (!lock)
        return fail(call, lock.error(), lock.error().code == model::ErrorCode::AccessDenied ? AlreadyRunning : Failed);
    const auto backup = common::readBackup({}, fs::absolute(toPath(std::get<std::string>(file->data))), files);
    if (!backup)
        return fail(call, backup.error());
    const common::RestoredBackup restored = common::restoreBackup({}, *backup, files);
    const Value * with_settings = core::find(call.arguments, "settings");
    if (!restored.problem && backup->settings && with_settings && std::get<bool>(with_settings->data))
        if (const auto changed = common::changeSettings(files, common::defaultSettingsFile(), [&](common::Settings & settings) {
                settings = common::restoredSettings(settings, common::withoutMissingFolders(*backup->settings, files));
                return model::Result<void>();
            }); !changed)
            return fail(call, changed.error());
    const auto describe = [](const common::RestoredBackup::Counts & counts) {
        return Value::Object{{"added", int64_t(counts.added)}, {"added_with_new_name", int64_t(counts.renamed)},
            {"there_already", int64_t(counts.same)}, {"own_one_stayed", int64_t(counts.kept)}, {"unusable", int64_t(counts.unusable)}};
    };
    print(call, Value::Object{{"edits", describe(restored.edits)}, {"presets", describe(restored.presets)},
        {"looks", describe(restored.looks)}, {"imported_photos", describe(restored.imported)}});
    return restored.problem ? fail(call, *restored.problem) : Done;
}

int runOwnCommand(const Call & call, const std::shared_ptr<core::FileSystem> & files)
{
    if (call.command->name == PROBLEM_REPORT)
        return writeReport(call, files);
    if (call.command->name == BACK_UP)
        return backUp(call, files);
    if (call.command->name == RESTORE_BACKUP)
        return restoreBackup(call, *files);
    if (call.command->arguments.size() == call.arguments.size())
        return changeSettings(call, *files);
    return fail(call, {model::ErrorCode::InvalidValue, "folder is missing"}, WrongUse);
}

/// Calls commands one after the other and waits for each.
class Session
{
public:
    Session(common::DataLock lock, const std::shared_ptr<core::FileSystem> & files) :
        m_program(std::move(lock), files, std::make_shared<render::GpuRenderer>(common::openPhotoFiles(files),
            render::RendererOptions{.log = [](const std::string & note) { logging::info("{}", note); }}),
            [signal = m_signal] { signal->give(); })
    {
        for (const std::string & problem : m_program.profileProblems())
            std::cerr << "Warning: " << problem << "\n";
        m_program.workspace().subscribe([](const core::Event & event) {
            if (const std::string_view problem = common::problemOf(event.type); !problem.empty())
                std::cerr << "Warning: " << core::toUtf8(event.photo.path) << ": " << problem << "\n";
        });
    }

    model::Result<Value> call(std::string_view command, const Value::Object & arguments)
    {
        std::optional<model::Result<Value>> result;
        core::run(m_program.workspace(), command, arguments, core::Actor::User,
            [&](model::Result<Value> answer) { result = std::move(answer); });
        waitUntil([&] { return result.has_value(); });
        return std::move(*result);
    }

    model::Result<Value> finishJob(uint64_t number)
    {
        core::Jobs & jobs = m_program.workspace().jobs();
        std::optional<size_t> shown;
        waitUntil([&] {
            const core::Job & job = *jobs.find(number);
            if (interrupted)
                static_cast<void>(jobs.cancel(number));
            if (const size_t finished = job.finishedItems(); shown != finished)
                std::cerr << finished << " of " << job.items.size() << " photos\n";
            shown = job.finishedItems();
            return job.isFinished();
        });
        return call("job_status", {{"job", number}});
    }

    bool save()
    {
        m_program.workspace().waitUntilClosed();
        return m_program.workspace().unsavedPhotos().empty();
    }
private:
    void waitUntil(const std::function<bool()> & done)
    {
        m_program.workspace().runPending();
        while (!done())
        {
            m_signal->wait();
            m_program.workspace().runPending();
        }
    }

    std::shared_ptr<Signal> m_signal = std::make_shared<Signal>();
    common::Program m_program;
};

bool isDone(const Value & photo)
{
    return *photo.find("state") == Value("done");
}

model::Result<void> writePicture(const Value::Bytes & picture, const fs::path & file, const std::shared_ptr<core::FileSystem> & files)
{
    if (!model::saveWhole(core::saver(files), file, std::as_bytes(std::span(picture)), model::ExistingFile::Keep))
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, core::toUtf8(file) + " could not be written"});
    return {};
}

std::optional<Value::Bytes> takeImage(Value & value)
{
    Value::Object & fields = std::get<Value::Object>(value.data);
    const auto image = std::ranges::find(fields, "image", &Value::Field::name);
    if (image == fields.end())
        return std::nullopt;
    Value::Bytes bytes = std::move(std::get<Value::Bytes>(image->value.data));
    fields.erase(image);
    return bytes;
}

/// The files are numbered, because two folders of a card can have the same name in them.
model::Result<void> keepPictures(Value::List & pictures, const fs::path & folder, const std::shared_ptr<core::FileSystem> & files)
{
    if (!folder.empty() && !files->createFolder(folder))
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, core::toUtf8(folder) + " could not be made"});
    for (size_t i = 0; i < pictures.size(); ++i)
    {
        const auto image = takeImage(pictures[i]);
        if (!image || folder.empty())
            continue;
        const fs::path name = toPath(std::get<std::string>(pictures[i].find("file")->data)).filename();
        const fs::path file = folder / toPath(std::format("{:02}_{}.jpg", i + 1, core::toUtf8(name)));
        if (const auto written = writePicture(*image, file, files); !written)
            return written;
        std::get<Value::Object>(pictures[i].data).push_back({"saved_as", core::toUtf8(file)});
    }
    return {};
}

/// Nothing is ever written to a card or folder with new photos.
bool isOnSource(const fs::path & output, const Value::Object & arguments, core::FileSystem & files)
{
    const Value * source = core::find(arguments, "source");
    if (output.empty() || !source || core::isCameraSource(std::get<std::string>(source->data)))
        return false;
    const fs::path folder = toPath(std::get<std::string>(source->data));
    const auto place = files.realPath(fs::absolute(output).parent_path());
    return place && std::mismatch(folder.begin(), folder.end(), place->begin(), place->end()).first == folder.end();
}

int runCommand(const Call & call, const std::shared_ptr<core::FileSystem> & files)
{
    if (call.command->needs_confirmation && !call.confirmed)
        return fail(call, {model::ErrorCode::InvalidValue, std::format("{} moves files away, so it needs the option --{}",
            call.command->name, CONFIRMATION)}, WrongUse);
    if (!call.output.empty() && files->exists(toPath(call.output)))
        return fail(call, {model::ErrorCode::AlreadyExists, call.output + " exists already"});
    const auto arguments = common::withRealPaths(*call.command, call.arguments, *files, std::nullopt);
    if (!arguments)
        return fail(call, arguments.error());
    if (const auto checked = core::checkCall(call.command->name, *arguments); !checked)
        return fail(call, checked.error(), WrongUse);
    if (isOnSource(toPath(call.output), *arguments, *files))
        return fail(call, {model::ErrorCode::InvalidValue, "the output cannot be on the source of the photos"}, WrongUse);
    auto lock = common::DataLock::take();
    if (!lock)
        return fail(call, lock.error(), lock.error().code == model::ErrorCode::AccessDenied ? AlreadyRunning : Failed);

    Session session(std::move(*lock), files);
    auto result = session.call(call.command->name, *arguments);
    bool succeeded = result.has_value();
    if (result && call.command->long_running)
    {
        std::signal(SIGINT, interrupt);
        result = session.finishJob(uint64_t(std::get<int64_t>(result->find("job")->data)));
        succeeded = result && std::ranges::all_of(std::get<Value::List>(result->find("photos")->data), isDone);
    }
    const bool saved = session.save();
    if (!result)
        return fail(call, result.error());
    if (const auto image = takeImage(*result))
    {
        const auto written = call.output.empty() ? model::Result<void>() : writePicture(*image, toPath(call.output), files);
        if (!written)
            return fail(call, written.error());
        if (call.output.empty())
            std::cerr << "The picture was not kept. --output FILE writes it to a file.\n";
    }
    Value::Object & fields = std::get<Value::Object>(result->data);
    if (const auto found = std::ranges::find(fields, "pictures", &Value::Field::name); found != fields.end())
    {
        Value::List & pictures = std::get<Value::List>(found->value.data);
        succeeded = std::ranges::all_of(pictures, isDone);
        if (const auto written = keepPictures(pictures, toPath(call.output), files); !written)
            return fail(call, written.error());
        if (call.output.empty())
            std::cerr << "The pictures were not kept. --output FOLDER writes them to a new folder.\n";
    }
    print(call, *result);
    return succeeded && saved ? Done : Failed;
}
}

int run(const std::vector<std::string> & words)
{
    if (words.size() == 1 && words.front() == "--version")
    {
        std::cout << "pixellight-cli " << common::buildVersion() << "\n";
        return Done;
    }
    const auto call = parseCall(words);
    if (!call)
    {
        std::cerr << "Error: " << call.error().message << "\nSee pixellight-cli --help\n";
        return WrongUse;
    }
    if (call->help)
    {
        std::cout << helpText(call->command);
        return Done;
    }
    const auto files = std::make_shared<core::DiskFileSystem>();
    common::startLog("cli");
    logging::info("Command {}", call->command->name);
    const auto start = std::chrono::steady_clock::now();
    const int code = core::findCommand(call->command->name) ? runCommand(*call, files) : runOwnCommand(*call, files);
    logging::info("Exit code {} after {:.1f} s", code, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    return code;
}
}
