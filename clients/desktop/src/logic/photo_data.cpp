#include "logic/photo_data.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <string_view>
#include <utility>
#include <core/file_system.h>
#include <model/geometry.h>
#include "logic/file_messages.h"

namespace desktop
{
namespace
{
constexpr double LONGEST_FRACTION = 0.29; /// seconds; cameras show longer times as 0.3 s

CaptureData dataOf(const model::PhotoInfo & info)
{
    const Eigen::Vector2i size = model::geometryOf(info, {}).imageSize();
    return {info.metadata, {size.x(), size.y()}};
}

std::optional<CaptureData> readData(model::PhotoSource & source, const model::PhotoId & photo)
{
    try
    {
        if (const auto info = source.readInfo(photo))
            return dataOf(*info);
    }
    catch (const std::exception &)
    {
    }
    return std::nullopt;
}

bool startsWith(std::string_view text, std::string_view start)
{
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
    return text.size() >= start.size() && std::ranges::equal(text.substr(0, start.size()), start, {}, lower, lower);
}

std::string shortNumber(const Texts & texts, double value)
{
    const double rounded = std::round(value * 10.0) / 10.0;
    return texts.number(rounded, rounded == std::round(rounded) ? 0 : 1);
}
}

PhotoData::PhotoData(core::Workspace & workspace, std::function<void()> on_change) :
    m_workspace(workspace), m_on_change(std::move(on_change))
{
}

void PhotoData::show(const catalog::FileStamp * file)
{
    if (!file)
    {
        if (m_file)
            ++*m_wanted;
        m_file.reset();
        m_data.reset();
        m_is_known = false;
        m_read_at.reset();
        return;
    }
    if (m_file == *file)
        return;
    m_file = *file;
    m_is_known = false;
    ++*m_wanted;
    if (const core::Document * document = m_workspace.find({file->path}))
        take(dataOf(document->info()));
    else
        m_read_at = m_workspace.services().now() + PAUSE;
}

void PhotoData::update()
{
    if (m_read_at && *m_read_at <= m_workspace.services().now())
        read();
}

void PhotoData::read()
{
    m_read_at.reset();
    const auto answer = m_workspace.onMainThread<std::optional<CaptureData>>(
        [this, alive = std::weak_ptr(m_alive), number = m_wanted->load()](std::optional<CaptureData> data) {
            if (alive.lock() && number == *m_wanted)
                take(std::move(data));
        });
    m_drives.run(m_file->path, [source = m_workspace.services().source, photo = model::PhotoId{m_file->path},
        wanted = m_wanted, number = m_wanted->load(), answer] {
        if (number == *wanted)
            answer(readData(*source, photo));
    });
}

void PhotoData::take(std::optional<CaptureData> data)
{
    m_data = std::move(data);
    m_is_known = true;
    m_read_at.reset();
    m_on_change();
}

std::optional<core::Time> PhotoData::nextDeadline() const
{
    return m_read_at;
}

bool PhotoData::isIdle() const
{
    return !m_file || m_is_known;
}

const std::optional<CaptureData> & PhotoData::data() const
{
    return m_data;
}

bool PhotoData::isKnown(const catalog::FileStamp & file) const
{
    return m_is_known && m_file == file;
}

std::string shutterText(const Texts & texts, double seconds)
{
    if (seconds < LONGEST_FRACTION)
        return texts("format.fraction_of_second", {{"number", std::to_string(std::lround(1.0 / seconds))}});
    return texts("format.seconds", {{"number", seconds < 10.0 ? shortNumber(texts, seconds) : texts.number(seconds, 0)}});
}

std::string cameraName(const model::Metadata & metadata)
{
    const std::string maker = metadata.make.substr(0, metadata.make.find(' '));
    if (metadata.model.empty() || startsWith(metadata.model, maker))
        return metadata.model;
    return maker + " " + metadata.model;
}

void describePhotoData(WindowContent & content, const Texts & texts, const Gallery & gallery, const PhotoData & data)
{
    if (gallery.positionOf(gallery.current()) < 0)
        return;
    const GalleryPhoto & photo = gallery.photos()[size_t(gallery.current())];
    const bool is_known = data.isKnown(photo.stamp);
    content.info_name = photo.name;
    content.info_edited = photo.is_edited;
    content.info_raw_jpeg = photo.has_jpeg;
    if (content.in_gallery)
    {
        content.rating = photo.mark.rating;
        content.is_picked = photo.mark.flag == core::Flag::Picked;
        content.is_rejected = photo.mark.flag == core::Flag::Rejected;
    }
    const auto add = [&](std::string_view label, std::string value) {
        if (!value.empty())
            content.info_rows.push_back({texts(label), std::move(value)});
    };
    // While the photo is being read the lines of the one before stay without their values, so nothing jumps.
    const auto addRead = [&](std::string_view label, std::string value) {
        if (!value.empty())
            content.info_rows.push_back({texts(label), is_known ? std::move(value) : std::string()});
    };
    const auto text = [&](std::string_view key, double value) {
        return texts(key, {{"number", shortNumber(texts, value)}});
    };
    if (photo.capture_time)
        add("info.time", texts.date(*photo.capture_time));
    if (const std::optional<CaptureData> & read = data.data())
    {
        const model::Metadata & metadata = read->metadata;
        addRead("info.camera", cameraName(metadata));
        addRead("info.lens", metadata.lens);
        if (metadata.focal_length)
            addRead("info.focal_length", text("format.millimetres", *metadata.focal_length));
        if (metadata.shutter_seconds)
            addRead("info.shutter", shutterText(texts, *metadata.shutter_seconds));
        if (metadata.aperture)
            addRead("info.aperture", text("format.aperture", *metadata.aperture));
        if (metadata.iso)
            addRead("info.iso", std::to_string(*metadata.iso));
        if (read->size.width > 0)
            addRead("info.size", texts("format.pixels", {{"width", std::to_string(read->size.width)},
                {"height", std::to_string(read->size.height)}}));
    }
    add("info.file_size", sizeText(texts, photo.stamp.size));
    add("info.folder", core::toUtf8(photo.stamp.path.parent_path()));
}
}
