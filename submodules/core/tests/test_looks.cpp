#include <atomic>
#include <format>
#include <future>
#include <core/command_list.h>
#include <core/parallel.h>
#include "workspace_support.h"

namespace
{
using core::Value;

const std::string PHOTO = testPath("D:/photos/a.CR2");

class Looks : public WorkspaceTest
{
protected:
    Looks()
    {
        fitter->report.rating = model::LookRating::Provisional;
        fitter->report.look.emplace().picture_style = "Neutral";
        fitter->report.scenes = {{A, {2.0f, 5.0f}, {}}};
        fitter->report.skipped = {{B, model::SkipReason::NoMatch}};
        fitter->found.groups = {{{"Canon EOS 77D", "Canon EOS 9000D"}, "Auto", 9, {A, B, C}},
            {{"Canon EOS 77D", "Canon EOS 9000D"}, "Neutral", 8, {A, B, C}, false, {model::LookGap::BlueSky}},
            {{"E-M1"}, {}, 1, {C}}};
        fitter->found.suggested = 1;
        fitter->found.skipped = {{C, model::SkipReason::Monochrome}};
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
    const Value::Object arguments{{"folder", testPath("D:/photos")}};
    const auto job = call("learn_look", arguments);
    ASSERT_TRUE(job) << job.error().message;
    const auto status = call("job_status", {{"job", *job->find("job")}});
    const Value & result = std::get<Value::List>(status->find("photos")->data).at(0);
    EXPECT_EQ(*result.find("state"), Value("done"));
    EXPECT_EQ(*result.find("found"), Value(3));
    EXPECT_EQ(*result.find("look")->find("in_use"), Value(false));
    EXPECT_EQ(std::get<Value::List>(result.find("skipped")->data).size(), 2u);
    EXPECT_EQ(*result.find("group")->find("missing"), Value(Value::List{"blue_sky"}));
    EXPECT_EQ(fitter->photos, (std::vector{A, B, C}));
    EXPECT_EQ(fitter->request.photos, (std::vector{A, B, C}));
    EXPECT_EQ(fitter->request.cameras.size(), 2u);
    EXPECT_EQ(fitter->request.picture_style, "Neutral");
    EXPECT_EQ(looks->looks.at(0).cameras, fitter->request.cameras);
    EXPECT_TRUE(fitter->request.present_look);
    const core::JobStage stage = item(std::get<int64_t>(job->find("job")->data)).stage;
    EXPECT_TRUE(stage.activity == core::JobActivity::ComparePhotos && stage.done == 1 && stage.total == 2);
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
    const auto job = core::startLearningLook(*workspace, {.photos = {A}});
    ASSERT_TRUE(job);
    EXPECT_EQ(core::startLearningLook(*workspace, {.photos = {A}}).error().code, ErrorCode::Busy);
    workers->runOne();
    ASSERT_TRUE(workspace->jobs().cancel(*job));
    settle();
    EXPECT_TRUE(looks->looks.empty());
    EXPECT_EQ(item(int64_t(*job)).result->error().code, ErrorCode::Cancelled);
}

TEST_F(Looks, TheWishChoosesTheGroup)
{
    const auto learn = [&](core::LookWish wish) {
        fitter->request = {};
        const auto job = core::startLearningLook(*workspace, {.photos = {A}}, std::move(wish));
        settle();
        return item(int64_t(job.value())).result->value().learned;
    };
    learn({.picture_style = "Auto"});
    EXPECT_EQ(fitter->request.picture_style, "Auto");
    learn({.camera = "Canon EOS 9000D"});
    EXPECT_EQ(fitter->request.picture_style, "Neutral");
    learn({.picture_style = std::string(core::UNKNOWN_STYLE)});
    EXPECT_EQ(fitter->request.cameras, std::vector<std::string>{"E-M1"});
    const size_t saved = looks->looks.size();
    const auto refused = learn({.camera = "E-M1", .picture_style = "Auto"});
    EXPECT_FALSE(refused->group || refused->saved || refused->report.refusal.empty());
    EXPECT_EQ(looks->looks.size(), saved);
}

TEST_F(Looks, CheckingChangesNothing)
{
    const auto job = call("check_look_photos", {{"folder", testPath("D:/photos")}});
    ASSERT_TRUE(job) << job.error().message;
    const auto status = call("job_status", {{"job", *job->find("job")}});
    const Value & result = std::get<Value::List>(status->find("photos")->data).at(0);
    EXPECT_EQ(*result.find("suggested"), Value(1));
    EXPECT_EQ(std::get<Value::List>(result.find("groups")->data).size(), 3u);
    EXPECT_TRUE(looks->looks.empty() && fitter->request.photos.empty());
}

TEST_F(Looks, HiddenFoldersAreLeftOut)
{
    const fs::path hidden = fs::path(testPath("D:/photos/hidden")), visible = fs::path(testPath("D:/photos/trip"));
    files->files[hidden / "x.CR2"] = files->files[visible / "y.CR2"] = "x";
    files->hidden_folders = {hidden};
    ASSERT_TRUE(call("check_look_photos", {{"folder", testPath("D:/photos")}, {"subfolders", true}}));
    EXPECT_TRUE(std::ranges::contains(fitter->photos, model::PhotoId{visible / "y.CR2"}));
    EXPECT_FALSE(std::ranges::contains(fitter->photos, model::PhotoId{hidden / "x.CR2"}));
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
