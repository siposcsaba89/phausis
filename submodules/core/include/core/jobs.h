#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <vector>
#include <model/error.h>
#include <model/photo.h>

namespace core
{
class Jobs;

enum class JobKind
{
    Export
};

struct JobResult
{
    std::filesystem::path file; /// the one an export has written
};

struct JobItem
{
    model::PhotoId photo;
    std::optional<model::Result<JobResult>> result = {}; /// empty until the photo is done
};

struct Job
{
    uint64_t number = 0; /// valid while the program runs
    JobKind kind = JobKind::Export;
    std::vector<JobItem> items;
    bool cancelled = false; /// photos that were done or being written before still have their result

    size_t finishedItems() const;
    bool isFinished() const;
};

/// The turn of one photo in a job.
class JobStep
{
public:
    const model::PhotoId & photo() const;
    /// False after a cancel. Then the result is not needed any more.
    bool isWanted() const;
    /// From here on a cancel waits for the result. Returns isWanted().
    bool startWriting();
    /// Starts the next photo. Only the first call counts, and none after a cancel.
    void finish(model::Result<JobResult> result);
private:
    friend class Jobs;

    JobStep(Jobs & jobs, uint64_t job, size_t index, model::PhotoId photo);

    Jobs * m_jobs;
    uint64_t m_job;
    size_t m_index;
    model::PhotoId m_photo;
};

using JobWork = std::function<void(JobStep)>;

/// Long work on several photos, one photo after the other. Jobs run side by side. Belongs to the main thread.
class Jobs
{
public:
    static constexpr size_t MAX_FINISHED = 100; /// older ones are forgotten

    explicit Jobs(std::function<void(uint64_t)> on_change);

    /// The work is called once for each photo and ends with JobStep::finish(), at once or later.
    uint64_t start(JobKind kind, std::vector<model::PhotoId> photos, JobWork work);
    /// Null when there is no such job.
    const Job * find(uint64_t number) const;
    /// Finishes the file that is being written and leaves out the other photos.
    model::Result<void> cancel(uint64_t number);
    /// Cancels all jobs, also later ones.
    void close();
    bool isIdle() const;
private:
    friend class JobStep;

    struct Running
    {
        Job job;
        JobWork work;
        size_t current = 0;
        bool writing = false;
    };

    Running * findStep(const JobStep & step);
    void runCurrent(Running & running);
    void cancel(Running & running);
    void forgetOldJobs();

    std::function<void(uint64_t)> m_on_change;
    std::map<uint64_t, Running> m_jobs;
    uint64_t m_next_number = 1;
    bool m_closed = false;
};
}
