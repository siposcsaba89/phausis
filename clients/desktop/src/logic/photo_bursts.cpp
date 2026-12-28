#include <logic/photo_bursts.h>

#include <algorithm>
#include <tuple>
#include <utility>

namespace desktop
{
namespace
{
constexpr size_t FEWEST = 3;

struct Run
{
    std::vector<int> photos;
    BurstPhoto last;
};
}

std::vector<std::vector<int>> burstsOf(const std::vector<BurstPhoto> & photos, std::chrono::seconds longest_pause)
{
    std::vector<std::vector<int>> bursts;
    std::vector<Run> runs; /// that can still get a photo
    const auto finish = [&](Run & run) {
        if (run.photos.size() >= FEWEST)
            bursts.push_back(std::move(run.photos));
    };
    for (const BurstPhoto & photo : photos)
    {
        std::erase_if(runs, [&](Run & run) {
            if (std::chrono::abs(photo.time - run.last.time) <= longest_pause &&
                std::chrono::floor<std::chrono::days>(photo.time) == std::chrono::floor<std::chrono::days>(run.last.time))
                return false;
            finish(run);
            return true;
        });
        auto run = std::ranges::find_if(runs, [&](const Run & other) {
            return other.last.camera == photo.camera && other.last.folder == photo.folder;
        });
        if (run == runs.end())
            run = runs.insert(runs.end(), Run{});
        run->photos.push_back(photo.photo);
        run->last = photo;
    }
    std::ranges::for_each(runs, finish);
    return bursts;
}

int bestOf(const std::vector<int> & photos, const std::function<const ListedFile &(int)> & file_of)
{
    const auto is_better = [&](int one, int other) {
        const ListedFile & a = file_of(one);
        const ListedFile & b = file_of(other);
        const auto worth = [](const ListedFile & file) {
            return std::tuple(file.mark.flag == core::Flag::Picked, file.mark.rating, file.sharpness);
        };
        if (worth(a) != worth(b))
            return worth(a) > worth(b);
        return a.time() != b.time() ? a.time() < b.time() : a.sort_name < b.sort_name;
    };
    return *std::ranges::min_element(photos, is_better);
}

int sharpestOf(const std::vector<int> & photos, const std::function<const ListedFile &(int)> & file_of)
{
    const auto sharpness = [&](int photo) { return file_of(photo).sharpness; };
    if (std::ranges::count_if(photos, [&](int photo) { return sharpness(photo).has_value(); }) < 2)
        return -1;
    return *std::ranges::max_element(photos, {}, sharpness);
}
}
