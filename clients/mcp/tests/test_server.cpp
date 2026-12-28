#include "parity_support.h"
#include <common/data_lock.h>
#include <mcp/line_reader.h>
#include <mcp/server.h>

namespace
{
using common::Json;
using core::Value;

const char * const VERSION_KEY = "io.modelcontextprotocol/protocolVersion";
const char * const CAPABILITIES_KEY = "io.modelcontextprotocol/clientCapabilities";

class ServerTest : public WorkspaceTest
{
protected:
    ServerTest()
    {
        workspace.reset();
        startServer();
    }

    void startServer()
    {
        server = std::make_unique<mcp::Server>(mcp::ServerParts{
            .open = [this]() -> model::Result<std::shared_ptr<core::Workspace>> {
                if (busy)
                    return std::unexpected(model::Error{ErrorCode::AccessDenied, std::string(common::ALREADY_RUNNING)});
                ++opened;
                const auto result = std::make_shared<core::Workspace>(services());
                current = result;
                return result;
            },
            .settings = [this] { return common::Settings{folders}; },
            .files = files,
            .send = [this](const std::string & message) { sent.push_back(Json::parse(message)); },
            .now = [this] { return now; }});
    }

    void finish()
    {
        server->runPending();
        while (!workers->waiting.empty() || !renderer->probes.empty())
        {
            if (!workers->waiting.empty())
                workers->runOne();
            else
            {
                const auto probe = std::move(renderer->probes.front());
                renderer->probes.erase(renderer->probes.begin());
                probe.done(Eigen::Vector3f(0.6f, 1.0f, 0.5f));
            }
            server->runPending();
        }
    }

    static Json modern(Json params = Json::object())
    {
        params["_meta"] = {{VERSION_KEY, "2026-07-28"}, {CAPABILITIES_KEY, Json::object()}};
        return params;
    }

    static std::string message(const std::string & method, Json params, Json id = 1)
    {
        return Json{{"jsonrpc", "2.0"}, {"id", std::move(id)}, {"method", method}, {"params", std::move(params)}}.dump();
    }

    static std::string toolCall(std::string_view tool, Json arguments, Json id = 1)
    {
        return message("tools/call", modern({{"name", tool}, {"arguments", std::move(arguments)}}), std::move(id));
    }

    Json ask(const std::string & text)
    {
        sent.clear();
        server->receive(text);
        finish();
        EXPECT_EQ(sent.size(), 1u) << text;
        return sent.empty() ? Json() : sent.front();
    }

    int errorOf(const std::string & text)
    {
        const Json answer = ask(text);
        return answer.contains("error") ? answer["error"]["code"].get<int>() : 0;
    }

    bool busy = false;
    int opened = 0;
    std::vector<fs::path> folders{testPath("D:/photos")};
    std::vector<Json> sent;
    std::weak_ptr<core::Workspace> current;
    std::unique_ptr<mcp::Server> server;
};

const Json PHOTO{{"photo", testPath("D:/photos/a.CR2")}};
}

TEST_F(ServerTest, SameScriptAsWithTheFunctionsGivesTheSameEdits)
{
    start();
    const auto settle_direct = [this] {
        settle();
        while (!renderer->probes.empty())
        {
            const auto probe = std::move(renderer->probes.front());
            renderer->probes.erase(renderer->probes.begin());
            probe.done(Eigen::Vector3f(0.6f, 1.0f, 0.5f));
            settle();
        }
    };
    FunctionClient functions(*workspace);
    runParityScript(functions, settle_direct, [this](const model::PhotoId & photo) { return loaded(photo).revision(); },
        [this](uint64_t job) { return workspace->jobs().find(job)->group; });
    const PhotoEdits a = editsOf(loaded(A)), b = editsOf(loaded(B)), c = editsOf(loaded(C));
    EXPECT_GT(a.history.size(), 2u);
    workspace.reset();
    workers->waiting.clear();
    files->files.erase(editOf(A));
    files->files.erase(editOf(B));
    files->files.erase(editOf(C));

    int id = 0;
    NamedClient named([&](const std::string & command, const Value::Object & arguments) {
        server->receive(toolCall(command, common::toJson(arguments), ++id));
    });
    runParityScript(named, [this] { finish(); }, [&](const model::PhotoId & photo) {
        const Json answer = ask(toolCall("get_edit", {{"photo", core::toUtf8(photo.path)}}, ++id));
        return answer["result"]["structuredContent"]["revision"].get<uint64_t>();
    }, [&](uint64_t job) {
        const Json answer = ask(toolCall("job_status", {{"job", job}}, ++id));
        return core::GroupId(std::stoull(answer["result"]["structuredContent"]["group"].get<std::string>(), nullptr, 16));
    });
    for (const Json & answer : sent)
        EXPECT_FALSE(answer["result"]["isError"].get<bool>()) << answer.dump();
    EXPECT_EQ(editsOf(*current.lock()->find(A)), a);
    EXPECT_EQ(editsOf(*current.lock()->find(B)), b);
    EXPECT_EQ(editsOf(*current.lock()->find(C)), c);
}

