#include "core/photo_search.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <set>
#include <thread>
#include <tuple>
#include <utility>
#include "exceptions.h"
#include "file_names.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
constexpr size_t MOST_READERS = 4;
constexpr size_t PHOTOS_FOR_READER = 8;
constexpr size_t MEASURED_AT_ONCE = 3;

/// Lists folders for a search on a thread of its own.
class FolderSearch
{
public:
    FolderSearch(const Services & services, const PhotoSearch & search) :
        m_source(services.source), m_files(services.files), m_disk(services.disk), m_catalogue(services.catalogue), m_search(search)
    {
    }

    model::Result<PhotoSearchResult> run(std::chrono::milliseconds longest_reading)
    {
        if (!m_search.folder)
            addKnown();
        else if (const auto listed = add(*m_search.folder); !listed)
            return std::unexpected(listed.error());
        else if (m_search.with_subfolders)
        {
            std::set<fs::path> existing{*m_search.folder};
            if (addInside(*m_search.folder, existing) && m_catalogue)
                m_catalogue->keepFolders(*m_search.folder, existing);
        }
        m_result.searched = m_result.photos.size();
        read(longest_reading);
        return std::move(m_result);
    }
private:
    model::Result<void> add(const fs::path & folder)
    {
        return listFolder(*m_files, m_catalogue.get(), folder, folder != m_search.folder).transform([&](std::vector<CataloguedPhoto> && listed) {
            std::ranges::move(listed, std::back_inserter(m_result.photos));
        });
    }

    bool addInside(const fs::path & folder, std::set<fs::path> & existing)
    {
        const auto names = m_disk->folderNames(folder);
        if (!names)
            return false;
        bool is_complete = true;
        for (const fs::path & name : *names)
        {
            existing.insert(folder / name);
            is_complete &= add(folder / name).has_value();
            is_complete &= addInside(folder / name, existing);
        }
        return is_complete;
    }

    void addKnown()
    {
        if (!m_catalogue)
            return;
        for (const fs::path & folder : m_catalogue->folders())
        {
            if (m_search.known_in && std::ranges::none_of(*m_search.known_in, [&](const fs::path & place) {
                return isInFolder(place, folder);
            }))
                continue;
            // a folder that has become a link can lead to a place that is not allowed
            if (const auto real = m_disk->realPath(folder); real && *real == fs::path(folder).make_preferred())
                static_cast<void>(add(folder));
            else if (!real && real.error().code == model::ErrorCode::NotFound && m_disk->realPath(folder.root_path()))
                m_catalogue->keepFolders(folder, {});
        }
    }

    void read(std::chrono::milliseconds longest)
    {
        std::vector<CataloguedPhoto *> missing;
        for (CataloguedPhoto & photo : m_result.photos)
            if (!photo.facts.details)
                missing.push_back(&photo);
        const auto end = std::chrono::steady_clock::now() + longest;
        std::atomic<size_t> next = 0, read = 0, unreadable = 0;
        const auto work = [&] {
            for (size_t i = next++; i < missing.size() && std::chrono::steady_clock::now() < end; i = next++)
            {
                ++read;
                const auto info = withoutExceptions([&] { return m_source->readInfo(missing[i]->photo.photo); });
                if (!info)
                {
                    ++unreadable;
                    continue;
                }
                missing[i]->facts.details = detailsOf(info->metadata);
                if (m_catalogue)
                    m_catalogue->storeDetails(fileOf(missing[i]->photo), *missing[i]->facts.details);
            }
        };
        {
            std::vector<std::jthread> helpers;
            for (size_t i = 1; i < std::min(MOST_READERS, 1 + missing.size() / PHOTOS_FOR_READER); ++i)
                helpers.emplace_back(work);
            work();
        }
        m_result.unread = missing.size() - read;
        m_result.unreadable = unreadable;
    }

    std::shared_ptr<model::PhotoSource> m_source;
    std::shared_ptr<EditFiles> m_files;
    std::shared_ptr<FileSystem> m_disk;
    std::shared_ptr<PhotoCatalogue> m_catalogue;
    PhotoSearch m_search;
    PhotoSearchResult m_result;
};

/// The value to sort by, empty when it is not known.
std::optional<double> valueOf(const CataloguedPhoto & photo, SortBy by)
{
    switch (by)
    {
    case SortBy::Time:
        return photo.facts.details && photo.facts.details->capture_time ?
            std::optional(double(photo.facts.details->capture_time->time_since_epoch().count())) : std::nullopt;
    case SortBy::Name: return 0.0;
    case SortBy::Rating: return photo.photo.mark.rating;
    case SortBy::Sharpness: return photo.facts.sharpness;
    }
    std::unreachable();
}

