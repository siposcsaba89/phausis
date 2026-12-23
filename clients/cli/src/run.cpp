#include "run.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <common/json_value.h>
#include <common/program.h>
#include <common/real_paths.h>
#include <common/settings.h>
#include <rawio/photo_files.h>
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
            if (!real || !fs::is_directory(*real))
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

/// Calls commands one after the other and waits for each.
class Session
{
public:
    Session(common::DataLock lock) :
        m_program(std::move(lock), std::make_shared<render::GpuRenderer>(std::make_shared<rawio::PhotoFiles>()),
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

model::Result<void> writePicture(const Value::Bytes & picture, const fs::path & file)
{
    std::ofstream stream(file, std::ios::binary | std::ios::noreplace);
    stream.write(reinterpret_cast<const char *>(picture.data()), std::streamsize(picture.size()));
    if (!stream.flush())
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, core::toUtf8(file) + " could not be written"});
    return {};
}

int runCommand(const Call & call, core::FileSystem & files)
{
    if (call.command->needs_confirmation && !call.confirmed)
        return fail(call, {model::ErrorCode::InvalidValue, std::format("{} moves files away, so it needs the option --{}",
            call.command->name, CONFIRMATION)}, WrongUse);
    if (!call.output.empty() && files.exists(toPath(call.output)))
        return fail(call, {model::ErrorCode::AlreadyExists, call.output + " exists already"});
    const auto arguments = common::withRealPaths(*call.command, call.arguments, files, std::nullopt);
    if (!arguments)
        return fail(call, arguments.error());
    if (const auto checked = core::checkCall(call.command->name, *arguments); !checked)
        return fail(call, checked.error(), WrongUse);
    auto lock = common::DataLock::take();
    if (!lock)
        return fail(call, lock.error(), lock.error().code == model::ErrorCode::AccessDenied ? AlreadyRunning : Failed);

    Session session(std::move(*lock));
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
    if (const Value * image = result->find("image"))
    {
        const auto written = call.output.empty() ? model::Result<void>() :
            writePicture(std::get<Value::Bytes>(image->data), toPath(call.output));
        if (!written)
            return fail(call, written.error());
        if (call.output.empty())
            std::cerr << "The picture was not kept. --output FILE writes it to a file.\n";
        std::erase_if(std::get<Value::Object>(result->data), [](const Value::Field & field) { return field.name == "image"; });
    }
    print(call, *result);
    return succeeded && saved ? Done : Failed;
}
}

int run(const std::vector<std::string> & words)
{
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
    core::DiskFileSystem files;
    if (!core::findCommand(call->command->name))
    {
        if (call->command->arguments.size() == call->arguments.size())
            return changeSettings(*call, files);
        return fail(*call, {model::ErrorCode::InvalidValue, "folder is missing"}, WrongUse);
    }
    return runCommand(*call, files);
}
}
