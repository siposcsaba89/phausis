#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <model/edit.h>
#include <model/error.h>
#include <model/photo.h>
#include "core/history.h"
#include "core/moved_files.h"

namespace core
{
class Jobs;
struct LearnedLook;
struct CheckedLookPhotos;

enum class JobKind
{
    Export,
    Change, /// of the edits
    UndoGroup,
    RedoGroup,
    Move, /// of photos
    Rename,
    Recycle,
    MoveJpegs, /// the items are JPEG files instead of photos
    Import, /// the items are files on the source
    ReadCollection, /// one item, the folder
    Measure, /// the sharpness
    LearnLook, /// of a camera, one item, the folder of the photos
    CheckLookPhotos /// the same without learning
};

/// What reading the present photos of the user has found.
struct CollectionResult
{
    size_t files = 0;
    size_t added = 0;
    size_t unreadable = 0; /// the time of the file is used for them
    std::vector<std::filesystem::path> unread_folders = {};
};

struct JobResult
{
    std::filesystem::path file; /// the one an export or an import has written
    bool changed = false;
    std::vector<model::ParamId> skipped = {}; /// settings that could not be copied
    MovedFiles moved = {}; /// after Move, Rename and Recycle, and when a group of Rename is taken back or repeated
    bool was_there = false; /// after Import: the same file was in the folder already
    std::string note = {}; /// after Import: something the user should know, although the file is complete
    CollectionResult collection = {}; /// after ReadCollection
    std::optional<float> sharpness = {}; /// after Measure
    bool detail_skipped = false; /// by an export, see model::RenderResult
    std::shared_ptr<const LearnedLook> learned = {}; /// after LearnLook, never null
    std::shared_ptr<const CheckedLookPhotos> checked = {}; /// after CheckLookPhotos, never null
};

enum class JobActivity
{
    None,
    SurveyPhotos,
    ComparePhotos,
    CalculateLook
};

/// What work with several steps does right now.
struct JobStage
{
    JobActivity activity = JobActivity::None;
    size_t done = 0; /// of this step
    size_t total = 0;
};

struct JobItem
{
    model::PhotoId photo;
    std::optional<model::Result<JobResult>> result = {}; /// empty until the photo is done
    float progress = 0.0f; /// 0 to 1, only for work that takes long for a single photo
    JobStage stage = {};
};

struct Job
{
    uint64_t number = 0; /// valid while the program runs
    JobKind kind = JobKind::Export;
    GroupId group = GroupId::None; /// of the changes it makes or takes back
    std::vector<JobItem> items;
    bool cancelled = false; /// photos that were done or being written before still have their result

    size_t finishedItems() const;
    float progress() const; /// 0 to 1, with the parts of photos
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
    /// Becomes true with a cancel. For work on another thread that can stop in the middle.
    std::shared_ptr<const std::atomic<bool>> stopFlag() const;
    void report(float progress, JobStage stage = {});
    /// Changes JobOptions::at_once for the photos that wait.
    void setAtOnce(size_t photos);
    /// Makes room for the next photo. Only the first call counts, and none after a cancel.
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

struct JobOptions
{
    size_t at_once = 1; /// photos that have their turn at the same time
    GroupId group = GroupId::None;
};

/// Long work on several photos. Jobs run side by side. Belongs to the main thread.
class Jobs
{
public:
    static constexpr size_t MAX_FINISHED = 100; /// older ones are forgotten

    explicit Jobs(std::function<void(uint64_t)> on_change);

    /// The work is called once for each photo and ends with JobStep::finish(), at once or later.
    uint64_t start(JobKind kind, std::vector<model::PhotoId> photos, JobWork work, JobOptions options = {});
    /// Null when there is no such job.
    const Job * find(uint64_t number) const;
    /// Finishes what is being written and leaves out the other photos.
    model::Result<void> cancel(uint64_t number);
    /// Cancels all jobs, also later ones.
    void close();
    bool isIdle() const;
    /// True while a job makes or takes back the changes of this group.
    bool isRunning(GroupId group) const;
    bool isRunning(JobKind kind) const;
    /// One of the photos has no result yet in a job of this kind.
    bool isWaiting(JobKind kind, const std::vector<model::PhotoId> & photos) const;
private:
    friend class JobStep;

    struct Running
    {
        Job job;
        JobWork work;
        size_t at_once = 1;
        size_t next = 0;
        size_t active = 0;
        std::set<size_t> writing = {};
        std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);
    };

    Running * findStep(const JobStep & step);
    void startNext(Running & running);
    void cancel(Running & running);
    void forgetOldJobs();

    std::function<void(uint64_t)> m_on_change;
    std::map<uint64_t, Running> m_jobs;
    uint64_t m_next_number = 1;
    bool m_closed = false;
};
}
