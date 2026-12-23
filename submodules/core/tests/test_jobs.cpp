#include <core/jobs.h>
#include "test_support.h"

namespace
{
struct JobsTest : testing::Test
{
    uint64_t start(std::vector<model::PhotoId> photos, core::JobOptions options = {})
    {
        return jobs.start(core::JobKind::Export, std::move(photos),
            [this](core::JobStep step) { steps.push_back(std::move(step)); }, options);
    }

    int changes = 0;
    std::vector<core::JobStep> steps;
    core::Jobs jobs{[this](uint64_t) { ++changes; }};
};
}

TEST_F(JobsTest, PhotosTakeTurnsAndKeepTheirResults)
{
    const uint64_t number = start({{"a"}, {"b"}});
    const core::Job & job = *jobs.find(number);
    ASSERT_EQ(steps.size(), 1u);
    steps[0].finish(std::unexpected(model::Error{ErrorCode::Corrupt, "damaged"}));
    steps[0].finish(core::JobResult{"twice.jpg"});
    ASSERT_EQ(steps.size(), 2u);
    EXPECT_EQ(steps[1].photo().path, "b");
    EXPECT_EQ(job.finishedItems(), 1u);
    EXPECT_FALSE(jobs.isIdle());
    steps[1].finish(core::JobResult{"b.jpg"});
    EXPECT_TRUE(job.isFinished() && jobs.isIdle());
    EXPECT_EQ(job.items[0].result->error().code, ErrorCode::Corrupt);
    EXPECT_EQ(job.items[1].result->value().file, "b.jpg");
    EXPECT_EQ(changes, 3);
}

TEST_F(JobsTest, CancelWaitsOnlyForAFileThatIsBeingWritten)
{
    const uint64_t writing = start({{"a"}, {"b"}}), rendering = start({{"c"}});
    ASSERT_TRUE(steps[0].startWriting());
    jobs.close();
    EXPECT_TRUE(jobs.find(rendering)->isFinished());
    EXPECT_FALSE(steps[1].startWriting());
    EXPECT_FALSE(jobs.isIdle());
    steps[0].finish(core::JobResult{"a.jpg"});
    EXPECT_TRUE(jobs.isIdle());
    EXPECT_EQ(steps.size(), 2u);
    EXPECT_TRUE(*jobs.find(writing)->items[0].result);
    EXPECT_EQ(jobs.find(writing)->items[1].result->error().code, ErrorCode::Cancelled);
    EXPECT_TRUE(jobs.find(start({{"d"}}))->cancelled);
}

TEST_F(JobsTest, SeveralPhotosAtOnce)
{
    const core::Job & job = *jobs.find(start({{"a"}, {"b"}, {"c"}, {"d"}}, {2}));
    ASSERT_EQ(steps.size(), 2u);
    ASSERT_TRUE(steps[0].startWriting() && steps[1].startWriting());
    steps[1].finish(core::JobResult());
    ASSERT_EQ(steps.size(), 3u);
    EXPECT_EQ(steps[2].photo().path, "c");
    ASSERT_TRUE(jobs.cancel(job.number));
    EXPECT_FALSE(job.isFinished());
    steps[0].finish(core::JobResult());
    EXPECT_TRUE(job.isFinished());
    EXPECT_EQ(steps.size(), 3u);
    EXPECT_TRUE(*job.items[0].result && *job.items[1].result);
    EXPECT_FALSE(*job.items[2].result || *job.items[3].result);
}