TEST_F(ServerTest, MalformedMessagesGiveErrors)
{
    EXPECT_EQ(errorOf("{"), -32700);
    EXPECT_EQ(errorOf("\"\xff\""), -32700);
    EXPECT_EQ(errorOf("[]"), -32600);
    EXPECT_EQ(errorOf("7"), -32600);
    EXPECT_EQ(errorOf(R"({"id": 1, "method": "tools/list"})"), -32600);
    EXPECT_EQ(errorOf(R"({"jsonrpc": "2.0", "id": null, "method": "tools/list"})"), -32600);
    EXPECT_EQ(errorOf(R"({"jsonrpc": "2.0", "id": 1.5, "method": "tools/list"})"), -32600);
    EXPECT_EQ(errorOf(R"({"jsonrpc": "2.0", "id": 1, "method": 5})"), -32600);
    EXPECT_EQ(errorOf(R"({"jsonrpc": "2.0", "id": 1, "method": "tools/list", "params": []})"), -32602);
    EXPECT_EQ(errorOf(message("tools/list", Json::object())), -32602) << "no version";
    EXPECT_EQ(errorOf(message("tools/list", {{"_meta", {{VERSION_KEY, "2026-07-28"}}}})), -32602) << "no capabilities";
    EXPECT_EQ(errorOf(message("tools/list", {{"_meta", {{VERSION_KEY, 5}}}})), -32602);
    EXPECT_EQ(errorOf(message("tools/list", {{"_meta", {{VERSION_KEY, "1900-01-01"}}}})), -32022);
    EXPECT_EQ(errorOf(message("tools/list", modern({{"cursor", "x"}}))), -32602);
    EXPECT_EQ(errorOf(message("prompts/list", modern())), -32601);
    EXPECT_EQ(errorOf(message("tools/call", modern())), -32602);
    EXPECT_EQ(errorOf(toolCall("format_drive", Json::object())), -32602);
    EXPECT_EQ(errorOf(toolCall("undo", Json::array())), -32602);
    server->rejectLongMessage();
    EXPECT_EQ(sent.back()["error"]["code"], -32600);

    Json deep = 1;
    for (int i = 0; i < 1000; ++i)
        deep = Json::array({deep});
    for (const Json & arguments : {Json::object(), Json{{"photo", 5}}, Json{{"photo", "a.CR2"}}, Json{{"photo", deep}},
             Json{{"photo", testPath("D:/photos/a.CR2")}, {"more", 1}}, Json{{"photo", std::string("D:/photos/\0a", 12)}},
             Json{{"photo", testPath("D:/other/a.CR2")}}, Json{{"photo", "\\\\server\\photos\\a.CR2"}}})
        EXPECT_TRUE(ask(toolCall("undo", arguments))["result"]["isError"].get<bool>()) << arguments.dump().substr(0, 100);

    sent.clear();
    server->receive(R"({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": {"a": [1]}}})");
    server->receive(R"({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": 3})");
    server->receive(R"({"jsonrpc": "2.0", "method": "tools/call"})");
    server->receive(R"({"jsonrpc": "2.0", "id": 1, "result": {}})");
    EXPECT_TRUE(sent.empty());
    EXPECT_FALSE(ask(toolCall("get_edit", PHOTO))["result"]["isError"].get<bool>());
}

TEST(LineReader, LimitsTheLength)
{
    mcp::LineReader reader;
    EXPECT_TRUE(reader.add("ab").empty());
    const auto lines = reader.add("c\r\n\n" + std::string(3 * mcp::LineReader::MAX_LENGTH, 'x') + "\nend");
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0].text, "abc");
    EXPECT_TRUE(lines[1].too_long);
    EXPECT_EQ(reader.finish().front().text, "end");
}

TEST_F(ServerTest, DescribesItselfToNewAndOldClients)
{
    const Json discovered = ask(message("server/discover", modern(), "d"));
    EXPECT_EQ(discovered["id"], "d");
    EXPECT_EQ(discovered["result"]["resultType"], "complete");
    EXPECT_EQ(discovered["result"]["supportedVersions"], Json::array({"2026-07-28"}));

    const Json tools = ask(message("tools/list", modern()))["result"]["tools"];
    std::vector<core::CommandInfo> offered = core::commandList();
    std::erase_if(offered, [](const core::CommandInfo & command) { return command.needs_confirmation; });
    ASSERT_EQ(tools.size(), offered.size());
    for (size_t i = 0; i < tools.size(); ++i)
    {
        const core::CommandInfo & command = offered[i];
        EXPECT_EQ(tools[i]["name"].get<std::string>(), command.name);
        EXPECT_EQ(tools[i]["annotations"]["readOnlyHint"], command.read_only);
        EXPECT_EQ(tools[i]["annotations"]["destructiveHint"], command.destructive);
        EXPECT_EQ(tools[i]["inputSchema"].value("properties", Json::object()).size(), command.arguments.size());
    }

    for (const char * version : {"2025-11-25", "2025-06-18"})
    {
        startServer();
        EXPECT_EQ(ask(message("initialize", {{"protocolVersion", version}}))["result"]["protocolVersion"], version);
        const Json old = ask(message("tools/list", Json::object()))["result"];
        EXPECT_EQ(old["tools"], tools);
        EXPECT_FALSE(old.contains("resultType"));
    }
    EXPECT_EQ(ask(message("initialize", {{"protocolVersion", "2024-11-05"}}))["result"]["protocolVersion"], "2025-11-25");
}

