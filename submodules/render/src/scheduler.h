#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>
#include <model/photo.h>
#include <model/render.h>
#include "gpu.h"
#include "strips.h"

namespace render
{
struct MemoryRules
{
    std::function<uint64_t()> spare; /// see RendererOptions::spare_memory
    /// So long after its last use the visible photo makes no room for an export, which waits.
    std::chrono::milliseconds pause_of_others{5000};
};

/// Decides what the render thread does next. A request is done in steps: load the photo into graphics memory, then one
/// strip of the image after the other. Before each step the most important request that can go on is chosen again.
///
/// Files are read by two other threads. One of them reads only for visible previews and probes, so a slow file of an
/// export cannot hold them up. Each thread reads the next photo only when its last one has reached the GPU.
///
/// When a step fails, the context and all photos in it are given up and loaded again. Finished strips are kept. A
/// request ends with an error at its second failure.
///
/// The detail work of a photo is done in many short steps before the first strip. Thumbnails and requests that may be
/// unfinished take the photo as it is. When the graphics memory is too small for it, the photo is shown without.
class Scheduler : public model::Renderer
{
public:
    /// The function is called on the render thread, when a context is needed.
    using CreateGpu = std::function<std::unique_ptr<Gpu>()>;

    /// Without a display every request gets pixels.
    Scheduler(std::shared_ptr<model::PhotoSource> source, CreateGpu create_gpu, size_t photo_memory,
        std::shared_ptr<Display> display = nullptr, MemoryRules memory = {});
    ~Scheduler() override;

    void render(model::RenderRequest request, RenderDone done) override;
    void probe(const model::PhotoId & photo, model::Point sensor_point, float radius, ProbeDone done) override;
    void chooseSources(const model::PhotoId & photo, model::Spots spots, std::vector<size_t> chosen, model::Priority priority,
        SpotsDone done) override;
    void forget(const model::PhotoId & photo) override;
    void releasePhotos() override;
    void releaseKeptDetail() override;
    void releaseOtherPhotos() override;
    void pause(bool is_paused) override;
    void compare(const model::PhotoId & photo, std::shared_ptr<const model::EditState> edited,
        std::shared_ptr<const model::EditState> before) override;
    bool hasLittleMemory() const override;
private:
    struct RenderWork
    {
        model::RenderRequest request;
        RenderDone done;
        std::optional<RenderSetup> setup;
        model::RenderResult result;
        std::shared_ptr<WindowImage> window_image; /// the same as in the result
        int32_t next_row = 0;
        uint64_t clipped = 0;
    };

    struct ProbeWork
    {
        model::Point point;
        float radius;
        ProbeDone done;
    };

    /// One spot in each step.
    struct SourceWork
    {
        model::Spots spots;
        std::vector<size_t> chosen;
        SpotsDone done;
        size_t next = 0;
    };

    struct Job
    {
        model::PhotoId photo;
        model::Priority priority;
        std::optional<model::ViewId> view;
        std::variant<RenderWork, ProbeWork, SourceWork> work;
        bool started = false; /// then a new request does not replace it
        int failures = 0;
    };

    enum class PhotoState
    {
        Reading,
        Read,
        Uploading,
        OnGpu
    };

    struct SensorData
    {
        model::PhotoInfo info;
        std::vector<std::byte> samples;
    };

    struct Photo
    {
        PhotoState state = PhotoState::Reading;
        SensorData data; /// while Read
        model::PhotoInfo info;
        std::unique_ptr<GpuPhoto> image; /// only the render thread uses and destroys it
        size_t bytes = 0;
        uint64_t last_used = 0;
        bool too_large_for_detail = false; /// its detail work did not fit into the graphics memory
        bool is_memory_short = false; /// there was no room for its detail work. An export tries it again
        bool outdated = false; /// another file can have this path now
        bool has_two_details = false; /// for a comparison
    };

    /// Two pictures of one photo that the window shows side by side.
    struct Comparison
    {
        model::PhotoId photo;
        DetailSettings edited;
        DetailSettings before; /// the same after its end
    };

