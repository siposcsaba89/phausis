#include "core/edit_files.h"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <regex>
#include <string_view>
#include <system_error>
#include <utility>
#include <file_replacing.h>
#include <model/program_name.h>
#include <xmp_marks.h>
#include "core/jpeg_pairs.h"
#include "edit_format.h"
#include "text.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
const size_t FINGERPRINT_BYTES = 64 * 1024;
const std::array<std::string_view, 11> PHOTO_EXTENSIONS = {".cr2", ".cr3", ".nef", ".arw", ".orf", ".ori", ".pef", ".raf", ".rw2", ".rwl", ".dng"};

/// Left by a program that ended while it wrote a JPEG on Android, see picked::PickedFiles::temporaryName().
bool isUnfinishedJpeg(const fs::path & file)
{
    static const std::regex pattern(R"(\..*\.jpg\.[0-9a-f]{16}\.tmp\.jpg)");
    const std::string name = toUtf8(file.filename());
    return name.starts_with('.') && std::regex_match(name, pattern);
}

fs::path withSuffix(fs::path path, std::string_view suffix)
{
    return path += suffix;
}

model::Error unreadable(const fs::path & path, const std::string & reason, const model::Result<fs::path> & moved)
{
    return {model::ErrorCode::Corrupt, std::format("the saved edit {} cannot be read ({}); {}", toUtf8(path), reason,
        moved ? "it was renamed to " + toUtf8(moved->filename()) : moved.error().message)};
}

model::Error savedByNewerVersion(const fs::path & path)
{
    return {model::ErrorCode::ReadOnly,
        std::format("{} was saved by a newer version and can only be viewed", toUtf8(path))};
}

bool isEdited(const SavedEdit & edit)
{
    return !edit.history.empty() && *edit.history[edit.position].state != *edit.history.front().state;
}

bool isOfAnotherPhoto(const std::string & text, const PhotoFingerprint & fingerprint)
{
    const auto parsed = parseEdit(text);
    return parsed && parsed->fingerprint && (parsed->fingerprint->size != fingerprint.size ||
        parsed->fingerprint->start_hash != fingerprint.start_hash);
}

bool isUsableName(const fs::path & name)
{
    try
    {
        const std::string text = toUtf8(name);
        return isUtf8(text) && std::ranges::none_of(text, [](unsigned char c) { return c < 0x20; });
    }
    catch (const std::system_error &)
    {
        return false;
    }
}
}

std::span<const std::string_view> photoExtensions()
{
    return PHOTO_EXTENSIONS;
}

bool isPhotoName(const fs::path & name)
{
    return isUsableName(name) && std::ranges::any_of(PHOTO_EXTENSIONS,
        [extension = name.extension()](std::string_view known) { return isSameName(extension, known); });
}

bool isJpegPhotoName(const fs::path & name)
{
    return isUsableName(name) && model::isJpegName(name) && !isUnfinishedJpeg(name);
}

fs::path defaultEditFolder()
{
    return applicationDataFolder() / "edits";
}

EditFiles::EditFiles(std::shared_ptr<FileSystem> files, fs::path fallback_folder,
    std::function<void(const fs::path &, const std::string &)> report) :
    m_files(std::move(files)), m_fallback_folder(std::move(fallback_folder)),
    m_xmp(std::make_shared<XmpMarks>(m_files, std::move(report)))
{
}

