#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <common/json_value.h>
#include <common/settings.h>
#include <core/file_system.h>
#include <core/workspace.h>
#include <model/error.h>

namespace mcp
{
struct ServerParts
{
    /// Called when a tool needs the workspace. Fails while another process owns the edits.
    std::function<model::Result<std::shared_ptr<core::Workspace>>()> open;
    /// Read for each call, so a folder the user has just allowed can be used at once.
    std::function<model::Result<common::Settings>()> settings;
    std::shared_ptr<core::FileSystem> files;
    std::function<void(const std::string & message)> send; /// one line without its end
    std::function<core::Time()> now = std::chrono::steady_clock::now;
    /// After this time without a call the workspace is given back, so that the window can be opened.
    std::chrono::milliseconds idle_time = std::chrono::minutes(2);
};

/// The Model Context Protocol, version 2026-07-28, and the older versions that start with "initialize". It knows no
/// streams and no threads: everything belongs to the main thread.
class Server
{
public:
    static constexpr size_t MAX_CALLS = 64; /// at the same time

    explicit Server(ServerParts parts);
    ~Server();

    void receive(const std::string & message);
    void rejectLongMessage();
    /// Sends the answers that are ready.
    void runPending();
    /// When runPending() must be called without another reason.
    std::optional<core::Time> nextDeadline() const;
    /// Finishes the file that is being written, cancels the other work and saves. False when an edit could not be saved.
    bool close();
private:
    struct Request
    {
        common::Json id;
        bool modern = false; /// has its version with it
    };

    void handle(const common::Json & message);
    void handleNotification(const common::Json & message);
    void answer(const Request & request, const std::string & method, const common::Json & params);
    void initialize(const Request & request, const common::Json & params);
    void callTool(const Request & request, const common::Json & params);
    /// Null after it has sent an error.
    core::Workspace * openWorkspace(const Request & request);
    void finishCall(const Request & request, bool starts_job, model::Result<core::Value> result);

    void sendResult(const Request & request, common::Json result);
    void sendError(const common::Json & id, int code, std::string_view message, common::Json data = {});
    bool canRelease() const;

    ServerParts m_parts;
    bool m_initialized = false; /// by a client of an older version
    std::map<std::string, bool> m_calls; /// by id, true after a cancel
    common::Json m_problems = common::Json::array(); /// not reported to the client yet
    core::Time m_last_call;
    std::shared_ptr<core::Workspace> m_workspace;
};
}
