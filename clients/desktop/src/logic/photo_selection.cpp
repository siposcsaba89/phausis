#include "logic/photo_selection.h"

#include <algorithm>
#include <iterator>
#include <ranges>

namespace desktop
{
namespace
{
/// The nearest one behind the photo, otherwise the nearest one before it, or -1.
int nextTo(int photo, const std::vector<int> & shown, const std::function<bool(int)> & is_wanted)
{
    const auto place = std::ranges::find(shown, photo);
    if (place == shown.end())
        return -1;
    if (const auto next = std::find_if(place, shown.end(), is_wanted); next != shown.end())
        return *next;
    const auto last = std::find_if(std::reverse_iterator(place), shown.rend(), is_wanted);
    return last != shown.rend() ? *last : -1;
}
}

int PhotoSelection::current() const
{
    return m_current;
}

bool PhotoSelection::contains(int photo) const
{
    return photo >= 0 && (photo == m_current || m_several.contains(photo));
}

size_t PhotoSelection::count() const
{
    return m_several.empty() ? size_t(m_current >= 0) : m_several.size();
}

void PhotoSelection::tidy()
{
    if (m_several.size() < 2)
        m_several.clear();
}

void PhotoSelection::choose(int photo)
{
    m_several.clear();
    m_current = m_start = photo;
}

void PhotoSelection::visit(int photo)
{
    if (!contains(photo))
        return choose(photo);
    m_current = m_start = photo;
}

void PhotoSelection::add(int photo)
{
    if (m_current < 0)
        return choose(photo);
    m_several.insert({m_current, photo});
    tidy();
}

void PhotoSelection::replace(int photo, int by)
{
    if (m_several.erase(photo) > 0)
        m_several.insert(by);
    for (int * place : {&m_current, &m_start})
        if (*place == photo)
            *place = by;
    tidy();
}

void PhotoSelection::toggle(int photo, const std::vector<int> & shown)
{
    if (!contains(photo))
    {
        if (std::ranges::contains(shown, m_current))
            add(photo);
        visit(photo);
    }
    else if (m_several.empty())
        m_current = -1;
    else
    {
        m_several.erase(photo);
        if (m_current == photo)
            m_current = nextTo(photo, shown, [this](int other) { return m_several.contains(other); });
        tidy();
    }
    m_start = photo;
}

void PhotoSelection::extendTo(int photo, const std::vector<int> & shown, bool keeps_others)
{
    auto last = std::ranges::find(shown, photo);
    if (last == shown.end())
        return;
    auto first = std::ranges::find(shown, m_start);
    if (first == shown.end())
        first = shown.begin();
    m_start = *first;
    if (!keeps_others)
        m_several.clear();
    else if (std::ranges::contains(shown, m_current))
        m_several.insert(m_current);
    if (last < first)
        std::swap(first, last);
    m_several.insert(first, last + 1);
    m_current = photo;
    tidy();
}

void PhotoSelection::chooseRange(int first, int last, const std::vector<int> & shown, bool keeps_others)
{
    if (keeps_others && std::ranges::contains(shown, m_current))
        add(first);
    else
        m_several.clear();
    visit(first);
    extendTo(last, shown, keeps_others);
    visit(first);
}

void PhotoSelection::chooseAll(const std::vector<int> & shown)
{
    if (shown.empty())
        return;
    if (!std::ranges::contains(shown, m_current))
        m_current = shown.front();
    m_start = m_current;
    m_several = std::set<int>(shown.begin(), shown.end());
    tidy();
}

void PhotoSelection::chooseThese(const std::vector<int> & photos, bool keeps_others)
{
    if (!keeps_others)
    {
        m_several.clear();
        if (!std::ranges::contains(photos, m_current))
            m_current = -1;
    }
    if (m_current < 0 && !photos.empty())
        m_current = photos.front();
    m_start = m_current;
    m_several.insert(photos.begin(), photos.end());
    if (m_current >= 0)
        m_several.insert(m_current);
    tidy();
}

void PhotoSelection::keep(const std::vector<int> & shown)
{
    if (m_several.empty())
        return;
    std::set<int> kept;
    int first = -1;
    for (const int photo : shown)
        if (m_several.contains(photo) && kept.insert(photo).second && first < 0)
            first = photo;
    if (!kept.empty() && !kept.contains(m_current))
        m_current = first;
    m_several = std::move(kept);
    tidy();
}

void PhotoSelection::remove(const std::function<bool(int)> & is_gone, const std::vector<int> & shown)
{
    std::erase_if(m_several, is_gone);
    if (m_current >= 0 && is_gone(m_current))
        m_current = nextTo(m_current, shown, [&](int photo) {
            return m_several.empty() ? !is_gone(photo) : m_several.contains(photo);
        });
    tidy();
}
}