void chooseAndSort(PhotoSearchResult & result, const PhotoSearch & search)
{
    struct Entry
    {
        std::optional<double> value;
        fs::path::string_type name;
        size_t index;
    };
    const fs::path::string_type part = nameKey(fs::path(std::u8string(search.name.begin(), search.name.end())));
    std::vector<Entry> entries;
    for (size_t i = 0; i < result.photos.size(); ++i)
    {
        const CataloguedPhoto & photo = result.photos[i];
        fs::path::string_type name = nameKey(photo.photo.photo.path.filename());
        if (name.contains(part) && search.filter.matches(photo.photo,
            photo.facts.details ? &*photo.facts.details : nullptr))
            entries.push_back({valueOf(photo, search.sort_by), std::move(name), i});
    }
    std::ranges::sort(entries, [&](const Entry & a, const Entry & b) {
        if (a.value.has_value() != b.value.has_value())
            return a.value.has_value();
        const Entry & first = search.descending ? b : a;
        const Entry & second = search.descending ? a : b;
        return std::tie(first.value, first.name, result.photos[first.index].photo.photo.path) <
            std::tie(second.value, second.name, result.photos[second.index].photo.photo.path);
    });
    std::vector<CataloguedPhoto> photos;
    for (const Entry & entry : entries)
        photos.push_back(std::move(result.photos[entry.index]));
    result.photos = std::move(photos);
}
}

model::Result<std::vector<CataloguedPhoto>> listFolder(EditFiles & files, PhotoCatalogue * catalogue, const fs::path & folder,
    bool is_inside)
{
    auto listed = files.listPhotos(folder, is_inside);
    if (!listed)
        return std::unexpected(listed.error());
    std::vector<KnownPhotoFacts> facts = catalogue ? catalogue->update(folder, *listed) : std::vector<KnownPhotoFacts>();
    facts.resize(listed->size());
    std::vector<CataloguedPhoto> photos;
    photos.reserve(listed->size());
    for (size_t i = 0; i < listed->size(); ++i)
        photos.push_back({std::move((*listed)[i]), std::move(facts[i])});
    return photos;
}

void searchPhotos(Workspace & workspace, PhotoSearch search, std::chrono::milliseconds longest_reading,
    std::function<void(model::Result<PhotoSearchResult>)> done)
{
    const Services & services = workspace.services();
    if (!services.disk)
        return workspace.post([done = std::move(done)] {
            done(std::unexpected(model::Error{model::ErrorCode::Unsupported, "photos cannot be searched here"}));
        });
    auto finish = workspace.onMainThread<model::Result<PhotoSearchResult>>([&workspace, search, done = std::move(done)](
        model::Result<PhotoSearchResult> result) {
        if (result)
        {
            for (CataloguedPhoto & photo : result->photos)
            {
                workspace.noteForeignMark(photo.photo);
                if (const Document * document = workspace.find(photo.photo.photo))
                {
                    photo.photo.mark = document->mark();
                    photo.photo.has_edit = document->hasEdit();
                    photo.photo.is_edited = document->isEdited();
                }
            }
            chooseAndSort(*result, search);
        }
        done(std::move(result));
    });
    services.start_thread([work = std::make_shared<FolderSearch>(services, search), longest_reading, finish = std::move(finish)] {
        finish(withoutExceptions([&] { return work->run(longest_reading); }));
    });
}

model::Result<uint64_t> startMeasuring(Workspace & workspace, std::vector<model::PhotoId> photos, ScoreFound on_score)
{
    const Services & services = workspace.services();
    if (!services.analysis || !services.disk)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "the sharpness cannot be measured here"});
    struct Measured
    {
        PhotoFile file;
        model::Result<JobResult> result;
    };
    return workspace.jobs().start(JobKind::Measure, std::move(photos), [&workspace, on_score = std::move(on_score)](JobStep step) {
        const Services & services = workspace.services();
        auto finish = workspace.onMainThread<Measured>([step, on_score](Measured measured) mutable {
            if (on_score)
                on_score(measured.file, measured.result ? measured.result->sharpness : std::nullopt);
            step.finish(std::move(measured.result));
        });
        const auto & workers = services.background ? services.background : services.workers;
        workers->run(WorkKind::Load, [photo = step.photo(), stop = step.stopFlag(), analysis = services.analysis, disk = services.disk,
            catalogue = services.catalogue, finish = std::move(finish)] {
            Measured measured{{photo.path}, JobResult()};
            if (*stop)
                return;
            measured.result = withoutExceptions([&]() -> model::Result<JobResult> {
                if (model::isJpegName(photo.path))
                    return std::unexpected(model::Error{model::ErrorCode::Unsupported, "the sharpness of a JPEG is not measured"});
                const auto size = disk->size(photo.path);
                const auto time = disk->modified(photo.path);
                if (!size || !time)
                    return std::unexpected(size ? time.error() : size.error());
                measured.file = {photo.path, *size, *time};
                const auto facts = analysis->analyse(photo);
                if (!facts)
                    return std::unexpected(facts.error());
                if (catalogue)
                    catalogue->storeSharpness(measured.file, facts->sharpness);
                JobResult result;
                result.sharpness = facts->sharpness;
                return result;
            });
            finish(std::move(measured));
        });
    }, {.at_once = services.background ? MEASURED_AT_ONCE : 1});
}
}