TEST_F(ServerTest, NeedsAFolderAndTheLock)
{
    folders.clear();
    Json result = ask(toolCall("get_edit", PHOTO))["result"];
    EXPECT_TRUE(result["isError"].get<bool>());
    EXPECT_NE(result["content"][0]["text"].get<std::string>().find("mcp_allow"), std::string::npos);

    folders = {testPath("D:/photos")};
    busy = true;
    result = ask(toolCall("get_edit", PHOTO))["result"];
    EXPECT_EQ(result["structuredContent"]["error"]["message"].get<std::string>(), common::ALREADY_RUNNING);
    busy = false;
    EXPECT_FALSE(ask(toolCall("get_edit", PHOTO))["result"]["isError"].get<bool>());

    ask(toolCall("set_params", {{"photo", testPath("D:/photos/a.CR2")}, {"params", {{"exposure", 1.5}}}}));
    EXPECT_FALSE(current.expired());
    now += 1h;
    finish();
    EXPECT_TRUE(current.expired());
    const Json edit = ask(toolCall("get_edit", PHOTO))["result"]["structuredContent"];
    EXPECT_EQ(edit["settings"]["exposure"], 1.5);
    EXPECT_EQ(opened, 2);
}

TEST_F(ServerTest, RecyclingIsNotOffered)
{
    ASSERT_TRUE(core::findCommand("recycle_photos")->needs_confirmation);
    EXPECT_EQ(errorOf(toolCall("recycle_photos", {{"photos", {testPath("D:/photos/a.CR2")}}})), -32602);
    EXPECT_TRUE(files->files.contains(A.path));
    const Json outside = ask(toolCall("move_photos", {{"photos", {testPath("D:/photos/a.CR2")}}, {"folder", testPath("D:/other")}}))["result"];
    EXPECT_EQ(outside["structuredContent"]["error"]["code"], "access_denied");
}

TEST_F(ServerTest, CancelledCallsGetNoAnswer)
{
    server->receive(toolCall("get_edit", PHOTO, "x"));
    server->receive(toolCall("get_edit", PHOTO, 2));
    server->receive(R"({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": "x"}})");
    finish();
    ASSERT_EQ(sent.size(), 1u);
    EXPECT_EQ(sent[0]["id"], 2);
}

TEST_F(ServerTest, PreviewsOfNewPhotosAreSeveralPictures)
{
    source->pictures[A] = source->pictures[B] = {{2, 1}, model::OutputFormat::Rgb8, std::vector<std::byte>(6)};
    const Json result = ask(toolCall("preview_new_photos", {{"source", testPath("D:/photos")},
        {"photos", {testPath("D:/photos/a.CR2"), testPath("D:/photos/c.CR2"), testPath("D:/photos/b.CR2")}}}))["result"];
    ASSERT_FALSE(result["isError"].get<bool>()) << result.dump();
    const Json & content = result["content"];
    ASSERT_EQ(content.size(), 5u);
    EXPECT_TRUE(content[2]["text"].get<std::string>().contains("b.CR2"));
    EXPECT_EQ(content[3]["type"], "image");
    EXPECT_EQ(content[3]["mimeType"], "image/jpeg");
    const Json & pictures = result["structuredContent"]["pictures"];
    EXPECT_FALSE(pictures[0].contains("image"));
    EXPECT_EQ(pictures[1]["state"], "failed");
    EXPECT_TRUE(ask(toolCall("preview_new_photos", {{"source", testPath("D:/other")}, {"photos", {testPath("D:/other/a.CR2")}}}))["result"]["isError"].get<bool>());
}

TEST_F(ServerTest, PreviewIsAPictureWithNumbers)
{
    const Json result = ask(toolCall("render_preview", {{"photo", testPath("D:/photos/a.CR2")}, {"longest_side", 800}}))["result"];
    ASSERT_FALSE(result["isError"].get<bool>()) << result.dump();
    EXPECT_EQ(result["content"][0]["type"], "image");
    EXPECT_EQ(result["content"][0]["mimeType"], "image/jpeg");
    EXPECT_FALSE(result["structuredContent"].contains("image"));
    EXPECT_EQ(result["structuredContent"]["clipped_share"], 0.25);
}
