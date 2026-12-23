#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>
#include <color/geometry.h>
#include <model/render.h>

namespace desktop::dev
{
/// NOT a renderer of raw photos: it changes the brightness and the colours of the preview that is stored in the file.
/// It is only for tests of the window, until the module render is finished.
class PreviewRenderer final : public model::Renderer
{
public:
    explicit PreviewRenderer(std::shared_ptr<model::PhotoSource> source, std::chrono::milliseconds delay = {});
    ~PreviewRenderer() override;

    void render(model::RenderRequest request, RenderDone done) override;
    void probe(const model::PhotoId & photo, model::Point sensor_point, float radius, ProbeDone done) override;

    /// Every picture takes longer by this time.
    void setDelay(std::chrono::milliseconds delay);
    int finished() const;
private:
    struct Job
    {
        model::RenderRequest request;
        RenderDone done;
    };
    struct Photo
    {
        model::PhotoId id;
        color::Geometry geometry;
        std::vector<model::Image> levels; /// each has half the size of the one before
    };

    void loop();
    void runJob(Job & job);
    model::Result<const Photo *> load(const model::PhotoId & id);
    model::Result<model::RenderResult> calculate(const model::RenderRequest & request);

    std::shared_ptr<model::PhotoSource> m_source;
    std::optional<Photo> m_photo;
    std::atomic<std::chrono::milliseconds> m_delay;
    std::atomic<int> m_finished = 0;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    std::deque<Job> m_jobs;
    bool m_stop = false;
    std::jthread m_thread;
};
}
