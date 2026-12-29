#pragma once

#include <cstddef>
#include <functional>
#include <set>
#include <vector>

namespace desktop
{
/// The current photo and the others that are selected with it. Photos are named by the index of the gallery, so another
/// order changes nothing. The lists are the shown photos in their order.
class PhotoSelection
{
public:
    /// -1 for none. When it is the only one, it can be a photo that is not shown.
    int current() const;
    bool contains(int photo) const;
    size_t count() const;

    /// Only this one, or none.
    void choose(int photo);
    /// Makes it the current one. The others stay when it is one of them.
    void visit(int photo);
    void add(int photo);
    /// Another one is selected instead of this one, or was already.
    void replace(int photo, int by);
    void toggle(int photo, const std::vector<int> & shown);
    /// All from the photo that was chosen last.
    void extendTo(int photo, const std::vector<int> & shown, bool keeps_others);
    /// These two and all between them. The first one becomes the current one.
    void chooseRange(int first, int last, const std::vector<int> & shown, bool keeps_others);
    void chooseAll(const std::vector<int> & shown);
    void chooseThese(const std::vector<int> & photos, bool keeps_others);

    /// The others leave the selection. A single photo stays, so it is still there after a search.
    void keep(const std::vector<int> & shown);
    /// When no photo is left, the next one becomes the current one.
    void remove(const std::function<bool(int)> & is_gone, const std::vector<int> & shown);

    bool operator==(const PhotoSelection &) const = default;
private:
    void tidy();

    int m_current = -1;
    int m_start = -1; /// of a range
    std::set<int> m_several; /// with the current one, or empty when there is only that
};
}
