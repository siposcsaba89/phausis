#include "app/filter_tasks.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <map>
#include <ranges>
#include <set>
#include <utility>

namespace desktop
{
namespace
{
constexpr std::pair<int, int> ISO_RANGES[] = {{0, 400}, {400, 1600}, {1600, 6400}, {6400, 0}}; /// 0: no limit

constexpr std::pair<SortBy, std::string_view> ORDERS[] = {{SortBy::Time, "gallery.sort_time"}, {SortBy::Name, "gallery.sort_name"},
    {SortBy::Rating, "gallery.sort_rating"}, {SortBy::Sharpness, "gallery.sort_sharpness"}};

std::string_view nameOfOrder(std::string_view text)
{
    return text.substr(text.find('_') + 1);
}

std::string_view textOf(SortBy by)
{
    return std::ranges::find(ORDERS, by, &std::pair<SortBy, std::string_view>::first)->second;
}

std::optional<int32_t> toLimit(int value)
{
    return value > 0 ? std::optional(value) : std::nullopt;
}

/// False when it is no number. No text is no limit.
bool readIso(const std::string & text, std::optional<int32_t> & value)
{
    if (text.empty())
        return true;
    int32_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    value = number;
    return error == std::errc() && end == text.data() + text.size() && number > 0;
}

/// Also a month or a year, of which it is the first or the last day.
bool readDay(const std::string & text, bool is_last, std::optional<std::chrono::year_month_day> & value)
{
    if (text.empty())
        return true;
    value = core::parseDay(text);
    if (value)
        return true;
    if (text.size() == 4)
        value = core::parseDay(text + (is_last ? "-12-31" : "-01-01"));
    else if (const auto first = text.size() == 7 ? core::parseDay(text + "-01") : std::nullopt)
        value = is_last ? std::chrono::year_month_day(first->year() / first->month() / std::chrono::last) : *first;
    return value.has_value();
}

std::string rangeText(const std::string & from, const std::string & to)
{
    return from == to ? from : std::format("{} \u2013 {}", from, to);
}
}

FilterTasks::FilterTasks(const Shared & shared, SharpnessTasks & sharpness) :
    m_gallery(shared.gallery), m_dialogs(shared.dialogs), m_texts(shared.texts), m_sharpness(sharpness)
{
}

template <typename Change>
void FilterTasks::change(Change change)
{
    core::PhotoFilter filter = m_gallery.filter();
    change(filter);
    m_gallery.filter(filter);
}

void FilterTasks::chooseRating(int stars)
{
    change([stars](core::PhotoFilter & filter) { filter.min_rating = filter.min_rating == stars ? 0 : stars; });
}

void FilterTasks::toggleFlag(core::Flag flag)
{
    change([flag](core::PhotoFilter & filter) {
        if (filter.flags.erase(flag) == 0)
            filter.flags.insert(flag);
    });
}

void FilterTasks::clear()
{
    m_gallery.filter({});
}

void FilterTasks::addActions(Actions & actions)
{
    const auto flag = [this](core::Flag flag) {
        return Actions::Behaviour{.run = [this, flag] { toggleFlag(flag); },
            .is_on = [this, flag] { return m_gallery.filter().flags.contains(flag); }};
    };
    actions.add("filter_picked", flag(core::Flag::Picked));
    actions.add("filter_unflagged", flag(core::Flag::None));
    actions.add("filter_rejected", flag(core::Flag::Rejected));
    actions.add("clear_filter", {[this] { clear(); }});
    actions.add("clear_search", {[this] {
        m_gallery.search({});
        clear();
    }});
    actions.add("reverse_order", {[this] { m_gallery.sort({m_gallery.sorting().by, !m_gallery.sorting().descending}); }});
    actions.add("show_folder", {.run = [this] { m_gallery.showAll(false); }, .is_on = [this] { return !m_gallery.showsAll(); }});
    actions.add("show_all", {.run = [this] { m_gallery.showAll(true); }, .is_on = [this] { return m_gallery.showsAll(); }});
}

bool FilterTasks::openList(std::string_view name, Rml::Element & button)
{
    std::vector<MenuItem> items = itemsOf(name, button);
    if (items.empty())
        return false;
    m_dialogs.showList(button, std::move(items));
    return true;
}

void FilterTasks::sortBy(std::string_view name)
{
    for (const auto & [by, text] : ORDERS)
        if (nameOfOrder(text) == name)
            sortBy(by);
}

void FilterTasks::sortBy(SortBy by)
{
    if (by != m_gallery.sorting().by)
        m_gallery.sort({by, by != SortBy::Name});
    if (by == SortBy::Sharpness)
        m_sharpness.start();
}

std::vector<MenuItem> FilterTasks::itemsOf(std::string_view list, Rml::Element & button)
{
    std::vector<MenuItem> items;
    if (list == "filter_edited")
        for (const auto & [label, value] : std::initializer_list<std::pair<std::string_view, std::optional<bool>>>{
                 {"filter.all", std::nullopt}, {"filter.only_edited", true}, {"filter.not_edited", false}})
            items.push_back({.label = m_texts(label),
                .action = [this, value] { change([value](core::PhotoFilter & filter) { filter.is_edited = value; }); },
                .is_chosen = m_gallery.filter().is_edited == value});
    else if (list == "filter_more")
        items = moreItems(button);
    else if (list == "sort")
        for (const auto & [order, label] : ORDERS)
            items.push_back({.label = m_texts(label), .action = [this, order] { sortBy(order); },
                .is_chosen = m_gallery.sorting().by == order});
    return items;
}

std::vector<MenuItem> FilterTasks::moreItems(Rml::Element & button)
{
    const core::PhotoFilter & filter = m_gallery.filter();
    std::vector<MenuItem> items;
    const auto add = [&](std::string_view label, std::string value, std::function<std::vector<MenuItem>()> list) {
        const bool is_chosen = !value.empty();
        items.push_back({.label = m_texts(label), .action = [this, &button, list = std::move(list)] { m_dialogs.showList(button, list()); },
            .keys = std::move(value), .is_chosen = is_chosen});
    };
    add("filter.kind", kindText(), [this] { return kindItems(); });
    add("info.camera", filter.camera, [this] { return nameItems(&core::PhotoDetails::camera, &core::PhotoFilter::camera); });
    add("info.lens", filter.lens, [this] { return nameItems(&core::PhotoDetails::lens, &core::PhotoFilter::lens); });
    add("info.iso", isoText(), [this] { return isoItems(); });
    add("filter.day", dayText(), [this] { return dayItems(); });
    return items;
}

std::vector<MenuItem> FilterTasks::kindItems()
{
    std::vector<MenuItem> items;
    for (const auto & [label, value] : std::initializer_list<std::pair<std::string_view, std::optional<bool>>>{
             {"filter.all", std::nullopt}, {"filter.only_raw", false}, {"filter.only_jpeg", true}})
        items.push_back({.label = m_texts(label),
            .action = [this, value] { change([value](core::PhotoFilter & filter) { filter.is_jpeg = value; }); },
            .is_chosen = m_gallery.filter().is_jpeg == value});
    return items;
}

std::vector<MenuItem> FilterTasks::nameItems(std::string core::PhotoDetails::* name, std::string core::PhotoFilter::* wanted)
{
    std::map<std::string, size_t> names;
    if (!(m_gallery.filter().*wanted).empty())
        names[m_gallery.filter().*wanted] = 0;
    for (const GalleryPhoto & photo : m_gallery.photos())
        if (!photo.is_gone && photo.details && !((*photo.details).*name).empty())
            ++names[(*photo.details).*name];
    const auto choose = [this, wanted](const std::string & value) {
        return [this, wanted, value] { change([&](core::PhotoFilter & filter) { filter.*wanted = value; }); };
    };
    std::vector<MenuItem> items{{.label = m_texts("filter.all"), .action = choose({}), .is_chosen = (m_gallery.filter().*wanted).empty()}};
    for (const auto & [value, count] : names)
        items.push_back({.label = value, .action = choose(value), .keys = m_texts.count(count), .is_chosen = m_gallery.filter().*wanted == value});
    return items;
}

std::vector<MenuItem> FilterTasks::isoItems()
{
    const auto item = [this](std::string label, std::optional<int32_t> min, std::optional<int32_t> max) {
        return MenuItem{.label = std::move(label),
            .action = [this, min, max] {
                change([&](core::PhotoFilter & filter) {
                    filter.min_iso = min;
                    filter.max_iso = max;
                });
            },
            .is_chosen = m_gallery.filter().min_iso == min && m_gallery.filter().max_iso == max};
    };
    std::vector<MenuItem> items{item(m_texts("filter.all"), {}, {})};
    for (const auto & [min, max] : ISO_RANGES)
        items.push_back(item(min == 0 ? m_texts("filter.up_to", {{"value", std::to_string(max)}}) :
            max == 0 ? m_texts("filter.at_least", {{"value", std::to_string(min)}}) : rangeText(std::to_string(min), std::to_string(max)),
            toLimit(min), toLimit(max)));
    items.push_back({.label = m_texts("filter.other_range"), .action = [this] { askIso(); }, .starts_group = true});
    return items;
}

std::vector<MenuItem> FilterTasks::dayItems()
{
    using namespace std::chrono;
    std::map<int, size_t, std::greater<>> years;
    for (const GalleryPhoto & photo : m_gallery.photos())
        if (!photo.is_gone && photo.details && photo.details->capture_time)
            ++years[int(year_month_day(floor<days>(*photo.details->capture_time)).year())];
    const core::PhotoFilter & now = m_gallery.filter();
    const auto item = [&](std::string label, std::optional<year_month_day> from, std::optional<year_month_day> to, std::string note) {
        return MenuItem{.label = std::move(label),
            .action = [this, from, to] {
                change([&](core::PhotoFilter & filter) {
                    filter.from = from;
                    filter.to = to;
                });
            },
            .keys = std::move(note),
            .is_chosen = now.from == from && now.to == to};
    };
    std::vector<MenuItem> items{item(m_texts("filter.all"), {}, {}, {})};
    for (const auto & [number, count] : years)
        items.push_back(item(std::to_string(number), year(number) / January / 1, year(number) / December / 31, m_texts.count(count)));
    items.push_back({.label = m_texts("filter.other_range"), .action = [this] { askDays(); }, .starts_group = true});
    return items;
}

void FilterTasks::askIso()
{
    const auto text = [](const std::optional<int32_t> & value) { return value ? std::to_string(*value) : std::string(); };
    askRange(m_texts("info.iso"), {}, text(m_gallery.filter().min_iso), text(m_gallery.filter().max_iso),
        [this](const std::string & from, const std::string & to) -> std::optional<core::PhotoFilter> {
            core::PhotoFilter filter = m_gallery.filter();
            filter.min_iso.reset();
            filter.max_iso.reset();
            const bool is_valid = readIso(from, filter.min_iso) && readIso(to, filter.max_iso) &&
                (!filter.min_iso || !filter.max_iso || *filter.min_iso <= *filter.max_iso);
            return is_valid ? std::optional(filter) : std::nullopt;
        });
}

void FilterTasks::askDays()
{
    const auto text = [](const auto & value) { return value ? std::format("{:%Y-%m-%d}", *value) : std::string(); };
    askRange(m_texts("filter.day"), m_texts("filter.day_note"), text(m_gallery.filter().from), text(m_gallery.filter().to),
        [this](const std::string & from, const std::string & to) -> std::optional<core::PhotoFilter> {
            core::PhotoFilter filter = m_gallery.filter();
            filter.from.reset();
            filter.to.reset();
            const bool is_valid = readDay(from, false, filter.from) && readDay(to, true, filter.to) &&
                (!filter.from || !filter.to || *filter.from <= *filter.to);
            return is_valid ? std::optional(filter) : std::nullopt;
        });
}

void FilterTasks::askRange(std::string title, std::string note, std::string from, std::string to,
    std::function<std::optional<core::PhotoFilter>(const std::string &, const std::string &)> read)
{
    const auto range = std::make_shared<std::pair<std::string, std::string>>(std::move(from), std::move(to));
    m_dialogs.show([this, title, note, range, read](const Texts & texts) {
        const auto filter = read(range->first, range->second);
        DialogContent content{.title = title};
        content.fields = {{.label = texts("filter.from"), .text = range->first,
                              .enter = [range](const std::string & text) { range->first = text; }},
            {.label = texts("filter.to"), .note = note, .text = range->second,
                .enter = [range](const std::string & text) { range->second = text; }}};
        if (!filter)
            content.problem = texts("filter.wrong_range");
        content.buttons = {{.label = texts("filter.apply"),
                               .action = [this, filter] {
                                   m_dialogs.close();
                                   m_gallery.filter(*filter);
                               },
                               .is_default = true,
                               .is_enabled = filter.has_value()},
            {.label = texts("button.cancel"), .action = [this] { m_dialogs.close(); }}};
        content.cancel = [this] { m_dialogs.close(); };
        return content;
    });
}

std::string FilterTasks::kindText() const
{
    const std::optional<bool> is_jpeg = m_gallery.filter().is_jpeg;
    return is_jpeg ? m_texts(*is_jpeg ? "filter.only_jpeg" : "filter.only_raw") : std::string();
}

std::string FilterTasks::isoText() const
{
    const core::PhotoFilter & filter = m_gallery.filter();
    if (filter.min_iso && filter.max_iso)
        return rangeText(std::to_string(*filter.min_iso), std::to_string(*filter.max_iso));
    if (filter.min_iso)
        return m_texts("filter.at_least", {{"value", std::to_string(*filter.min_iso)}});
    return filter.max_iso ? m_texts("filter.up_to", {{"value", std::to_string(*filter.max_iso)}}) : std::string();
}

std::string FilterTasks::dayText() const
{
    using namespace std::chrono;
    const core::PhotoFilter & filter = m_gallery.filter();
    const auto text = [](const year_month_day & day) { return std::format("{:%Y-%m-%d}", day); };
    if (filter.from && filter.to && *filter.from == filter.from->year() / January / 1 && *filter.to == filter.from->year() / December / 31)
        return std::format("{:%Y}", filter.from->year());
    if (filter.from && filter.to)
        return rangeText(text(*filter.from), text(*filter.to));
    if (filter.from)
        return m_texts("filter.at_least", {{"value", text(*filter.from)}});
    return filter.to ? m_texts("filter.up_to", {{"value", text(*filter.to)}}) : std::string();
}

void FilterTasks::describe(WindowContent & content) const
{
    const core::PhotoFilter & filter = m_gallery.filter();
    content.filter_rating = filter.min_rating;
    content.has_edited_filter = filter.is_edited.has_value();
    content.filter_edited = m_texts(filter.is_edited.value_or(true) ? "filter.edited" : "filter.not_edited");
    std::string more;
    const std::string iso = isoText().empty() ? std::string() : std::format("{} {}", m_texts("info.iso"), isoText());
    for (const std::string & value : {kindText(), filter.camera, filter.lens, iso, dayText()})
        if (!value.empty())
            more += (more.empty() ? "" : " \u00B7 ") + value;
    content.has_more_filter = !more.empty();
    content.filter_more = more.empty() ? m_texts("filter.more") : more;
    content.is_filtered = !filter.isEmpty();
    content.sort_name = m_texts(textOf(m_gallery.sorting().by));
    content.sort_order = nameOfOrder(textOf(m_gallery.sorting().by));
    content.descending = m_gallery.sorting().descending;
}
}
