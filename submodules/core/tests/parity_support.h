#pragma once

#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <core/command_list.h>
#include <core/param_list.h>
#include "workspace_support.h"

/// The changes of a client, each made in its own way: a function call, a command by name, an MCP call or a control in a
/// window. Every client runs the same script and must end with the same edits.
class Client
{
public:
    virtual ~Client() = default;

    virtual void setParams(const model::PhotoId & photo, const model::EditPatch & patch) = 0;
    virtual void resetParams(const model::PhotoId & photo, const std::set<model::ParamId> & params) = 0;
    virtual void setToneCurve(const model::PhotoId & photo, const color::ToneCurve & curve) = 0;
    virtual void setProfile(const model::PhotoId & photo, const std::string & profile) = 0;
    virtual void setWhiteBalanceFromPoint(const model::PhotoId & photo, uint64_t revision, model::Point point,
        float radius) = 0;
    virtual void autoWhiteBalance(const model::PhotoId & photo) = 0;
    virtual void undo(const model::PhotoId & photo) = 0;
    virtual void redo(const model::PhotoId & photo) = 0;
    virtual void goToHistory(const model::PhotoId & photo, size_t position) = 0;
    virtual void copySettings(const model::PhotoId & from, const model::PhotoId & to,
        const std::set<model::ParamId> & settings) = 0;
};

class FunctionClient : public Client
{
public:
    explicit FunctionClient(core::Workspace & workspace) : m_workspace(workspace) {}

    void setParams(const model::PhotoId & photo, const model::EditPatch & patch) override
    {
        core::apply(m_workspace, photo, patch, "Change", Actor::Ai, done());
    }
    void resetParams(const model::PhotoId & photo, const std::set<model::ParamId> & params) override
    {
        core::reset(m_workspace, photo, params, Actor::Ai, done());
    }
    void setToneCurve(const model::PhotoId & photo, const color::ToneCurve & curve) override
    {
        setParams(photo, {{{param::tone_curve, curve}}});
    }
    void setProfile(const model::PhotoId & photo, const std::string & profile) override
    {
        setParams(photo, {{{param::profile, profile}}});
    }
    void setWhiteBalanceFromPoint(const model::PhotoId & photo, uint64_t revision, model::Point point,
        float radius) override
    {
        core::setWhiteBalanceFromPoint(m_workspace, photo, revision, point, radius, Actor::Ai, done());
    }
    void autoWhiteBalance(const model::PhotoId & photo) override
    {
        core::autoWhiteBalance(m_workspace, photo, Actor::Ai, done());
    }
    void undo(const model::PhotoId & photo) override
    {
        core::undo(m_workspace, photo, done());
    }
    void redo(const model::PhotoId & photo) override
    {
        core::redo(m_workspace, photo, done());
    }
    void goToHistory(const model::PhotoId & photo, size_t position) override
    {
        core::goTo(m_workspace, photo, position, done());
    }
    void copySettings(const model::PhotoId & from, const model::PhotoId & to,
        const std::set<model::ParamId> & settings) override
    {
        core::copySettings(m_workspace, from, to, settings, Actor::Ai, done());
    }
private:
    static core::CommandDone done()
    {
        return [](const auto & result) { EXPECT_TRUE(result) << result.error().message; };
    }

    core::Workspace & m_workspace;
};

inline core::Value paramValue(const model::ParamValue & value)
{
    if (const auto * curve = std::get_if<color::ToneCurve>(&value))
    {
        core::Value::List points;
        for (const Eigen::Vector2f & point : curve->points)
            points.push_back(core::Value::Object{{"x", point.x()}, {"y", point.y()}});
        return points;
    }
    return std::visit([]<typename T>(const T & v) -> core::Value {
        if constexpr (std::is_same_v<T, color::ToneCurve>)
            return {};
        else
            return v;
    }, value);
}

/// Sends commands by name. Another way to send them, such as MCP, needs only another function.
class NamedClient : public Client
{
public:
    using Send = std::function<void(const std::string & command, core::Value::Object arguments)>;

    explicit NamedClient(Send send) : m_send(std::move(send)) {}

