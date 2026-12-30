#include "photo_commands.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <string>
#include <utility>
#include "command_support.h"
#include "core/export.h"
#include "core/jpeg_pairs.h"
#include "edit_format.h"
#include "job_commands.h"
#include "search_commands.h"
#include "text.h"

namespace core
{
namespace
{
std::string_view nameOf(model::LensDataSource source)
{
    switch (source)
    {
    case model::LensDataSource::File: return "file";
    case model::LensDataSource::LensList: return "lens_list";
    case model::LensDataSource::Measured: return "measured";
    }
    std::unreachable();
}

/// The renderer measures the fringes, unless the file tells them. render_preview says what was used in the end.
Value describeLens(const model::LensInfo & lens)
{
    return Value::Object{
        {"fringe_correction", nameOf(lens.fringes && lens.fringes_source == model::LensDataSource::File ?
            model::LensDataSource::File : model::LensDataSource::Measured)},
        {"distortion_correction", lens.distortion ? Value(nameOf(lens.distortion_source)) : Value()},
        {"vignetting_correction", lens.vignetting ? Value(nameOf(lens.vignetting_source)) : Value()}};
}

Value namesOf(const std::vector<std::string> & names)
{
    Value::List list;
    for (const std::string & name : names)
        list.push_back(name);
    return list;
}

Value describePhoto(const Document & document)
{
    const bool is_jpeg = document.isOnlyShown();
    const model::Metadata & metadata = document.info().metadata;
    const model::Size size = document.imageSize();
    const auto numberOrNull = [](const auto & value) { return value ? Value(*value) : Value(); };
    return Value::Object{
        {"name", safeText(toUtf8(document.photo().path.filename()), MAX_TEXT)},
        {"kind", kindOf(document.photo())},
        {"editable", !is_jpeg},
        {"width", size.width},
        {"height", size.height},
        {"make", safeText(metadata.make, MAX_TEXT)},
        {"model", safeText(metadata.model, MAX_TEXT)},
        {"approximate_colours", document.info().colours_are_approximate},
        {"not_applied", namesOf(document.info().not_applied)},
        {"lens", safeText(metadata.lens, MAX_TEXT)},
        {"lens_corrections", is_jpeg ? Value() : describeLens(document.info().lens)},
        {"picture_style", metadata.picture_style ? Value(safeText(*metadata.picture_style, MAX_TEXT)) : Value()},
        {"capture_time", metadata.capture_time ? Value(std::format("{:%Y-%m-%dT%H:%M:%S}", metadata.capture_time->local)) :
            Value()},
        {"iso", numberOrNull(metadata.iso)},
        {"shutter_seconds", numberOrNull(metadata.shutter_seconds)},
        {"aperture", numberOrNull(metadata.aperture)},
        {"focal_length", numberOrNull(metadata.focal_length)},
        {"rating", document.mark().rating},
        {"flag", toText(document.mark().flag)},
    };
}

Value describePhotos(std::vector<ListedPhoto> listed)
{
    Value::List photos;
    for (const ListedPhoto & photo : listed)
        photos.push_back(Value::Object{{"photo", toUtf8(photo.photo.path)}, {"kind", kindOf(photo.photo)},
            {"editable", !isJpegName(photo.photo.path)}, {"has_edit", photo.has_edit}, {"rating", photo.mark.rating}, {"flag", toText(photo.mark.flag)}});
    return Value::Object{{"photos", std::move(photos)}};
}

Value describePreview(Preview preview)
{
    Value histogram;
    if (preview.statistics)
    {
        const auto & [red, green, blue] = preview.statistics->histogram;
        const auto toList = [](const auto & bins) { return Value::List(bins.begin(), bins.end()); };
        histogram = Value::Object{{"red", toList(red)}, {"green", toList(green)}, {"blue", toList(blue)}};
    }
    return Value::Object{
        {"image", std::move(preview.jpeg)},
        {"mime_type", "image/jpeg"},
        {"width", preview.size.width},
        {"height", preview.size.height},
        {"revision", preview.revision},
        {"clipped_share", preview.statistics ? Value(preview.statistics->clipped_share) : Value()},
        {"histogram", std::move(histogram)},
        {"detail_skipped", preview.detail_skipped},
        {"fringe_correction", preview.fringes_corrected ? Value(nameOf(*preview.fringes_corrected)) : Value()},
    };
}

ArgumentInfo longestSide(std::string description, bool required)
{
    return {"longest_side", std::move(description), ArgumentType::Integer, required, 16.0, 65535.0};
}

ArgumentInfo regionArgument()
{
    ArgumentInfo region{"region", "Part of the upright image, 0 to 1 of its width and height. Without it the whole image.",
        ArgumentType::Object, false};
    for (const char * name : {"x", "y", "width", "height"})
        region.content.push_back({name, "", ArgumentType::Number, true, 0.0, 1.0});
    return region;
}
}

std::vector<CommandInfo> photoCommands()
{
    return {
        {"list_photos", "The photos directly in a folder, sorted by name, with their rating and flag, and whether each has a saved edit. "
            "kind is raw, or jpeg for a JPEG without a raw file, which can be viewed, rated, moved and renamed but not edited or exported (editable is false).",
            {{"folder", "Full path of the folder", ArgumentType::Folder}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                listPhotos(workspace, Arguments(values).folder("folder"), withValue(std::move(done), describePhotos));
            }, true},
        {"get_photo_info", "Size of the finished image with its crop, camera, lens, picture style, capture time, exposure, rating and flag of a photo. "
            "kind is raw or jpeg, and only a raw photo is editable. approximate_colours is true when the colours of the camera were not "
            "measured, so that the built-in profile is only an estimate. not_applied lists necessary corrections of a DNG file that Phausis cannot make.", {onePhoto()}, readHandler<describePhoto, Kinds::All>, true},
    };
}

std::vector<CommandInfo> pictureCommands()
{
    return {
        {"render_preview", "The photo with its current edit as a JPEG, with a histogram, the share of clipped pixels from 0 "
            "to 1, and the revision that commands with a position need. detail_skipped: the graphics memory is too small "
            "for the noise reduction and the sharpening. fringe_correction: where its data comes from, null when it is off or "
            "could not be measured in this photo. A JPEG without a raw file is shown as it is.",
            {onePhoto(), longestSide("Width or height in pixels, whichever is larger. A photo is never enlarged.", true),
             regionArgument()},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                PreviewOptions options{static_cast<int32_t>(arguments.integer("longest_side"))};
                if (arguments.has("region"))
                {
                    const Arguments region = arguments.object("region");
                    options.region = {region.number("x"), region.number("y"), region.number("width"),
                        region.number("height")};
                }
                renderPreview(workspace, arguments.photo("photo"), options, withValue(std::move(done), describePreview));
            }, true},
        {"export_start", "Starts to write photos with their edits as JPEG or TIFF files and returns the job. See job_status. A file "
            "with the same name is kept, and the new one gets a number. detail_skipped in the result: the graphics memory was too small for the "
            "noise reduction and the sharpening.",
            {manyPhotos(),
             {"folder", "Full path of an existing folder for the files", ArgumentType::Folder},
             longestSide("Largest width or height in pixels. Without it the size of the photo.", false),
             {.name = "format", .description = "jpeg, or tiff with 16 bits per colour and without loss, for editing in other "
              "programs. Without it jpeg.", .required = false, .allowed = {"jpeg", "tiff"}},
             {.name = "colours", .description = "Colour space of the files, with its profile in them: srgb is right everywhere, display-p3 is for new phones and "
              "wide screens, adobe-rgb for print shops that ask for it, prophoto for editing in other programs and only with tiff. Photos with a "
              "camera look gain little. Without it srgb.", .required = false, .allowed = {"srgb", "display-p3", "adobe-rgb", "prophoto"}},
             {"quality", "JPEG quality, 99 without it", ArgumentType::Integer, false, 1.0, 100.0},
             {"replace", "Replace files that Phausis exported before and nobody has changed since. Without it false.",
              ArgumentType::Boolean, false}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                ExportOptions options{arguments.folder("folder")};
                if (arguments.has("longest_side"))
                    options.longest_side = static_cast<int32_t>(arguments.integer("longest_side"));
                if (arguments.has("format") && arguments.text("format") == "tiff")
                    options.image = model::TiffOptions{};
                else if (arguments.has("quality"))
                    options.image = model::JpegOptions{.quality = static_cast<int>(arguments.integer("quality"))};
                if (arguments.has("colours"))
                    options.colours = std::ranges::find(color::OUTPUT_SPACE_NAMES, arguments.text("colours"),
                        [](const auto & known) { return known.second; })->first;
                options.replace = arguments.has("replace") && arguments.boolean("replace");
                answerWithJob(workspace, [&workspace, photos = arguments.photos("photos"), options] {
                    return startExport(workspace, photos, options);
                }, std::move(done));
            }, false, true, true},
    };
}
}
