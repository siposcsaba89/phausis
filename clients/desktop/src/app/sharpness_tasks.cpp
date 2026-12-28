#include "app/sharpness_tasks.h"

#include <utility>
#include <core/photo_search.h>

namespace desktop
{
SharpnessTasks::SharpnessTasks(const Shared & shared) :
    m_shared(shared), m_workspace(shared.workspace), m_gallery(shared.gallery)
{
    m_subscription = m_workspace.subscribe([this](const core::Event & event) {
        if (event.type != core::EventType::JobChanged || event.job != m_job)
            return;
        const core::Job * job = m_workspace.jobs().find(m_job);
        if (!job || job->isFinished())
            m_job = 0;
        m_shared.redraw();
    });
}

SharpnessTasks::~SharpnessTasks()
{
    m_alive.reset();
    m_workspace.unsubscribe(m_subscription);
}

void SharpnessTasks::addActions(Actions & actions)
{
    actions.add("measure_sharpness", {[this] { start(); }});
    actions.add("stop_measuring", {[this] { stop(); }});
}

void SharpnessTasks::start()
{
    start(m_gallery.unmeasured(), true);
}

void SharpnessTasks::start(const std::vector<int> & photos)
{
    start(m_gallery.unmeasured(photos), false);
}

void SharpnessTasks::start(std::vector<model::PhotoId> photos, bool is_for_order)
{
    if (isRunning() || photos.empty())
        return;
    m_is_for_order = is_for_order;
    m_done = 0;
    m_total = photos.size();
    m_list = m_gallery.listNumber();
    const auto job = core::startMeasuring(m_workspace, std::move(photos), [this, alive = std::weak_ptr(m_alive)](
        const core::PhotoFile & file, std::optional<float> sharpness) {
        if (!alive.lock())
            return;
        ++m_done;
        m_gallery.setSharpness(file.path, sharpness);
    });
    m_job = job.value_or(0);
    m_shared.redraw();
}

void SharpnessTasks::stop()
{
    if (isRunning())
        static_cast<void>(m_workspace.jobs().cancel(m_job));
}

bool SharpnessTasks::isRunning() const
{
    return m_job != 0;
}

void SharpnessTasks::update()
{
    if (m_gallery.listNumber() != m_list || (m_is_for_order && m_gallery.sorting().by != SortBy::Sharpness))
        stop();
}

void SharpnessTasks::describe(WindowContent & content) const
{
    const Texts & texts = m_shared.texts;
    content.sorts_by_sharpness = m_gallery.sorting().by == SortBy::Sharpness;
    if (!(content.sorts_by_sharpness || isRunning()) || !m_gallery.folder())
        return;
    content.is_measuring_sharpness = isRunning();
    if (isRunning())
        content.sharpness_text = texts.counted("gallery.measuring", m_total, {{"done", texts.count(m_done)}});
    else if (const size_t missing = m_gallery.unmeasured().size(); missing > 0 && !m_gallery.isListing())
        content.sharpness_text = texts.counted("gallery.not_measured", missing);
}
}
