#include "logic/gallery.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <system_error>
#include <type_traits>
#include <utility>
#include <core/commands.h>
#include <core/file_system.h>
#include <core/param_list.h>
#include "logic/messages.h"

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
constexpr size_t MOST_LOADING = 3;
constexpr std::chrono::milliseconds BATCH_TIME{150};

std::string toText(const model::ParamValue & value)
{
    return std::visit([]<typename T>(const T & v) {
        if constexpr (std::is_same_v<T, color::ToneCurve>)
        {
            std::string text;
            for (const Eigen::Vector2f & point : v.points)
                text += std::format("({},{})", point.x(), point.y());
            return text;
        }
        else
            return std::format("{}", v);
    }, value);
}

std::shared_ptr<const EditLook> lookOf(const core::Document & document)
{
    EditLook look;
    look.request = document.imageRequest({}, ThumbnailLoader::RENDERED_SIZE, model::Priority::VisibleThumbnail);
    look.text = describeLook(look.request);
    // until the renderer turns photos itself: then both sizes are the same
    if (document.renderedSize() != document.imageSize())
        look.turn = document.info().orientation;
    return std::make_shared<const EditLook>(std::move(look));
}

bool isEdited(const core::Document & document)
{
    return *document.state() != *document.history().entries().front().state;
}
}

/// One thread lists folders. A newer list makes it stop.
struct Gallery::Scan
{
    std::atomic<uint64_t> wanted = 0;
};

std::string describeLook(const model::RenderRequest & request)
{
    std::string text = std::format("{};{};{};{}", request.state->process_version,
        color::toString(color::contentId(*request.profile)), request.white_balance.temperature(),
        request.white_balance.tint());
    for (const core::ParamInfo & info : core::paramList())
        if (const auto value = core::storedValue(*request.state, info.id))
            text += std::format(";{}={}", info.name, toText(*value));
    return text;
}