model::Result<LoadedEdit> EditFiles::load(const model::PhotoId & photo)
{
    LoadedEdit result;
    const bool is_jpeg = model::isJpegName(photo.path);
    if (const auto checked = is_jpeg ? checkLoneJpeg(*m_files, photo.path) : model::Result<void>(); !checked)
        return std::unexpected(checked.error());
    result.fingerprint = fingerprint(photo);
    const auto places = readPlaces(photo, result.fingerprint);
    if (!places)
        return std::unexpected(places.error());
    std::optional<Found> found = places->current();
    if (!found && result.fingerprint)
        found = takeFromRenamedPhoto(photo, *result.fingerprint);
    if (!found)
    {
        result.foreign_mark = foreignMark(photo).value_or(Mark());
        return result;
    }

    const auto & [path, text] = *found;
    auto parsed = parseEdit(text);
    if (!parsed)
    {
        result.problem = unreadable(path, parsed.error().message, moveAside(path));
        result.foreign_mark = foreignMark(photo).value_or(Mark());
        return result;
    }
    result.content = hashOf(text);
    result.edit = std::move(parsed->edit);
    result.read_only = parsed->newer;
    if (parsed->newer)
        result.problem = savedByNewerVersion(path);
    if (is_jpeg && result.edit && !result.edit->history.empty())
    {
        result.edit->history.clear();
        result.read_only = true;
    }
    return result;
}

model::Result<SaveResult> EditFiles::save(const model::PhotoId & photo, const SavedEdit & edit,
    const std::optional<PhotoFingerprint> & fingerprint, std::optional<uint64_t> content)
{
    if (model::isJpegName(photo.path) && !edit.history.empty())
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "a JPEG has no edits"});
    SaveResult result;
    const auto places = readPlaces(photo, fingerprint);
    if (!places)
        return std::unexpected(places.error());

    bool may_write_beside = true;
    std::optional<PhotoFingerprint> fallback_fingerprint = fingerprint;
    for (const std::optional<Found> * found : {&places->beside, &places->fallback})
    {
        if (!*found)
            continue;
        const auto & [path, text] = **found;
        auto parsed = parseEdit(text);
        if (!parsed)
        {
            const auto moved = moveAside(path);
            if (!moved && found == &places->fallback)
                return std::unexpected(moved.error());
            may_write_beside = may_write_beside && moved;
            result.problem = unreadable(path, parsed.error().message, moved);
        }
        else if (parsed->newer)
            return std::unexpected(savedByNewerVersion(path));
        else if (found == &places->current() && hashOf(text) != content)
        {
            result.content = hashOf(text);
            result.external_change = std::move(parsed->edit);
        }
        else if (found == &places->fallback && !fingerprint)
            fallback_fingerprint = std::move(parsed->fingerprint);
    }
    if (result.external_change)
        return result;

    if (may_write_beside)
    {
        const std::string text = toText(edit, fingerprint);
        const auto written = writeInOneStep(*m_files, besidePhoto(photo), text);
        if (written)
        {
            if (places->fallback && fingerprint)
                static_cast<void>(m_files->remove(places->fallback_path));
            result.content = hashOf(text);
            return result;
        }
        if (written.error().code != model::ErrorCode::AccessDenied)
            return std::unexpected(written.error());
    }
    const std::string text = toText(edit, fallback_fingerprint,
        places->beside ? std::optional(hashOf(places->beside->text)) : std::nullopt);
    if (const auto created = m_files->createFolders(m_fallback_folder); !created)
        return std::unexpected(created.error());
    if (const auto written = writeInOneStep(*m_files, places->fallback_path, text); !written)
        return std::unexpected(written.error());
    result.content = hashOf(text);
    return result;
}

std::optional<Mark> EditFiles::foreignMark(const model::PhotoId & photo)
{
    const auto names = m_files->fileNames(photo.path.parent_path(), photo.path.stem());
    return names ? m_xmp->read(photo, XmpMarks::namesIn(*names)) : std::nullopt;
}

model::Result<EditCopy> EditFiles::planMove(const model::PhotoId & from, const model::PhotoId & to, LostEdits * lost_edits)
{
    const auto photo = readFingerprint(from);
    if (!photo)
        return std::unexpected(photo.error());
    auto own = ownEdits(from, *photo, lost_edits);
    if (!own)
        return std::unexpected(own.error());
    const auto taken = readPlaces(to, *photo);
    if (!taken)
        return std::unexpected(taken.error());
    if (const auto & found = taken->current())
        return std::unexpected(model::Error{model::ErrorCode::AlreadyExists,
            std::format("there is already a saved edit for the new place: {}", toUtf8(found->path))});

    EditCopy copy;
    copy.uncertain = std::move(own->uncertain);
    if (!own->files.empty())
        copy.file = besidePhoto(to);
    for (Found & found : own->files)
        copy.originals.push_back({std::move(found.path), std::move(found.text)});
    return copy;
}

