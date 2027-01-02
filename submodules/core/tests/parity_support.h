#pragma once

#include <format>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <core/command_list.h>
#include <core/param_list.h>
#include <core/photo_changes.h>
#include <core/spots.h>
#include <core/local_adjustments.h>
#include <core/presets.h>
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
    virtual void setCrop(const model::PhotoId & photo, uint64_t revision, model::Rect part) = 0;
    virtual void addSpot(const model::PhotoId & photo, uint64_t revision, model::Point centre, float radius) = 0;
    virtual void moveSpot(const model::PhotoId & photo, uint64_t revision, size_t index, model::Point centre, model::Point source) = 0;
    virtual void removeSpot(const model::PhotoId & photo, uint64_t revision, size_t index) = 0;
    virtual void addGradient(const model::PhotoId & photo, uint64_t revision, model::LinearShape shape, float exposure) = 0;
    virtual void addGradient(const model::PhotoId & photo, uint64_t revision, model::RadialShape shape, float shadows) = 0;
    virtual void changeGradient(const model::PhotoId & photo, uint64_t revision, size_t index, model::Point end, float saturation) = 0;
    virtual void removeGradient(const model::PhotoId & photo, uint64_t revision, size_t index) = 0;
    virtual void autoWhiteBalance(const model::PhotoId & photo) = 0;
    virtual void undo(const model::PhotoId & photo) = 0;
    virtual void redo(const model::PhotoId & photo) = 0;
    virtual void goToHistory(const model::PhotoId & photo, size_t position) = 0;
    virtual void copySettings(const model::PhotoId & from, const model::PhotoId & to,
        const std::set<model::ParamId> & settings) = 0;
    /// The changes of many photos start a job.
    virtual void copySettings(const model::PhotoId & from, const std::vector<model::PhotoId> & photos,
        const std::set<model::ParamId> & settings) = 0;
    virtual void setParams(const std::vector<model::PhotoId> & photos, const model::EditPatch & patch) = 0;
    virtual void resetParams(const std::vector<model::PhotoId> & photos, const std::set<model::ParamId> & params) = 0;
    virtual void autoWhiteBalance(const std::vector<model::PhotoId> & photos) = 0;
    virtual void savePreset(const model::PhotoId & photo, const std::string & name, const std::set<model::ParamId> & settings) = 0;
    virtual void applyPreset(const model::PhotoId & photo, const std::string & name) = 0;
    virtual void applyPreset(const std::vector<model::PhotoId> & photos, const std::string & name) = 0;
    virtual void rate(const std::vector<model::PhotoId> & photos, int rating) = 0;
    virtual void undoGroup(core::GroupId group) = 0;
    virtual void redoGroup(core::GroupId group) = 0;
};

class FunctionClient : public Client
{
public:
    explicit FunctionClient(core::Workspace & workspace) : m_workspace(workspace) {}