std::string timeText(std::chrono::local_seconds time)
{
    constexpr std::array MONTHS{"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const auto day = std::chrono::floor<std::chrono::days>(time);
    const std::chrono::year_month_day date(day);
    const std::chrono::hh_mm_ss clock(time - day);
    return std::format("{} {} {}, {:02}:{:02}", unsigned(date.day()), MONTHS[unsigned(date.month()) - 1], int(date.year()),
        clock.hours().count(), clock.minutes().count());
}

Gallery::Gallery(core::Workspace & workspace, ThumbnailServices services, Callbacks callbacks) :
    m_workspace(workspace),
    m_callbacks(std::move(callbacks)),
    m_scan(std::make_shared<Scan>()),
    m_loader(std::move(services), m_callbacks.on_ready)
{
    m_subscription = m_workspace.subscribe([this](const core::Event & event) { handle(event); });
}

Gallery::~Gallery()
{
    m_scan->wanted = 0;
    m_alive.reset();
    m_workspace.unsubscribe(m_subscription);
}

void Gallery::openFolder(const fs::path & folder)
{
    m_to_select.reset();
    open(folder, true);
}

void Gallery::follow(const model::PhotoId & photo)
{
    if (const auto known = m_by_path.find(photo.path.native()); known != m_by_path.end())
        return select(known->second);
    if (m_listing && m_to_select == photo)
        return;
    m_to_select = photo;
    open(photo.path.parent_path(), false);
}

void Gallery::open(const fs::path & folder, bool with_subfolders)
{
    ++m_list;
    ++m_view_number;
    m_folder = folder;
    m_listing = true;
    m_unknown_times = 0;
    m_photos.clear();
    m_by_path.clear();
    m_search.clear();
    m_selected = -1;
    m_wanted.clear();
    m_loading.clear();
    m_failed.clear();
    m_loader.forgetAll();
    reorder();

    m_scan->wanted = m_list;
    m_scanner.run(core::WorkKind::Load, [this, alive = std::weak_ptr(m_alive), scan = m_scan, list = m_list, folder,
        with_subfolders, files = m_workspace.services().files] {
        using Clock = std::chrono::steady_clock;
        std::vector<core::ListedPhoto> photos;
        std::vector<catalog::FileStamp> stamps;
        auto last_post = Clock::now();
        const auto post = [&](std::function<void()> function) {
            m_workspace.post([alive, function = std::move(function)] {
                if (alive.lock())
                    function();
            });
        };
        const auto send = [&] {
            post([this, list, photos = std::exchange(photos, {}), stamps = std::exchange(stamps, {})] {
                add(list, photos, stamps);
            });
            last_post = Clock::now();
        };
        const auto list_one = [&](const fs::path & path) -> std::optional<model::Error> {
            auto listed = files->listPhotos(path);
            if (!listed)
                return listed.error();
            for (core::ListedPhoto & photo : *listed)
            {
                std::error_code error;
                const fs::directory_entry entry(photo.photo.path, error);
                const uint64_t size = error ? 0 : entry.file_size(error);
                const int64_t time = error ? 0 : entry.last_write_time(error).time_since_epoch().count();
                stamps.push_back({photo.photo.path, error ? 0 : size, error ? 0 : time});
                photos.push_back(std::move(photo));
            }
            if (Clock::now() - last_post > BATCH_TIME)
                send();
            return std::nullopt;
        };

        std::error_code error;
        const fs::path real = fs::canonical(folder, error);
        std::optional<model::Error> problem;
        if (error)
            problem = model::Error{model::ErrorCode::NotFound, error.message()};
        else
            problem = list_one(real);
        if (!problem && with_subfolders)
        {
            fs::recursive_directory_iterator it(real, fs::directory_options::skip_permission_denied, error);
            for (const fs::recursive_directory_iterator end; !error && it != end && scan->wanted == list;
                 it.increment(error))
            {
                std::error_code ignored;
                if (it->is_directory(ignored))
                    static_cast<void>(list_one(it->path()));
            }
        }
        send();
        post([this, list, problem] { finishListing(list, problem); });
    });
    m_callbacks.on_change();
}

void Gallery::add(uint64_t list, std::vector<core::ListedPhoto> photos, std::vector<catalog::FileStamp> stamps)
{
    if (list != m_list || photos.empty())
        return;
    std::vector<FactsJob> facts;
    for (size_t i = 0; i < photos.size(); ++i)
    {
        const int index = int(m_photos.size());
        GalleryPhoto & photo = m_photos.emplace_back(std::move(stamps[i]));
        photo.is_edited = photos[i].has_edit;
        m_by_path[photo.stamp.path.native()] = index;
        facts.push_back({list, index, photo.stamp});
        if (m_to_select && m_to_select->path == photo.stamp.path)
        {
            m_selected = index;
            m_to_select.reset();
        }
        if (const core::Document * document = m_workspace.find(photos[i].photo))
            refresh(*document);
    }
    m_unknown_times += facts.size();
    m_loader.readFacts(std::move(facts));
    reorder();
    m_callbacks.on_change();
}

void Gallery::finishListing(uint64_t list, const std::optional<model::Error> & error)
{
    if (list != m_list)
        return;
    m_listing = false;
    m_to_select.reset();
    if (error)
        m_callbacks.on_problem(couldNotOpen(core::toUtf8(m_folder->filename()), *error));
    m_callbacks.on_change();
}

void Gallery::search(const std::string & text)
{
    if (text == m_search)
        return;
    m_search = text;
    ++m_view_number;
    reorder();
    m_callbacks.on_change();
}

void Gallery::sort(const PhotoSort & sort)
{
    if (sort == m_sort)
        return;
    m_sort = sort;
    ++m_view_number;
    reorder();
    m_callbacks.on_change();
}

void Gallery::reorder()
{
    m_shown = orderOf(m_photos, m_sort, m_search);
    m_positions.assign(m_photos.size(), -1);
    for (size_t i = 0; i < m_shown.size(); ++i)
        m_positions[size_t(m_shown[i])] = int(i);
    ++m_order_number;
}

const std::optional<fs::path> & Gallery::folder() const
{
    return m_folder;
}

bool Gallery::isListing() const
{
    return m_listing;
}

const std::vector<GalleryPhoto> & Gallery::photos() const
{
    return m_photos;
}

const std::vector<int> & Gallery::shown() const
{
    return m_shown;
}

uint64_t Gallery::listNumber() const
{
    return m_list;
}

uint64_t Gallery::orderNumber() const
{
    return m_order_number;
}

uint64_t Gallery::viewNumber() const
{
    return m_view_number;
}

int Gallery::positionOf(int photo) const
{
    return photo < 0 ? -1 : m_positions[size_t(photo)];
}

const std::string & Gallery::searchText() const
{
    return m_search;
}

const PhotoSort & Gallery::sorting() const
{
    return m_sort;
}

int Gallery::selected() const
{
    return m_selected;
}

void Gallery::select(int photo)
{
    if (photo == m_selected)
        return;
    m_selected = photo;
    m_callbacks.on_change();
}

std::optional<int> Gallery::neighbour(int step) const
{
    const int position = positionOf(m_selected);
    if (position < 0 || position + step < 0 || position + step >= int(m_shown.size()))
        return std::nullopt;
    return m_shown[size_t(position + step)];
}

void Gallery::want(std::vector<int> photos)
{
    if (photos == m_wanted)
        return;
    m_wanted = std::move(photos);
    schedule();
}

void Gallery::schedule()
{
    std::vector<ThumbnailJob> jobs;
    for (const int index : m_wanted)
    {
        const GalleryPhoto & photo = m_photos[size_t(index)];
        if ((photo.is_edited || photo.has_no_preview) && !photo.look)
            loadLook(index);
        else
            jobs.push_back({{m_list, index, photo.version}, photo.stamp, photo.look});
    }
    m_loader.want(std::move(jobs));
}

void Gallery::loadLook(int index)
{
    if (m_loading.size() >= MOST_LOADING || !m_loading.insert(index).second)
        return;
    const model::PhotoId id{m_photos[size_t(index)].stamp.path};
    core::load(m_workspace, id, [this, alive = std::weak_ptr(m_alive), list = m_list, index, id](const auto & result) {
        if (!alive.lock() || list != m_list)
            return;
        m_loading.erase(index);
        if (const core::Document * document = result ? m_workspace.find(id) : nullptr)
            refresh(*document);
        else
        {
            m_failed.push_back({{list, index, m_photos[size_t(index)].version}, std::unexpected(result ?
                model::Error{model::ErrorCode::IoFailure, "the photo was released"} : result.error())});
            std::erase(m_wanted, index);
        }
        schedule();
        m_callbacks.on_change();
    });
}

void Gallery::refresh(const core::Document & document)
{
    const auto known = m_by_path.find(document.photo().path.native());
    if (known == m_by_path.end())
        return;
    GalleryPhoto & photo = m_photos[size_t(known->second)];
    const bool was_rendered = photo.is_edited || photo.has_no_preview;
    photo.is_edited = isEdited(document);
    std::shared_ptr<const EditLook> look = photo.is_edited || photo.has_no_preview ? lookOf(document) : nullptr;
    const bool first_look = was_rendered && !photo.look && look;
    const bool same_look = photo.look && look ? photo.look->text == look->text : first_look || (!was_rendered && !look);
    photo.look = std::move(look);
    if (!same_look)
        ++photo.version;
}

void Gallery::handle(const core::Event & event)
{
    if (event.type == core::EventType::ProfilesChanged)
    {
        for (GalleryPhoto & photo : m_photos)
            if (std::exchange(photo.look, nullptr))
                ++photo.version;
    }
    else if (event.type == core::EventType::EditChanged || event.type == core::EventType::ImageChanged ||
             event.type == core::EventType::ExternalChange)
    {
        const core::Document * document = m_workspace.find(event.photo);
        if (!document || !m_by_path.contains(event.photo.path.native()))
            return;
        refresh(*document);
    }
    else
        return;
    schedule();
    m_callbacks.on_change();
}

void Gallery::update()
{
    const std::vector<FactsResult> found = m_loader.takeFacts();
    for (const FactsResult & result : found)
    {
        if (result.list != m_list)
            continue;
        GalleryPhoto & photo = m_photos[size_t(result.photo)];
        photo.capture_time = result.facts.capture_time;
        photo.time_text = photo.capture_time ? timeText(*photo.capture_time) : std::string();
        --m_unknown_times;
    }
    if (found.empty())
        return;
    if (m_unknown_times == 0 && m_sort.by == SortBy::Time)
        reorder();
    m_callbacks.on_change();
}

std::vector<ThumbnailResult> Gallery::takeThumbnails(size_t limit)
{
    std::vector<ThumbnailResult> results = std::exchange(m_failed, {});
    std::ranges::move(m_loader.take(limit), std::back_inserter(results));
    bool changed = false;
    std::erase_if(results, [&](const ThumbnailResult & result) {
        if (result.id.list != m_list)
            return true;
        GalleryPhoto & photo = m_photos[size_t(result.id.photo)];
        if (result.id.version != photo.version)
            return true;
        if (!result.has_no_preview || photo.has_no_preview)
            return false;
        photo.has_no_preview = true;
        ++photo.version;
        changed = true;
        return true;
    });
    if (changed)
        schedule();
    return results;
}

bool Gallery::hasThumbnails() const
{
    return !m_failed.empty() || m_loader.hasThumbnails();
}

bool Gallery::isIdle() const
{
    return !m_listing && m_loading.empty() && m_failed.empty() && m_loader.isIdle();
}
}
