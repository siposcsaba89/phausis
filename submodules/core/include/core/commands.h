#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <model/edit.h>
#include <model/image.h>
#include <model/photo.h>
#include <model/render.h>
#include "core/edit_session.h"
#include "core/history.h"
#include "core/workspace.h"

namespace core
{
struct PreviewOptions
{
    int32_t longest_side = 1024; /// at most, the image is never enlarged
    model::Rect region = {}; /// of the upright image
};

struct Preview
{
    std::vector<std::byte> jpeg;
    model::Size size;
    std::optional<model::RenderStatistics> statistics;
    bool detail_skipped = false; /// this and the next one: see model::RenderResult
    std::optional<model::LensDataSource> fringes_corrected;
    uint64_t revision = 0; /// for commands with a position in this image
};

/// The settings of a photo at one moment, for photos that get them later.
struct CopiedSettings
{
    std::shared_ptr<const model::EditState> state;
    std::set<model::ParamId> settings;
    std::string make, model; /// of the camera
    std::string preset = {}; /// its name when they come from one
    color::Geometry geometry = {}; /// of the photo
};

/// Loads the photo and changes nothing.
void load(Workspace & workspace, model::PhotoId photo, CommandDone done);
void apply(Workspace & workspace, model::PhotoId photo, model::EditPatch patch, Action action, Origin origin,
    CommandDone done);
/// The session stays open and keeps its preview until its turn comes.
void commit(Workspace & workspace, std::shared_ptr<EditSession> session, CommandDone done);
void undo(Workspace & workspace, model::PhotoId photo, CommandDone done);
void redo(Workspace & workspace, model::PhotoId photo, CommandDone done);
void goTo(Workspace & workspace, model::PhotoId photo, size_t history_position, CommandDone done);
/// Back to the defaults. Temperature or tint alone keeps the other one.
void reset(Workspace & workspace, model::PhotoId photo, std::set<model::ParamId> settings, Origin origin,
    CommandDone done);
/// One step back or forward, only when this undoes or repeats the change of the group. Otherwise nothing changes.
void undoGroup(Workspace & workspace, model::PhotoId photo, GroupId group, CommandDone done);
void redoGroup(Workspace & workspace, model::PhotoId photo, GroupId group, CommandDone done);
/// Any of the three white balance settings stands for all of them. The profile is skipped between different cameras, and so are
/// the spots. They replace those of the other photo and get new sources there. Gradients keep their place in the upright picture.
void copySettings(Workspace & workspace, model::PhotoId from, model::PhotoId to, std::set<model::ParamId> settings,
    Origin origin, CommandDone done);
/// Fails for a JPEG, which has none.
model::Result<CopiedSettings> takeSettings(const Document & document, std::set<model::ParamId> settings);
/// The second half of copySettings().
void pasteSettings(Workspace & workspace, model::PhotoId photo, CopiedSettings copied, Origin origin, CommandDone done);
/// For a command that has the document already. It finishes the command.
void pasteSettings(Workspace & workspace, Command & command, Document & document, const CopiedSettings & copied, Origin origin);
/// The point is on the upright image of the given revision, the radius is a share of the width of the sensor.
void setWhiteBalanceFromPoint(Workspace & workspace, model::PhotoId photo, uint64_t revision, model::Point point,
    float radius, Origin origin, CommandDone done);
/// Leaves only this part of the upright image of the given revision.
void setCrop(Workspace & workspace, model::PhotoId photo, uint64_t revision, model::Rect part, Origin origin,
    CommandDone done);
/// From an estimate of the light in the photo.
void autoWhiteBalance(Workspace & workspace, model::PhotoId photo, Origin origin, CommandDone done);
/// The next commands for the photo wait for it.
void renderPreview(Workspace & workspace, model::PhotoId photo, PreviewOptions options,
    std::function<void(model::Result<Preview>)> done);
/// Loads no photo.
void listPhotos(Workspace & workspace, std::filesystem::path folder,
    std::function<void(model::Result<std::vector<ListedPhoto>>)> done);
}
