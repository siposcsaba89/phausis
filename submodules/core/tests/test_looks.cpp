#include <atomic>
#include <format>
#include <future>
#include <core/command_list.h>
#include <core/parallel.h>
#include "workspace_support.h"

namespace
{
using core::Value;

const std::string PHOTO = "D:/photos/a.CR2";

class Looks : public WorkspaceTest
{
protected:
    Looks()
    {
        fitter->report.rating = model::LookRating::Provisional;
        fitter->report.look.emplace().picture_style = "Neutral";
        fitter->report.scenes = {{A, {2.0f, 5.0f}, {}}};
        fitter->report.skipped = {{B, model::SkipReason::SameScene}};
        for (const model::PhotoId & photo : {A, B})
            source->photos[photo].metadata.picture_style = "Neutral";
    }

    model::Result<Value> call(std::string_view command, const Value::Object & arguments)
    {
        std::optional<model::Result<Value>> result;
        core::run(*workspace, command, arguments, Actor::User, [&](model::Result<Value> answer) { result = std::move(answer); });
        settle();
        return result.value();
    }
    color::ProfileId own(size_t index = 0) const { return looks->looks.at(index).id; }
    std::string id(size_t index = 0) const { return color::toString(own(index)); }
    const core::JobItem & item(int64_t job) { return workspace->jobs().find(uint64_t(job))->items.at(0); }
};
}

TEST_F(Looks, AnEditedPhotoKeepsItsLookAndADeletedOneComesBack)
{
    ASSERT_TRUE(looks->add({fitter->report.look.value(), {"Canon EOS 77D"}}));
    loaded(A);
    setExposure(B, 1.0f);
    settle();
    ASSERT_EQ(loaded(B).state()->profile, NEUTRAL.id);

    ASSERT_TRUE(call("use_look", {{"id", id()}}));
    EXPECT_EQ(loaded(A).state()->profile, own());
    EXPECT_EQ(loaded(B).state()->profile, NEUTRAL.id);

    setExposure(A, 1.0f);
    waitForSave();
    const color::ProfileId used = own();
    ASSERT_TRUE(call("delete_look", {{"id", id()}}));
    EXPECT_EQ(count(EventType::ProfileMissing), 1);
    EXPECT_TRUE(loaded(A).isProfileMissing());
    EXPECT_EQ(loaded(A).state()->profile, used);

    looks->looks = looks->deleted;
    ASSERT_TRUE(call("list_looks", {}));
    EXPECT_FALSE(loaded(A).isProfileMissing());
}

TEST_F(Looks, LearningReportsAndSavesWithoutUsing)
{
    const Value::Object arguments{{"camera", "Canon EOS 77D"}, {"folder", "D:/photos"}, {"picture_style", "Neutral"}};
    const auto job = call("learn_look", arguments);
    ASSERT_TRUE(job) << job.error().message;
    const auto status = call("job_status", {{"job", *job->find("job")}});
    const Value & result = std::get<Value::List>(status->find("photos")->data).at(0);
    EXPECT_EQ(*result.find("state"), Value("done"));
    EXPECT_EQ(*result.find("found"), Value(3));
    EXPECT_EQ(*result.find("look")->find("in_use"), Value(false));
    EXPECT_EQ(*std::get<Value::List>(result.find("skipped")->data).at(0).find("reason"), Value("same_scene"));
    EXPECT_EQ(fitter->request.photos, (std::vector{A, B, C}));
    EXPECT_EQ(fitter->request.cameras.size(), 2u);
    EXPECT_TRUE(fitter->request.present_look);
    EXPECT_EQ(looks->looks.size(), 1u);
    EXPECT_EQ(loaded(A).state()->profile, NEUTRAL.id);

    fitter->report = {};
    const auto refused = call("learn_look", arguments);
    EXPECT_FALSE(item(std::get<int64_t>(refused->find("job")->data)).result->value().learned->saved);
    EXPECT_EQ(looks->looks.size(), 1u);
    EXPECT_FALSE(call("learn_look", {{"camera", "Canon EOS 77D"}}));
}

TEST_F(Looks, ACancelledJobLeavesNoLook)
{
    const auto job = core::startLearningLook(*workspace, {.photos = {A}, .camera = "Canon EOS 77D"});
    ASSERT_TRUE(job);
    EXPECT_EQ(core::startLearningLook(*workspace, {.photos = {A}, .camera = "x"}).error().code, ErrorCode::Busy);
    workers->runOne();
    ASSERT_TRUE(workspace->jobs().cancel(*job));
    settle();
    EXPECT_TRUE(looks->looks.empty());
    EXPECT_EQ(item(int64_t(*job)).result->error().code, ErrorCode::Cancelled);
}

TEST_F(Looks, ManyPhotosAreReducedToFittingOnes)
{
    for (int i = 0; i < 100; ++i)
    {
        model::PhotoInfo info = photoInfo();
        info.metadata.picture_style = i % 2 ? "Neutral" : "Auto";
        addPhoto({std::format("D:/many/{:03}.CR2", i)}, info);
    }
    ASSERT_TRUE(core::startLearningLook(*workspace, {.folder = "D:/many", .camera = "Canon EOS 77D", .picture_style = "Neutral"}));
    settle();
    ASSERT_EQ(fitter->request.photos.size(), model::LookRequest::MAX_PHOTOS);
    for (const model::PhotoId & photo : fitter->request.photos)
        EXPECT_EQ(source->photos[photo].metadata.picture_style, "Neutral");
}

TEST(Parallel, WorksInsideItsOwnPoolAndPassesExceptionsOn)
{
    core::WorkerThreads pool(1);
    std::promise<int> sum;
    pool.run(core::WorkKind::Load, [&] {
        std::atomic<int> total = 0;
        core::runParallel(pool, 3, 100, [&](size_t i) { total += int(i); });
        sum.set_value(total);
    });
    auto result = sum.get_future();
    ASSERT_EQ(result.wait_for(10s), std::future_status::ready);
    EXPECT_EQ(result.get(), 4950);
    EXPECT_THROW(core::runParallel(pool, 1, 10, [](size_t) { throw std::runtime_error("x"); }), std::runtime_error);
}
