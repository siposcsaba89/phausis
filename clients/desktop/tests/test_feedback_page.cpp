#include <vector>
#include <gtest/gtest.h>
#include <logic/feedback_page.h>

using namespace desktop;

TEST(FeedbackPage, TellsOnlyTheSystemAndTheChosenGraphics)
{
    const std::vector<std::string> facts{"Phausis 1.0.0", "Windows: 11 Pro 25H2, build 26200.1", "Processor: Ryzen, 32 threads",
        "Language of Windows: hu-HU, region hu-HU", "Graphics: Other, 2.0 GB; more", "Graphics, chosen: GTX 1080, 8.0 GB, driver 581.1; largest picture 32768",
        "Screen: A name, 1920 x 1080"};
    EXPECT_EQ(describeForFeedback(facts), "Windows: 11 Pro 25H2, build 26200.1; GTX 1080, 8.0 GB, driver 581.1");
    EXPECT_EQ(describeForFeedback({}), "");
}

TEST(FeedbackPage, KeepsTheTextInOneField)
{
    EXPECT_EQ(feedbackPage("hu", "1.0.0-beta.2", "Ubuntu 24.04; A&B #1 é"),
        "https://siposcsaba89.github.io/phausis-releases/feedback-hu.html#version=1.0.0-beta.2&computer=Ubuntu%2024.04%3B%20A%26B%20%231%20%C3%A9");
    EXPECT_TRUE(feedbackPage("en", "", "").contains("/feedback.html#"));
}
