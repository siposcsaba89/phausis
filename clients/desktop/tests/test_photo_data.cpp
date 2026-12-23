#include <thread>
#include <gtest/gtest.h>
#include <logic/photo_data.h>
#include "text_support.h"
#include "workspace_support.h"

using namespace desktop;

namespace
{
class PhotoDataTest : public WorkspaceTest
{
protected:
    void waitForData()
    {
        data.update();
        for (int i = 0; i < 500 && !data.isIdle(); ++i)
        {
            std::this_thread::sleep_for(10ms);
            workspace->runPending();
        }
    }
    int reads(const model::PhotoId & photo)
    {
        const std::lock_guard lock(source->mutex);
        return source->reads[photo];
    }

    PhotoData data{*workspace, [] {}};
};
}

TEST_F(PhotoDataTest, ReadsOnlyThePhotoTheUserStaysOn)
{
    const catalog::FileStamp a{A.path, 1, 1}, b{B.path, 1, 1};
    data.show(&a);
    now += PhotoData::PAUSE / 2;
    data.update();
    data.show(&b);
    now += PhotoData::PAUSE;
    waitForData();
    EXPECT_TRUE(data.isKnown(b));
    EXPECT_EQ(reads(A), 0);
    EXPECT_EQ(reads(B), 1);
    data.show(&a);
    EXPECT_TRUE(data.data());
    EXPECT_FALSE(data.isKnown(a));
    data.show(nullptr);
    EXPECT_FALSE(data.nextDeadline());
}

TEST_F(PhotoDataTest, KnowsALoadedPhotoAtOnce)
{
    const catalog::FileStamp a{A.path, 1, 1};
    loaded(A);
    data.show(&a);
    EXPECT_TRUE(data.isKnown(a));
    EXPECT_EQ(reads(A), 1);
}

TEST(CaptureTexts, AreWrittenAsOnACamera)
{
    const Texts hungarian = textsIn("hu");
    EXPECT_EQ(shutterText(ENGLISH, 0.004), "1/250 s");
    EXPECT_EQ(shutterText(ENGLISH, 1.0 / 60.0), "1/60 s");
    EXPECT_EQ(shutterText(ENGLISH, 0.00025), "1/4000 s");
    EXPECT_EQ(shutterText(ENGLISH, 0.25), "1/4 s");
    EXPECT_EQ(shutterText(hungarian, 0.3), "0,3 s");
    EXPECT_EQ(shutterText(hungarian, 1.3), "1,3 s");
    EXPECT_EQ(shutterText(ENGLISH, 30.0), "30 s");
    EXPECT_EQ(core::cameraName({.make = "Canon", .model = "Canon EOS 77D"}), "Canon EOS 77D");
    EXPECT_EQ(core::cameraName({.make = "OLYMPUS CORPORATION", .model = "E-M10"}), "OLYMPUS E-M10");
    EXPECT_EQ(core::cameraName({}), "");
}