    void setParams(const model::PhotoId & photo, const model::EditPatch & patch) override
    {
        core::Value::Object params;
        for (const auto & [id, value] : patch.values)
            params.push_back({std::string(core::findParam(id)->name), paramValue(value)});
        send("set_params", {{"photo", path(photo)}, {"params", params}});
    }
    void resetParams(const model::PhotoId & photo, const std::set<model::ParamId> & params) override
    {
        send("reset_params", {{"photo", path(photo)}, {"params", names(params)}});
    }
    void setToneCurve(const model::PhotoId & photo, const color::ToneCurve & curve) override
    {
        send("set_tone_curve", {{"photo", path(photo)}, {"points", paramValue(curve)}});
    }
    void setProfile(const model::PhotoId & photo, const std::string & profile) override
    {
        send("set_profile", {{"photo", path(photo)}, {"profile", profile}});
    }
    void setWhiteBalanceFromPoint(const model::PhotoId & photo, uint64_t revision, model::Point point,
        float radius) override
    {
        send("set_white_balance_from_point", {{"photo", path(photo)}, {"revision", revision}, {"x", point.x},
                                              {"y", point.y}, {"radius", radius}});
    }
    void autoWhiteBalance(const model::PhotoId & photo) override
    {
        send("auto_white_balance", {{"photo", path(photo)}});
    }
    void undo(const model::PhotoId & photo) override
    {
        send("undo", {{"photo", path(photo)}});
    }
    void redo(const model::PhotoId & photo) override
    {
        send("redo", {{"photo", path(photo)}});
    }
    void goToHistory(const model::PhotoId & photo, size_t position) override
    {
        send("go_to_history", {{"photo", path(photo)}, {"position", position}});
    }
    void copySettings(const model::PhotoId & from, const model::PhotoId & to,
        const std::set<model::ParamId> & settings) override
    {
        send("copy_settings", {{"from", path(from)}, {"to", path(to)}, {"settings", names(settings)}});
    }

    std::set<std::string> used;
private:
    static std::string path(const model::PhotoId & photo)
    {
        return core::toUtf8(photo.path);
    }
    static core::Value names(const std::set<model::ParamId> & params)
    {
        core::Value::List result;
        for (const model::ParamId id : params)
            result.push_back(core::findParam(id)->name);
        return result;
    }
    void send(const std::string & command, core::Value::Object arguments)
    {
        used.insert(command);
        m_send(command, std::move(arguments));
    }

    Send m_send;
};

/// Uses every changing command at least once. The test finishes all work in settle, also the probe of the renderer.
/// The revision comes from the function, because each run of the program counts from another number.
inline void runParityScript(Client & client, const std::function<void()> & settle,
    const std::function<uint64_t(const model::PhotoId &)> & revision)
{
    const color::ToneCurve curve{{{0.0f, 0.1f}, {0.33333334f, 0.4f}, {1.0f, 0.9f}}};
    client.setParams(A, {{{param::exposure, 0.7f}, {param::shadows, -33.3f}}});
    client.setToneCurve(A, curve);
    client.setProfile(A, "Neutral look@1");
    settle();
    client.setWhiteBalanceFromPoint(A, revision(A), {0.25f, 0.7f}, 0.01f);
    settle();
    client.setParams(A, {{{param::temperature, 4321.123f}, {param::white_balance_mode, "custom"}}});
    client.copySettings(A, B, {param::profile, param::tint, param::tone_curve, param::exposure});
    client.setParams(B, {{{param::exposure, -1.0f / 3.0f}, {param::tone_curve, color::ToneCurve()}}});
    client.resetParams(A, {param::temperature, param::shadows});
    client.undo(B);
    client.undo(B);
    client.redo(B);
    client.goToHistory(A, 2);
    client.setParams(A, {{{param::white_balance_mode, "as_shot"}, {param::exposure, 2.0f}}});
    client.goToHistory(A, 1);
    client.redo(A);
    client.autoWhiteBalance(B);
    settle();
}

struct PhotoEdits
{
    std::vector<std::pair<model::EditState, Actor>> history;
    size_t position = 0;

    bool operator==(const PhotoEdits &) const = default;
};

inline PhotoEdits editsOf(const core::Document & document)
{
    PhotoEdits result{{}, document.history().position()};
    for (const core::HistoryEntry & entry : document.history().entries())
        result.history.push_back({*entry.state, entry.actor});
    return result;
}