model::Result<EditCopy> EditFiles::copyForMove(const model::PhotoId & from, const model::PhotoId & to, LostEdits * lost_edits)
{
    auto copy = planMove(from, to, lost_edits);
    if (!copy || copy->file.empty())
        return copy;
    const std::string & text = copy->originals.front().text;
    if (const auto written = writeNewFile(*m_files, copy->file, text); !written)
        return std::unexpected(written.error());
    if (m_files->read(copy->file) == text)
        return copy;
    static_cast<void>(removeCopy(*copy));
    return std::unexpected(model::Error{model::ErrorCode::IoFailure, "the saved edit could not be copied"});
}

model::Result<void> EditFiles::removeCopy(const EditCopy & copy)
{
    return copy.file.empty() ? model::Result<void>() : m_files->remove(copy.file);
}

std::vector<fs::path> EditFiles::removeOriginals(const EditCopy & copy)
{
    std::vector<fs::path> left;
    for (const auto & [file, text] : copy.originals)
        if (m_files->read(file) != text || !m_files->remove(file))
            left.push_back(file);
    return left;
}

model::Result<EditsOfPhoto> EditFiles::filesOf(const model::PhotoId & photo)
{
    const auto photo_fingerprint = readFingerprint(photo);
    if (!photo_fingerprint)
        return std::unexpected(photo_fingerprint.error());
    return ownEdits(photo, *photo_fingerprint).transform([](OwnEdits && own) {
        EditsOfPhoto result{{}, std::move(own.uncertain)};
        for (Found & found : own.files)
            result.files.push_back(std::move(found.path));
        return result;
    });
}

model::Result<std::vector<ListedPhoto>> EditFiles::listPhotos(const fs::path & folder, bool is_inside)
{
    auto names = m_files->fileNames(folder);
    if (!names)
        return std::unexpected(names.error());
    bringBackAll(*m_files, folder, *names);
    std::ranges::sort(*names);
    auto fallback_names = m_files->fileNames(m_fallback_folder).value_or(std::vector<fs::path>());
    std::ranges::sort(fallback_names);
    const auto raws = std::ranges::any_of(*names, model::isJpegName) ? RawNames::read(*m_files, folder, *names, is_inside) :
        RawNames();

    std::map<fs::path, ListedFile> files;
    if (auto listed = m_files->listFiles(folder))
        for (ListedFile & file : *listed)
            files.emplace(file.name, std::move(file));

    const XmpMarks::Names xmp_names = XmpMarks::namesIn(*names);
    std::vector<ListedPhoto> result;
    for (const fs::path & name : *names)
    {
        const bool is_jpeg = raws && isJpegPhotoName(name) && !raws->of(name);
        if (!is_jpeg && !isPhotoName(name))
            continue;
        const model::PhotoId photo{folder / name};
        model::Result<std::optional<Found>> found = std::nullopt;
        const bool is_beside = std::ranges::binary_search(*names, besidePhoto(photo).filename());
        const fs::path key = inFallbackFolder(photo).filename().replace_extension().replace_extension();
        const auto first = std::ranges::lower_bound(fallback_names, key);
        if (first != fallback_names.end() && first->native().starts_with(key.native()))
        {
            found = readPlaces(photo, fingerprint(photo), is_beside).transform([](const Places & places) { return places.current(); });
        }
        else if (is_beside)
            found = readBeside(photo);

        ListedPhoto listed{photo};
        const bool is_saved = found && *found;
        if (const auto parsed = is_saved ? parseEdit((*found)->text) : ParsedEdit(); is_saved && parsed)
        {
            listed.has_edit = !is_jpeg && (!parsed->edit || !parsed->edit->history.empty());
            listed.mark = parsed->edit ? parsed->edit->mark : Mark();
            listed.is_edited = !is_jpeg && (!parsed->edit || isEdited(*parsed->edit));
        }
        else if (const auto mark = found ? m_xmp->read(photo, xmp_names) : std::nullopt)
        {
            listed.mark = *mark;
            listed.has_foreign_mark = true;
        }
        if (const auto file = files.find(name); file != files.end() && file->second.times.modified)
        {
            listed.size = file->second.size;
            listed.time = *file->second.times.modified;
        }
        else if (const auto size = m_files->size(photo.path))
        {
            listed.size = *size;
            listed.time = m_files->modified(photo.path).value_or(0);
        }
        result.push_back(std::move(listed));
    }
    return result;
}

