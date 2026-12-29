#include "render/gpu_renderer.h"

#include <utility>
#include <model/program_name.h>
#include "napalm_gpu.h"
#include "render/display.h"
#include "scheduler.h"

namespace render
{
namespace
{
std::filesystem::path defaultKernelCache()
{
    const std::filesystem::path folder = napalm::userCacheFolder();
    return folder.empty() ? folder : folder / model::PROGRAM_NAME / "kernels";
}
}

GpuRenderer::GpuRenderer(std::shared_ptr<model::PhotoSource> source, RendererOptions options)
{
    napalm::ContextOptions context;
    context.cache_folder = options.kernel_cache ? std::move(*options.kernel_cache) : defaultKernelCache();
    if (options.display)
        context.vulkan_device = &options.display->device();
    m_scheduler = std::make_unique<Scheduler>(std::move(source),
        [context = std::move(context), memory = options.graphics_memory, log = std::move(options.log)] {
            return std::make_unique<NapalmGpu>(context, StageListener(), memory, log);
        }, options.photo_memory,
        std::move(options.display), MemoryRules{std::move(options.spare_memory)});
}

GpuRenderer::~GpuRenderer() = default;

void GpuRenderer::render(model::RenderRequest request, RenderDone done)
{
    m_scheduler->render(std::move(request), std::move(done));
}

void GpuRenderer::probe(const model::PhotoId & photo, model::Point sensor_point, float radius, ProbeDone done)
{
    m_scheduler->probe(photo, sensor_point, radius, std::move(done));
}

void GpuRenderer::chooseSources(const model::PhotoId & photo, model::Spots spots, std::vector<size_t> chosen,
    model::Priority priority, SpotsDone done)
{
    m_scheduler->chooseSources(photo, std::move(spots), std::move(chosen), priority, std::move(done));
}

void GpuRenderer::forget(const model::PhotoId & photo)
{
    m_scheduler->forget(photo);
}

void GpuRenderer::releasePhotos()
{
    m_scheduler->releasePhotos();
}

void GpuRenderer::releaseKeptDetail()
{
    m_scheduler->releaseKeptDetail();
}

void GpuRenderer::releaseOtherPhotos()
{
    m_scheduler->releaseOtherPhotos();
}

void GpuRenderer::pause(bool is_paused)
{
    m_scheduler->pause(is_paused);
}

void GpuRenderer::compare(const model::PhotoId & photo, std::shared_ptr<const model::EditState> edited,
    std::shared_ptr<const model::EditState> before)
{
    m_scheduler->compare(photo, std::move(edited), std::move(before));
}

bool GpuRenderer::hasLittleMemory() const
{
    return m_scheduler->hasLittleMemory();
}
}