    enum class Room
    {
        Enough,
        Short,
        Later /// others wait until the user does not need the visible photo any more
    };

    using Clock = std::chrono::steady_clock;
    using Lock = std::unique_lock<std::mutex>;
    using JobPtr = std::shared_ptr<Job>;

    void runRenderThread();
    void deliver(Lock & lock);
    JobPtr nextJob() const;
    /// Before this request can go on. Only the render thread may ask, for a photo on the GPU.
    bool needsDetail(const Job & job, const Photo & photo) const;
    static DetailSettings possibleDetail(const RenderWork & work, const Photo & photo);
    static bool skipsDetail(const RenderWork & work, const Photo & photo);
    /// Without waiting for the detail work.
    bool canBeUnfinished(const RenderWork & work, const Photo & photo) const;
    size_t memoryOf(const Photo & photo) const;
    /// Of the other side, when the photo is compared and the sides differ.
    std::optional<DetailSettings> comparedDetail(const RenderWork & work, const Photo & photo) const;
    bool hasUnneededDetail(const model::PhotoId & id, const Photo & photo) const;
    void dropUnneededDetail(Lock & lock);
    bool isNeeded(const model::PhotoId & photo) const;
    /// Nobody sees its result now.
    bool isPaused(const Job & job) const;
    /// Bytes that the next step for the job reserves.
    uint64_t bytesForStep(const Job & job, const Photo & photo, bool only_detail, const DetailSettings * other) const;
    /// When the system has too little memory, first the kept detail work goes, then the other photos. They are loaded again when somebody
    /// needs them.
    Room makeRoom(Lock & lock, const Job & job, const Photo & photo, const std::function<uint64_t()> & needed);
    void dropKeptDetail(Lock & lock);
    /// Until it has started, a job can be replaced or forgotten while the lock is open.
    bool isWaiting(const JobPtr & job) const;
    void upload(Lock & lock, const JobPtr & job, Photo & photo);
    void work(Lock & lock, const JobPtr & job, Photo & photo);
    /// Returns an error when the request cannot go on.
    std::optional<model::Error> renderStrip(RenderWork & work, const Photo & photo);
    void freeMemory(Lock & lock, size_t needed);
    Gpu & gpu();
    void failed(Lock & lock, const JobPtr & job, const std::string & message);
    void finish(const JobPtr & job);
    void finish(const JobPtr & job, model::Error error);
    void finishAll(const model::PhotoId & photo, const model::Error & error);
    void dropUnneededData();
    /// A request that has started on the old file ends with it.
    bool canDrop(const model::PhotoId & id, const Photo & photo) const;
    void dropOutdatedPhotos(Lock & lock);

    void runReader(bool only_visible);
    JobPtr nextToRead(bool only_visible, const std::optional<model::PhotoId> & last) const;
    model::Result<SensorData> readPhoto(const model::PhotoId & photo);

    const std::shared_ptr<model::PhotoSource> m_source;
    const CreateGpu m_create_gpu;
    const size_t m_photo_memory;
    const std::shared_ptr<Display> m_display;
    const MemoryRules m_memory;

    std::mutex m_mutex;
    std::condition_variable m_render_work;
    std::condition_variable m_read_work;
    bool m_stop = false;
    std::vector<JobPtr> m_jobs; /// the most important first, then in the order of arrival
    std::vector<std::function<void()>> m_finished;
    std::map<model::PhotoId, Photo> m_photos;
    std::optional<model::PhotoId> m_visible_photo;
    std::optional<Comparison> m_comparison;
    bool m_releases_photos = false;
    bool m_drops_kept_detail = false;
    bool m_is_paused = false;
    Clock::time_point m_visible_used{}; /// the visible photo
    Clock::time_point m_others_wait_until{};
    std::atomic<bool> m_has_little_memory = true;

    std::unique_ptr<Gpu> m_gpu; /// this and the next members belong to the render thread
    bool m_gpu_was_prepared = false;
    StripPlanner m_strips;
    uint64_t m_uses = 0;

    std::jthread m_reader_for_all;
    std::jthread m_reader_for_visible;
    std::jthread m_render_thread;
};
}