fs::path EditFiles::besidePhoto(const model::PhotoId & photo) const
{
    return withSuffix(photo.path, model::EDIT_ENDING);
}

fs::path EditFiles::inFallbackFolder(const model::PhotoId & photo, const std::string & photo_key) const
{
    const std::u8string full_path = photo.path.generic_u8string();
    const uint64_t hash = hashOf({reinterpret_cast<const char *>(full_path.data()), full_path.size()});
    return m_fallback_folder / withSuffix(photo.path.filename(), std::format(".{}{}{}", toHex(hash), photo_key, model::EDIT_ENDING));
}

fs::path EditFiles::inFallbackFolder(const model::PhotoId & photo, const PhotoFingerprint & fingerprint) const
{
    return inFallbackFolder(photo, std::format(".{}-{}", toHex(fingerprint.start_hash), fingerprint.size));
}

model::Result<PhotoFingerprint> EditFiles::readFingerprint(const model::PhotoId & photo)
{
    const auto size = m_files->size(photo.path);
    if (!size)
        return std::unexpected(size.error());
    const auto start = m_files->read(photo.path, FINGERPRINT_BYTES);
    if (!start)
        return std::unexpected(start.error());
    return PhotoFingerprint{toUtf8(photo.path.filename()), *size, hashOf(*start)};
}

std::optional<PhotoFingerprint> EditFiles::fingerprint(const model::PhotoId & photo)
{
    auto result = readFingerprint(photo);
    return result ? std::optional(std::move(*result)) : std::nullopt;
}

model::Result<EditFiles::OwnEdits> EditFiles::ownEdits(const model::PhotoId & photo, const PhotoFingerprint & fingerprint,
    LostEdits * lost_edits)
{
    auto places = readPlaces(photo, fingerprint);
    if (!places)
        return std::unexpected(places.error());
    OwnEdits result;
    if (const auto & found = places->fallback)
    {
        const auto parsed = parseEdit(found->text);
        const bool names_photo = found->path == inFallbackFolder(photo, fingerprint) || (parsed && parsed->fingerprint &&
            parsed->fingerprint->size == fingerprint.size && parsed->fingerprint->start_hash == fingerprint.start_hash);
        if (!names_photo || (!parsed && places->beside))
        {
            result.uncertain.push_back(found->path);
            places->fallback.reset();
        }
    }
    const bool is_beside = &places->current() == &places->beside;
    for (auto * found : {is_beside ? &places->beside : &places->fallback, is_beside ? &places->fallback : &places->beside})
        if (*found)
            result.files.push_back(std::move(**found));
    if (!result.files.empty())
        return result;
    if (auto found = takeFromRenamedPhoto(photo, fingerprint, lost_edits))
    {
        if (m_files->exists(besidePhoto(photo)))
            found->path = besidePhoto(photo);
        result.files.push_back(std::move(*found));
    }
    return result;
}

model::Result<std::optional<EditFiles::Found>> EditFiles::read(const fs::path & path)
{
    auto text = m_files->read(path);
    if (text)
        return Found{path, std::move(*text)};
    if (text.error().code == model::ErrorCode::NotFound)
        return std::nullopt;
    return std::unexpected(text.error());
}