    void setParams(const model::PhotoId & photo, const model::EditPatch & patch) override
    {
        core::apply(m_workspace, photo, patch, Operation::SetSeveral, Actor::Ai, done());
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
    void setCrop(const model::PhotoId & photo, uint64_t revision, model::Rect part) override
    {
        core::setCrop(m_workspace, photo, revision, part, Actor::Ai, done());
    }
    void addSpot(const model::PhotoId & photo, uint64_t revision, model::Point centre, float radius) override
    {
        core::addSpot(m_workspace, photo, revision, centre, radius, {}, Actor::Ai, done());
    }
    void moveSpot(const model::PhotoId & photo, uint64_t revision, size_t index, model::Point centre, model::Point source) override
    {
        core::changeSpot(m_workspace, photo, revision, index, {.centre = centre, .source = source}, Actor::Ai, done());
    }
    void removeSpot(const model::PhotoId & photo, uint64_t revision, size_t index) override
    {
        core::removeSpot(m_workspace, photo, revision, index, Actor::Ai, done());
    }
    void addGradient(const model::PhotoId & photo, uint64_t revision, model::LinearShape shape, float exposure) override
    {
        core::addLocalAdjustment(m_workspace, photo, revision, {shape, {.exposure = exposure}}, Actor::Ai, done());
    }
    void addGradient(const model::PhotoId & photo, uint64_t revision, model::RadialShape shape, float shadows) override
    {
        core::addLocalAdjustment(m_workspace, photo, revision, {shape, {.shadows = shadows}}, Actor::Ai, done());
    }
    void changeGradient(const model::PhotoId & photo, uint64_t revision, size_t index, model::Point end, float saturation) override
    {
        core::changeLocalAdjustment(m_workspace, photo, revision, index,
            {.end = end, .settings = {{param::saturation, saturation}}}, Actor::Ai, done());
    }
    void removeGradient(const model::PhotoId & photo, uint64_t revision, size_t index) override
    {
        core::removeLocalAdjustment(m_workspace, photo, revision, index, Actor::Ai, done());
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
    void copySettings(const model::PhotoId & from, const std::vector<model::PhotoId> & photos,
        const std::set<model::ParamId> & settings) override
    {
        core::startCopy(m_workspace, from, photos, settings, Actor::Ai, [](const auto & job) { EXPECT_TRUE(job); });
    }
    void setParams(const std::vector<model::PhotoId> & photos, const model::EditPatch & patch) override
    {
        core::startChange(m_workspace, photos, Actor::Ai, [patch](core::Workspace & workspace, model::PhotoId photo,
            core::Origin origin, core::CommandDone done) {
                core::apply(workspace, photo, patch, Operation::SetSeveral, origin, std::move(done));
            });
    }
    void resetParams(const std::vector<model::PhotoId> & photos, const std::set<model::ParamId> & params) override
    {
        core::startChange(m_workspace, photos, Actor::Ai, [params](core::Workspace & workspace, model::PhotoId photo,
            core::Origin origin, core::CommandDone done) {
                core::reset(workspace, photo, params, origin, std::move(done));
            });
    }
    void autoWhiteBalance(const std::vector<model::PhotoId> & photos) override
    {
        core::startChange(m_workspace, photos, Actor::Ai, core::autoWhiteBalance);
    }
    void savePreset(const model::PhotoId & photo, const std::string & name, const std::set<model::ParamId> & settings) override
    {
        core::savePreset(m_workspace, photo, name, settings, true, [](const auto & saved) { EXPECT_TRUE(saved); });
    }
    void applyPreset(const model::PhotoId & photo, const std::string & name) override
    {
        core::applyPreset(m_workspace, photo, name, Actor::Ai, done());
    }
    void applyPreset(const std::vector<model::PhotoId> & photos, const std::string & name) override
    {
        core::startPreset(m_workspace, name, photos, Actor::Ai, [](const auto & job) { EXPECT_TRUE(job); });
    }
    void rate(const std::vector<model::PhotoId> & photos, int rating) override
    {
        EXPECT_TRUE(core::startMarking(m_workspace, photos, {rating, core::Flag::Picked}));
    }
    void undoGroup(core::GroupId group) override
    {
        EXPECT_TRUE(core::startUndo(m_workspace, group));
    }
    void redoGroup(core::GroupId group) override
    {
        EXPECT_TRUE(core::startRedo(m_workspace, group));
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
    if (const auto * spots = std::get_if<model::Spots>(&value))
    {
        core::Value::List list;
        for (const model::Spot & spot : *spots)
            list.push_back(core::Value::Object{{"x", spot.centre.x}, {"y", spot.centre.y}, {"radius", spot.radius},
                {"source_x", spot.source.x}, {"source_y", spot.source.y}, {"own_source", spot.own_source}});
        return list;
    }
    if (const auto * crop = std::get_if<color::Crop>(&value))
        return core::Value::Object{{"x", crop->x}, {"y", crop->y}, {"width", crop->width}, {"height", crop->height}};
    return std::visit([]<typename T>(const T & v) -> core::Value {
        if constexpr (std::is_same_v<T, color::ToneCurve> || std::is_same_v<T, color::Crop> || std::is_same_v<T, model::Spots> ||
            std::is_same_v<T, model::LocalAdjustments>)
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
        send("set_params", {{"photo", path(photo)}, {"params", valuesOf(patch)}});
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
    void setCrop(const model::PhotoId & photo, uint64_t revision, model::Rect part) override
    {
        send("set_crop", {{"photo", path(photo)}, {"revision", revision}, {"x", part.x}, {"y", part.y},
                          {"width", part.width}, {"height", part.height}});
    }
    void addSpot(const model::PhotoId & photo, uint64_t revision, model::Point centre, float radius) override
    {
        send("add_spot", {{"photo", path(photo)}, {"revision", revision}, {"x", centre.x}, {"y", centre.y}, {"radius", radius}});
    }
    void moveSpot(const model::PhotoId & photo, uint64_t revision, size_t index, model::Point centre, model::Point source) override
    {
        send("change_spot", {{"photo", path(photo)}, {"revision", revision}, {"index", index}, {"x", centre.x}, {"y", centre.y},
                             {"source_x", source.x}, {"source_y", source.y}});
    }
    void removeSpot(const model::PhotoId & photo, uint64_t revision, size_t index) override
    {
        send("remove_spot", {{"photo", path(photo)}, {"revision", revision}, {"index", index}});
    }
    void addGradient(const model::PhotoId & photo, uint64_t revision, model::LinearShape shape, float exposure) override
    {
        send("add_linear_gradient", {{"photo", path(photo)}, {"revision", revision}, {"start_x", shape.start.x}, {"start_y", shape.start.y},
                                     {"end_x", shape.end.x}, {"end_y", shape.end.y}, {"exposure", exposure}});
    }
    void addGradient(const model::PhotoId & photo, uint64_t revision, model::RadialShape shape, float shadows) override
    {
        send("add_radial_gradient", {{"photo", path(photo)}, {"revision", revision}, {"x", shape.centre.x}, {"y", shape.centre.y},
                                     {"radius_x", shape.radius_x}, {"radius_y", shape.radius_y}, {"angle", shape.angle},
                                     {"feather", shape.feather}, {"outside", shape.outside}, {"shadows", shadows}});
    }
    void changeGradient(const model::PhotoId & photo, uint64_t revision, size_t index, model::Point end, float saturation) override
    {
        send("change_local_adjustment", {{"photo", path(photo)}, {"revision", revision}, {"index", index}, {"end_x", end.x},
                                         {"end_y", end.y}, {"saturation", saturation}});
    }
    void removeGradient(const model::PhotoId & photo, uint64_t revision, size_t index) override
    {
        send("remove_local_adjustment", {{"photo", path(photo)}, {"revision", revision}, {"index", index}});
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
    void copySettings(const model::PhotoId & from, const std::vector<model::PhotoId> & photos,
        const std::set<model::ParamId> & settings) override
    {
        send("copy_settings_many", {{"from", path(from)}, {"photos", paths(photos)}, {"settings", names(settings)}});
    }
    void setParams(const std::vector<model::PhotoId> & photos, const model::EditPatch & patch) override
    {
        send("set_params_many", {{"photos", paths(photos)}, {"params", valuesOf(patch)}});
    }
    void resetParams(const std::vector<model::PhotoId> & photos, const std::set<model::ParamId> & params) override
    {
        send("reset_params_many", {{"photos", paths(photos)}, {"params", names(params)}});
    }
    void autoWhiteBalance(const std::vector<model::PhotoId> & photos) override
    {
        send("auto_white_balance_many", {{"photos", paths(photos)}});
    }
    /// It changes no photo, so it is not among the used ones.
    void savePreset(const model::PhotoId & photo, const std::string & name, const std::set<model::ParamId> & settings) override
    {
        m_send("save_preset", {{"photo", path(photo)}, {"name", name}, {"settings", names(settings)}, {"replace", true}});
    }
    void applyPreset(const model::PhotoId & photo, const std::string & name) override
    {
        send("apply_preset", {{"photo", path(photo)}, {"name", name}});
    }
    void applyPreset(const std::vector<model::PhotoId> & photos, const std::string & name) override
    {
        send("apply_preset_many", {{"photos", paths(photos)}, {"name", name}});
    }
    void rate(const std::vector<model::PhotoId> & photos, int rating) override
    {
        send("rate_photos", {{"photos", paths(photos)}, {"rating", rating}, {"flag", "picked"}});
    }
    void undoGroup(core::GroupId group) override
    {
        send("undo_group", {{"group", std::format("{:016x}", uint64_t(group))}});
    }
    void redoGroup(core::GroupId group) override
    {
        send("redo_group", {{"group", std::format("{:016x}", uint64_t(group))}});
    }

    std::set<std::string> used;
private:
    static std::string path(const model::PhotoId & photo)
    {
        return core::toUtf8(photo.path);
    }
    static core::Value paths(const std::vector<model::PhotoId> & photos)
    {
        core::Value::List result;
        for (const model::PhotoId & photo : photos)
            result.push_back(path(photo));
        return result;
    }
    static core::Value valuesOf(const model::EditPatch & patch)
    {
        core::Value::Object params;
        for (const auto & [id, value] : patch.values)
            params.push_back({std::string(core::findParam(id)->name), paramValue(value)});
        return params;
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
/// The revision and the group of a job come from functions, because they differ in each run of the program.
inline void runParityScript(Client & client, const std::function<void()> & settle,
    const std::function<uint64_t(const model::PhotoId &)> & revision,
    const std::function<core::GroupId(uint64_t)> & group_of_job)
{
    const color::ToneCurve curve{{{0.0f, 0.1f}, {0.33333334f, 0.4f}, {1.0f, 0.9f}}};
    client.setParams(A, {{{param::exposure, 0.7f}, {param::shadows, -33.3f}}});
    client.setToneCurve(A, curve);
    client.setProfile(A, "Neutral look@1");
    settle();
    client.setWhiteBalanceFromPoint(A, revision(A), {0.25f, 0.7f}, 0.01f);
    settle();
    client.setParams(A, {{{param::angle, -2.5f}, {param::turn, "90"}, {param::crop, color::Crop{0.1f, 0.0f, 0.7f, 0.9f}}}});
    settle();
    client.setCrop(A, revision(A), {0.25f, 0.1f, 0.5f, 0.6f});
    client.setParams(A, {{{param::temperature, 4321.123f}, {param::white_balance_mode, "custom"}}});
    client.copySettings(A, B, {param::profile, param::tint, param::tone_curve, param::exposure, param::crop, param::turn});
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

    client.copySettings(A, {B, C}, {param::exposure, param::tint, param::tone_curve});
    settle();
    client.setParams({A, B, C}, {{{param::shadows, 12.5f}}});
    settle();
    client.resetParams({A, C}, {param::exposure});
    settle();
    client.autoWhiteBalance({A, B});
    settle();
    client.undoGroup(group_of_job(2));
    settle();
    client.undoGroup(group_of_job(4));
    settle();
    client.redoGroup(group_of_job(4));
    client.rate({A, C}, 4);
    settle();
    client.rate({C}, 2);
    settle();
    client.undoGroup(group_of_job(9));
    settle();
    client.addSpot(A, revision(A), {0.3f, 0.4f}, 0.01f);
    settle();
    client.addSpot(A, revision(A), {0.6f, 0.7f}, 0.02f);
    settle();
    client.moveSpot(A, revision(A), 0, {0.35f, 0.4f}, {0.5f, 0.55f});
    settle();
    client.removeSpot(A, revision(A), 1);
    settle();
    client.addGradient(A, revision(A), model::LinearShape{{0.5f, 0.1f}, {0.55f, 0.6f}}, -1.5f);
    settle();
    client.addGradient(A, revision(A), model::RadialShape{{0.3f, 0.4f}, 0.2f, 0.1f, 30.0f, 0.7f, true}, 40.0f);
    settle();
    client.changeGradient(A, revision(A), 0, {0.5f, 0.8f}, -20.0f);
    settle();
    client.removeGradient(A, revision(A), 1);
    settle();
    client.savePreset(A, "Parity", {param::tone_curve, param::exposure, param::tint});
    settle();
    client.setParams({A, B}, {{{param::exposure, -3.0f}}});
    settle();
    client.applyPreset(A, "Parity");
    settle();
    client.applyPreset({A, B, C}, "Parity");
    settle();
}

struct PhotoEdits
{
    std::vector<std::pair<model::EditState, Actor>> history;
    size_t position = 0;
    core::Mark mark = {};

    bool operator==(const PhotoEdits &) const = default;
};

inline PhotoEdits editsOf(const core::Document & document)
{
    PhotoEdits result{{}, document.history().position(), document.mark()};
    for (const core::HistoryEntry & entry : document.history().entries())
        result.history.push_back({*entry.state, entry.actor});
    return result;
}
