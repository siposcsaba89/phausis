#include "core/commands.h"

#include <cmath>
#include <utility>
#include <color/conversion.h>
#include "core/edit_rules.h"
#include "exceptions.h"
#include "jpeg_preview.h"

namespace core
{
namespace
{
using model::ParamId;

const int PREVIEW_QUALITY = 90;
const float ROUNDING = 1e-5f; /// of a part that was calculated to end at the border

std::unexpected<model::Error> error(model::ErrorCode code, const char * message)
{
    return std::unexpected(model::Error{code, message});
}

std::unexpected<model::Error> stale()
{
    return error(model::ErrorCode::StaleRevision, "the image has changed, render it again");
}

void finish(Command & command, const Document & document, const model::Result<CommitResult> & result)
{
    if (result)
        command.finish(CommandResult{*result == CommitResult::Added, document.revision()});
    else
        command.finish(std::unexpected(result.error()));
}

void move(Workspace & workspace, model::PhotoId photo, std::function<bool(Document &)> step, CommandDone done)
{
    workspace.submit({std::move(photo)}, [step = std::move(step)](Command & command) {
        Document & document = command.document();
        if (const auto editable = document.checkEditable(); !editable)
            return command.finish(std::unexpected(editable.error()));
        const bool moved = step(document);
        command.finish(CommandResult{moved, document.revision()});
    }, std::move(done));
}

bool isSameCamera(const CopiedSettings & copied, const Document & document)
{
    return copied.make == document.info().metadata.make && copied.model == document.info().metadata.model;
}

void copyWhiteBalance(const model::WhiteBalance & from, model::EditPatch & patch)
{
    if (from.custom)
    {
        setValue(patch, ParamId::temperature, from.custom->temperature);
        setValue(patch, ParamId::tint, from.custom->tint);
    }
    else
        setValue(patch, ParamId::white_balance_mode, std::string(AS_SHOT));
}

void copyNoiseReduction(const model::EditState & from, model::EditPatch & patch)
{
    if (from.detail.noise_reduction == model::NoiseReduction::Custom)
    {
        setValue(patch, ParamId::brightness_noise, from.detail.brightness_noise);
        setValue(patch, ParamId::colour_noise, from.detail.colour_noise);
    }
    else
        setValue(patch, ParamId::noise_reduction, *storedValue(from, ParamId::noise_reduction));
}

bool isShare(float value)
{
    return value >= 0.0f && value <= 1.0f;
}

void applyNeutral(Command & command, const Eigen::Vector3f & neutral, Action action, Origin origin)
{
    Document & document = command.document();
    if (!neutral.allFinite() || neutral.minCoeff() <= 0.0f)
        return command.finish(error(model::ErrorCode::InvalidValue, "the point has no usable colour"));
    const auto profile = document.profiles().findOrDefault(document.state()->profile);
    const color::ColorTemperature result = color::cameraNeutralToXy(neutral, profile->T_ColorMatrices[0],
        profile->T_ColorMatrices[1], profile->calibration_temperatures[0], profile->calibration_temperatures[1]);
    if (!std::isfinite(result.temperature()) || !std::isfinite(result.tint()) || result.temperature() <= 0.0f)
        return command.finish(error(model::ErrorCode::InvalidValue, "the point is too far from grey"));
    finish(command, document, document.applyMeasured(
        {{{ParamId::temperature, result.temperature()}, {ParamId::tint, result.tint()}}}, action, origin.actor, origin.group));
}
}

void load(Workspace & workspace, model::PhotoId photo, CommandDone done)
{
    workspace.submit({std::move(photo)}, [](Command & command) {
        command.finish(CommandResult{false, command.document().revision()});
    }, std::move(done));
}

void apply(Workspace & workspace, model::PhotoId photo, model::EditPatch patch, Action action, Origin origin,
    CommandDone done)
{
    workspace.submit({std::move(photo)}, [=](Command & command) {
        Document & document = command.document();
        finish(command, document, document.apply(patch, action, origin.actor, origin.group));
    }, std::move(done));
}

void commit(Workspace & workspace, std::shared_ptr<EditSession> session, CommandDone done)
{
    std::vector<model::PhotoId> photos;
    if (session && session->isOpen())
        photos.push_back(session->photo());
    workspace.submit(std::move(photos), [session](Command & command) {
        if (!session || !session->isOpen())
            return command.finish(error(model::ErrorCode::Cancelled, "the edit session has ended"));
        const auto result = session->commit();
        finish(command, command.document(), result);
    }, std::move(done));
}

void undo(Workspace & workspace, model::PhotoId photo, CommandDone done)
{
    move(workspace, std::move(photo), &Document::undo, std::move(done));
}

void redo(Workspace & workspace, model::PhotoId photo, CommandDone done)
{
    move(workspace, std::move(photo), &Document::redo, std::move(done));
}

void undoGroup(Workspace & workspace, model::PhotoId photo, GroupId group, CommandDone done)
{
    move(workspace, std::move(photo), [group](Document & document) {
        return document.history().current().group == group && document.undo();
    }, std::move(done));
}

void redoGroup(Workspace & workspace, model::PhotoId photo, GroupId group, CommandDone done)
{
    move(workspace, std::move(photo), [group](Document & document) {
        const size_t next = document.history().position() + 1;
        const std::vector<HistoryEntry> & entries = document.history().entries();
        return next < entries.size() && entries[next].group == group && document.redo();
    }, std::move(done));
}

void goTo(Workspace & workspace, model::PhotoId photo, size_t history_position, CommandDone done)
{
    workspace.submit({std::move(photo)}, [history_position](Command & command) {
        Document & document = command.document();
        const uint64_t before = document.revision();
        if (const auto moved = document.goTo(history_position); !moved)
            return command.finish(std::unexpected(moved.error()));
        command.finish(CommandResult{document.revision() != before, document.revision()});
    }, std::move(done));
}

void reset(Workspace & workspace, model::PhotoId photo, std::set<ParamId> settings, Origin origin, CommandDone done)
{
    workspace.submit({std::move(photo)}, [settings = std::move(settings), origin](Command & command) {
        Document & document = command.document();
        const model::EditPatch patch = resetPatch(settings, *document.state(), document.profiles());
        finish(command, document, document.applyMeasured(patch, Operation::ResetSettings, origin.actor, origin.group));
    }, std::move(done));
}

void copySettings(Workspace & workspace, model::PhotoId from, model::PhotoId to, std::set<ParamId> settings,
    Origin origin, CommandDone done)
{
    workspace.submit({std::move(from), std::move(to)}, [settings = std::move(settings), origin, &workspace](Command & command) {
        const auto copied = takeSettings(command.document(0), settings);
        if (!copied)
            return command.finish(std::unexpected(copied.error()));
        pasteSettings(workspace, command, command.document(1), *copied, origin);
    }, std::move(done));
}

model::Result<CopiedSettings> takeSettings(const Document & document, std::set<ParamId> settings)
{
    if (document.isOnlyShown())
        return std::unexpected(document.checkEditable().error());
    const model::Metadata & metadata = document.info().metadata;
    return CopiedSettings{document.state(), std::move(settings), metadata.make, metadata.model};
}

namespace
{
void finishPaste(Command & command, Document & target, const model::EditPatch & patch, const std::string & preset, Origin origin,
    CommandResult result)
{
    const auto applied = preset.empty() ? target.applyMeasured(patch, Operation::CopySettings, origin.actor, origin.group) :
        target.applyMeasured(patch, Operation::ApplyPreset, origin.actor, origin.group, presetLabel(preset));
    if (!applied)
        return command.finish(std::unexpected(applied.error()));
    result.changed = *applied == CommitResult::Added;
    result.revision = target.revision();
    command.finish(std::move(result));
}
}

void pasteSettings(Workspace & workspace, Command & command, Document & target, const CopiedSettings & copied, Origin origin)
{
    const model::EditState & state = *copied.state;
    model::EditPatch patch;
    CommandResult result;
    bool finds_sources = false;
    for (const ParamId id : copied.settings)
    {
        switch (id)
        {
        case ParamId::profile:
            if (isSameCamera(copied, target) && target.profiles().find(state.profile))
                setValue(patch, id, color::toString(state.profile));
            else
                result.skipped.push_back(id);
            break;
        case ParamId::spots:
            if (!state.spots.empty() && !isSameCamera(copied, target))
                result.skipped.push_back(id);
            else if (state.spots != target.state()->spots)
            {
                setValue(patch, id, state.spots);
                finds_sources = !state.spots.empty() && target.checkEditable();
            }
            break;
        case ParamId::white_balance_mode:
        case ParamId::temperature:
        case ParamId::tint: copyWhiteBalance(state.white_balance, patch); break;
        case ParamId::noise_reduction:
        case ParamId::brightness_noise:
        case ParamId::colour_noise: copyNoiseReduction(state, patch); break;
        case ParamId::vibrance:
        case ParamId::saturation:
        case ParamId::exposure:
        case ParamId::contrast:
        case ParamId::highlights:
        case ParamId::shadows:
        case ParamId::whites:
        case ParamId::blacks:
        case ParamId::tone_curve:
        case ParamId::sharpening:
        case ParamId::highlight_repair:
        case ParamId::fringe_correction:
        case ParamId::distortion_correction:
        case ParamId::vignetting_correction:
        case ParamId::crop:
        case ParamId::angle:
        case ParamId::turn: setValue(patch, id, *storedValue(state, id)); break;
        }
    }
    if (!finds_sources)
        return finishPaste(command, target, patch, copied.preset, origin, std::move(result));
    model::Spots spots = state.spots;
    std::vector<size_t> all;
    for (model::Spot & spot : spots)
    {
        spot.own_source = false;
        all.push_back(all.size());
    }
    using Found = model::Result<model::Spots>;
    workspace.renderer().chooseSources(target.photo(), std::move(spots), std::move(all), model::Priority::Export,
        command.continueWith<Found>([&target, patch = std::move(patch), preset = copied.preset, origin, result = std::move(result)](
            Command & command, Found found) mutable {
            if (!found)
                return command.finish(std::unexpected(found.error()));
            setValue(patch, ParamId::spots, std::move(*found));
            finishPaste(command, target, patch, preset, origin, std::move(result));
        }));
}

void pasteSettings(Workspace & workspace, model::PhotoId photo, CopiedSettings copied, Origin origin, CommandDone done)
{
    workspace.submit({std::move(photo)}, [copied = std::move(copied), origin, &workspace](Command & command) {
        pasteSettings(workspace, command, command.document(), copied, origin);
    }, std::move(done));
}

void setWhiteBalanceFromPoint(Workspace & workspace, model::PhotoId photo, uint64_t revision, model::Point point,
    float radius, Origin origin, CommandDone done)
{
    workspace.submit({photo}, [=, &workspace](Command & command) {
        const Document & document = command.document();
        if (const auto editable = document.checkEditable(); !editable)
            return command.finish(std::unexpected(editable.error()));
        if (!document.isSameImage(revision))
            return command.finish(stale());
        if (!isShare(point.x) || !isShare(point.y) || !isShare(radius) || radius == 0.0f)
            return command.finish(error(model::ErrorCode::InvalidValue,
                "x, y and radius must be from 0 to 1, and radius above 0"));
        const Eigen::Vector2f on_sensor = document.geometry().imageToSensor({point.x, point.y});
        workspace.renderer().probe(photo, {on_sensor.x(), on_sensor.y()}, radius,
            command.continueWith<model::Result<Eigen::Vector3f>>(
                [origin](Command & command, model::Result<Eigen::Vector3f> neutral) {
                    if (!neutral)
                        return command.finish(std::unexpected(neutral.error()));
                    applyNeutral(command, *neutral, Operation::WhiteBalancePoint, origin);
                }));
    }, std::move(done));
}

void setCrop(Workspace & workspace, model::PhotoId photo, uint64_t revision, model::Rect part, Origin origin,
    CommandDone done)
{
    workspace.submit({std::move(photo)}, [=](Command & command) {
        Document & document = command.document();
        if (const auto editable = document.checkEditable(); !editable)
            return command.finish(std::unexpected(editable.error()));
        if (!document.isSameImage(revision))
            return command.finish(stale());
        if (!isShare(part.x) || !isShare(part.y) || !(part.width > 0.0f) || !(part.height > 0.0f) ||
            !(part.x + part.width <= 1.0f + ROUNDING) || !(part.y + part.height <= 1.0f + ROUNDING))
            return command.finish(error(model::ErrorCode::InvalidValue,
                "the crop must be inside the image, from 0 to 1, and not empty"));
        const color::Crop crop = document.geometry().cropTo({part.x, part.y, part.width, part.height});
        finish(command, document, document.apply({{{ParamId::crop, crop}}}, Operation::SetCrop, origin.actor, origin.group));
    }, std::move(done));
}

void autoWhiteBalance(Workspace & workspace, model::PhotoId photo, Origin origin, CommandDone done)
{
    using Facts = model::Result<model::PhotoFacts>;
    workspace.submit({photo}, [=, &workspace](Command & command) {
        if (!workspace.services().analysis)
            return command.finish(error(model::ErrorCode::Unsupported, "this program cannot analyse photos"));
        if (const auto editable = command.document().checkEditable(); !editable)
            return command.finish(std::unexpected(editable.error()));
        const auto resume = command.continueWith<Facts>([origin](Command & command, Facts facts) {
            if (!facts)
                return command.finish(std::unexpected(facts.error()));
            if (!facts->estimated_neutral)
                return command.finish(error(model::ErrorCode::InvalidValue, "the photo is too dark to find its white balance"));
            applyNeutral(command, *facts->estimated_neutral, Operation::AutoWhiteBalance, origin);
        });
        workspace.services().workers->run(WorkKind::Load, [photo, resume, analysis = workspace.services().analysis] {
            resume(withoutExceptions([&] { return analysis->analyse(photo); }));
        });
    }, std::move(done));
}

void renderPreview(Workspace & workspace, model::PhotoId photo, PreviewOptions options,
    std::function<void(model::Result<Preview>)> done)
{
    using Rendered = std::shared_ptr<model::Result<model::RenderResult>>;
    using Encoded = model::Result<std::vector<std::byte>>;
    const auto preview = std::make_shared<Preview>();
    workspace.submit({std::move(photo)}, [&workspace, options, preview](Command & command) {
        if (!workspace.services().writer)
            return command.finish(error(model::ErrorCode::Unsupported, "this program cannot write images"));
        const Document & document = command.document();
        preview->revision = document.revision();
        const auto encode = [&workspace, preview](Command & command, Rendered rendered) {
            if (!*rendered)
                return command.finish(std::unexpected(rendered->error()));
            preview->size = (*rendered)->image.size;
            preview->statistics = (*rendered)->statistics;
            preview->detail_skipped = (*rendered)->detail_skipped;
            preview->fringes_corrected = (*rendered)->fringes_corrected;
            const auto finish = [preview](Command & command, Encoded jpeg) {
                if (!jpeg)
                    return command.finish(std::unexpected(jpeg.error()));
                preview->jpeg = std::move(*jpeg);
                command.finish(CommandResult{false, preview->revision});
            };
            workspace.services().workers->run(WorkKind::Save, [rendered, writer = workspace.services().writer,
                resume = command.continueWith<Encoded>(finish)] {
                resume(withoutExceptions([&] { return writer->encodeJpeg((*rendered)->image, {PREVIEW_QUALITY}); }));
            });
        };
        if (document.isOnlyShown())
            return workspace.services().workers->run(WorkKind::Load, [photo = document.photo(), info = document.info(), options,
                source = workspace.services().source, resume = command.continueWith<Rendered>(encode)] {
                resume(std::make_shared<model::Result<model::RenderResult>>(withoutExceptions([&] {
                    return readJpegPart(*source, photo, info, options.region, options.longest_side);
                })));
            });
        workspace.renderer().render(
            document.imageRequest(options.region, options.longest_side, model::Priority::VisiblePreview),
            [resume = command.continueWith<Rendered>(encode)](model::Result<model::RenderResult> result) {
                resume(std::make_shared<model::Result<model::RenderResult>>(std::move(result)));
            });
    }, [preview, done = std::move(done)](const model::Result<CommandResult> & result) {
        if (!done)
            return;
        if (result)
            done(std::move(*preview));
        else
            done(std::unexpected(result.error()));
    });
}

void listPhotos(Workspace & workspace, std::filesystem::path folder,
    std::function<void(model::Result<std::vector<ListedPhoto>>)> done)
{
    using Listed = model::Result<std::vector<ListedPhoto>>;
    const auto photos = std::make_shared<std::vector<ListedPhoto>>();
    workspace.submit({}, [&workspace, folder = std::move(folder), photos](Command & command) {
        const auto finish = [&workspace, photos](Command & command, Listed listed) {
            if (!listed)
                return command.finish(std::unexpected(listed.error()));
            for (ListedPhoto & photo : *listed)
                if (const Document * document = workspace.find(photo.photo))
                {
                    photo.has_edit = document->hasEdit();
                    photo.mark = document->mark();
                }
            *photos = std::move(*listed);
            command.finish(CommandResult());
        };
        workspace.services().workers->run(WorkKind::Load, [folder, files = workspace.services().files,
            resume = command.continueWith<Listed>(finish)] {
            resume(withoutExceptions([&] { return files->listPhotos(folder); }));
        });
    }, [photos, done = std::move(done)](const model::Result<CommandResult> & result) {
        if (!done)
            return;
        if (result)
            done(std::move(*photos));
        else
            done(std::unexpected(result.error()));
    });
}
}