model::Result<std::optional<EditFiles::Found>> EditFiles::readBeside(const model::PhotoId & photo)
{
    const fs::path path = besidePhoto(photo);
    auto found = read(path);
    return found && !*found && bringBack(*m_files, path) ? read(path) : found;
}

model::Result<EditFiles::Places> EditFiles::readPlaces(const model::PhotoId & photo,
    const std::optional<PhotoFingerprint> & fingerprint, bool is_expected_beside)
{
    auto beside = is_expected_beside ? readBeside(photo) : read(besidePhoto(photo));
    if (!beside)
        return std::unexpected(beside.error());
    const fs::path usual = inFallbackFolder(photo);
    auto fallback = read(usual);
    if (!fallback)
        return std::unexpected(fallback.error());
    if (!fingerprint)
        return Places{std::move(*beside), std::move(*fallback), usual};

    const fs::path own = inFallbackFolder(photo, *fingerprint);
    auto own_file = read(own);
    if (!own_file)
        return std::unexpected(own_file.error());
    if (*own_file || (*fallback && isOfAnotherPhoto((*fallback)->text, *fingerprint)))
        return Places{std::move(*beside), std::move(*own_file), own};
    return Places{std::move(*beside), std::move(*fallback), usual};
}

const std::optional<EditFiles::Found> & EditFiles::Places::current() const
{
    if (!beside || !fallback)
        return beside ? beside : fallback;
    const auto parsed = parseEdit(fallback->text);
    return !parsed || parsed->replaces == hashOf(beside->text) ? fallback : beside;
}

model::Result<std::vector<fs::path>> EditFiles::findLostEdits(const fs::path & folder)
{
    auto names = m_files->fileNames(folder);
    if (!names)
        return std::unexpected(names.error());
    bringBackAll(*m_files, folder, *names);
    std::ranges::sort(*names);
    const fs::path suffix(model::EDIT_ENDING);
    std::vector<fs::path> lost;
    for (const fs::path & name : *names)
        if (name.native().ends_with(suffix.native()) &&
            !std::ranges::binary_search(*names, fs::path(name).replace_extension().replace_extension()))
            lost.push_back(name);
    return lost;
}

std::optional<EditFiles::Found> EditFiles::takeFromRenamedPhoto(const model::PhotoId & photo,
    const PhotoFingerprint & fingerprint, LostEdits * lost_edits)
{
    const fs::path folder = photo.path.parent_path(), target = besidePhoto(photo);
    LostEdits only_now;
    LostEdits & known = lost_edits ? *lost_edits : only_now;
    if (!known.contains(folder))
    {
        auto lost = findLostEdits(folder);
        if (!lost)
            return std::nullopt;
        known.emplace(folder, std::move(*lost));
    }
    for (const fs::path & name : known.at(folder))
    {
        if (m_files->exists(folder / fs::path(name).replace_extension().replace_extension()))
            continue;
        auto found = read(folder / name);
        if (!found || !*found)
            continue;
        const auto parsed = parseEdit((*found)->text);
        if (!parsed || !parsed->fingerprint || parsed->fingerprint->size != fingerprint.size ||
            parsed->fingerprint->start_hash != fingerprint.start_hash)
            continue;
        const std::string & old_name = parsed->fingerprint->name;
        if (m_files->exists(folder / fs::path(std::u8string(old_name.begin(), old_name.end())).filename()))
            continue;
        if (!m_files->rename(folder / name, target) && !m_files->exists(folder / name))
            continue;
        return std::move(*found);
    }
    return std::nullopt;
}

model::Result<fs::path> EditFiles::moveAside(const fs::path & path)
{
    fs::path target = withSuffix(path, ".corrupt");
    for (int i = 2; m_files->exists(target); ++i)
        target = withSuffix(path, std::format(".corrupt{}", i));
    if (const auto renamed = m_files->rename(path, target); !renamed)
        return std::unexpected(renamed.error());
    return target;
}
}
