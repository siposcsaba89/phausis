#include <format>
#include <core/photo_changes.h>
#include <gtest/gtest.h>
#include <xmp_rating.h>
#include <workspace_support.h>

using core::Flag;
using core::Mark;

namespace
{
const std::string RDF = "xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"";
const std::string XMP = "xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\"";
const fs::path FOLDER = testPath("D:/photos");
const model::PhotoId RAW{FOLDER / "IMG_1.CR2"};
const model::PhotoId JPEG{FOLDER / "IMG_1.JPG"};

std::string lightroom(std::string_view rating)
{
    return std::format("<x:xmpmeta xmlns:x=\"adobe:ns:meta/\" x:xmptk=\"Adobe XMP Core 7.0-c000 1.000000, 0000/00/00-00:00:00        \">\n"
        " <rdf:RDF {}>\n  <rdf:Description rdf:about=\"\"\n    {}\n    xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\"\n"
        "   xmp:CreatorTool=\"Adobe Lightroom Classic 13.0 (Windows)\"\n   xmp:Rating=\"{}\"\n   xmp:Label=\"Red\"\n   crs:Exposure2012=\"+0.50\">\n"
        "   <crs:ToneCurvePV2012>\n    <rdf:Seq>\n     <rdf:li>0, 0</rdf:li>\n    </rdf:Seq>\n   </crs:ToneCurvePV2012>\n"
        "  </rdf:Description>\n </rdf:RDF>\n</x:xmpmeta>\n", RDF, XMP, rating);
}

std::string darktable(std::string_view rating)
{
    return std::format("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<x:xmpmeta xmlns:x=\"adobe:ns:meta/\" x:xmptk=\"XMP Core 4.4.0-Exiv2\">\n"
        " <rdf:RDF {}>\n  <rdf:Description rdf:about=\"\"\n    {}\n    xmlns:darktable=\"http://darktable.sf.net/\"\n   xmp:Rating=\"{}\"\n"
        "   darktable:xmp_version=\"5\">\n   <darktable:history>\n    <rdf:Seq>\n     <rdf:li darktable:num=\"0\"/>\n    </rdf:Seq>\n"
        "   </darktable:history>\n  </rdf:Description>\n </rdf:RDF>\n</x:xmpmeta>\n", RDF, XMP, rating);
}

std::string withContent(std::string_view content)
{
    return std::format("<rdf:RDF {} {}><rdf:Description>{}</rdf:Description></rdf:RDF>", RDF, XMP, content);
}

std::optional<int> rating(std::string_view text)
{
    return core::readXmpRating(text).value();
}

class XmpMarks : public WorkspaceTest
{
protected:
    XmpMarks()
    {
        addPhoto(RAW);
    }

    void write(const char * name, std::string text)
    {
        files->files[FOLDER / name] = std::move(text);
    }
    Mark listed(const model::PhotoId & photo = RAW)
    {
        Mark mark;
        core::listPhotos(*workspace, FOLDER, [&](const auto & photos) {
            mark = std::ranges::find(photos.value(), photo, &core::ListedPhoto::photo)->mark;
        });
        settle();
        return mark;
    }
};
}

TEST(XmpRating, IsReadInEveryForm)
{
    EXPECT_EQ(rating(lightroom("4")), 4);
    EXPECT_EQ(rating(darktable("-1")), -1);
    EXPECT_EQ(rating(darktable("0")), 0);
    EXPECT_EQ(rating(withContent("<xmp:Rating> 3\n</xmp:Rating>")), 3);
    EXPECT_EQ(rating(withContent("<xmp:Rating><!-- x -->&#50;</xmp:Rating>")), 2);
    EXPECT_EQ(rating(withContent("<xmp:Rating>5.0</xmp:Rating>")), 5);
    EXPECT_EQ(rating("\xEF\xBB\xBF<?xpacket begin=\"\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>" + withContent("<xmp:Rating>1</xmp:Rating>") +
        "<?xpacket end=\"w\"?>\n   \n"), 1);
    EXPECT_EQ(rating("<r:RDF xmlns:r=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><r:Description xmlns:xap=\"http://ns.adobe.com/xap/1.0/\" "
        "xap:Rating='2'/></r:RDF>"), 2);
    std::string wide = "\xFF\xFE";
    for (const char c : lightroom("5"))
        wide += {c, '\0'};
    EXPECT_EQ(rating(wide), 5);
}

TEST(XmpRating, IsEmptyWithoutAValidOneOfThePhotoItself)
{
    for (const char * value : {"", "6", "-2", "2.5", "nan", "inf", "1e400", "five", "3 4", "00000000000000000000000000000000000000003"})
        EXPECT_EQ(rating(lightroom(value)), std::nullopt) << value;
    EXPECT_EQ(rating(withContent("")), std::nullopt);
    EXPECT_EQ(rating(withContent("<Rating>3</Rating><xmp:Rating><xmp:Other>3</xmp:Other></xmp:Rating>")), std::nullopt);
    EXPECT_EQ(rating(withContent("<xmp:Pantry><rdf:Bag><rdf:li xmp:Rating=\"3\"><xmp:Rating>3</xmp:Rating></rdf:li></rdf:Bag></xmp:Pantry>")),
        std::nullopt);
    EXPECT_EQ(rating("<html/>"), std::nullopt);
}

TEST(XmpRating, DamagedAndHostileFilesAreRefused)
{
    const std::string whole = lightroom("4");
    for (size_t size = 0; size < whole.rfind('>'); ++size)
        EXPECT_FALSE(core::readXmpRating(whole.substr(0, size))) << size;
    EXPECT_FALSE(core::readXmpRating(std::string(5000, '\0')));
    EXPECT_FALSE(core::readXmpRating(withContent("<xmp:Rating>3</xmp:Rating>\xFF")));
    EXPECT_FALSE(core::readXmpRating("<!DOCTYPE a [<!ENTITY a \"3\"><!ENTITY b \"&a;&a;\">]>" + withContent("<xmp:Rating>&a;</xmp:Rating>")));
    EXPECT_FALSE(core::readXmpRating("<!DOCTYPE a SYSTEM \"file:///D:/a.dtd\">" + withContent("<xmp:Rating>3</xmp:Rating>")));
    std::string deep;
    for (int i = 0; i < 200'000; ++i)
        deep += "<a>";
    EXPECT_FALSE(core::readXmpRating(deep));
    EXPECT_EQ(rating(withContent("<xmp:Rating>" + std::string(5'000'000, '3') + "</xmp:Rating>")), std::nullopt);
}

TEST_F(XmpMarks, BothNamesCountInAnyCase)
{
    EXPECT_EQ(listed(), Mark());
    write("img_1.XMP", lightroom("4"));
    EXPECT_EQ(listed(), Mark{4});
    EXPECT_EQ(loaded(RAW).mark(), Mark{4});
    write("IMG_1.CR2.xmp", darktable("-1"));
    EXPECT_EQ(listed(), (Mark{0, Flag::Rejected}));
    write("IMG_1.CR2.xmp", withContent(""));
    EXPECT_EQ(listed(), Mark{4});
    write("IMG_1.CR2.xmp", darktable("0"));
    EXPECT_EQ(listed(), Mark());
    EXPECT_EQ(listed(A), Mark());
}

TEST_F(XmpMarks, JpegHasOneOnlyWithoutARawFile)
{
    files->files[JPEG.path] = "jpeg";
    write("IMG_1.xmp", lightroom("4"));
    core::EditFiles edits(files, FALLBACK);
    EXPECT_EQ(edits.listPhotos(FOLDER).value().size(), 4u);
    EXPECT_EQ(listed(), Mark{4});
    files->files.erase(RAW.path);
    EXPECT_EQ(listed(JPEG), Mark{4});
    EXPECT_EQ(edits.load(JPEG).value().foreign_mark, Mark{4});
}

TEST_F(XmpMarks, SavedFileCountsAlsoWithoutStars)
{
    write("IMG_1.xmp", lightroom("4"));
    ASSERT_TRUE(core::startMarking(*workspace, {RAW}, {.rating = 0}));
    waitForSave();
    const std::string xmp = files->files[FOLDER / "IMG_1.xmp"];
    EXPECT_EQ(xmp, lightroom("4")) << "it is never written";
    start();
    EXPECT_EQ(listed(), Mark());
    EXPECT_EQ(loaded(RAW).mark(), Mark());
}

TEST_F(XmpMarks, EditKeepsTheStars)
{
    write("IMG_1.xmp", lightroom("4"));
    ASSERT_EQ(loaded(RAW).mark(), Mark{4});
    EXPECT_TRUE(workspace->unsavedPhotos().empty());
    EXPECT_FALSE(files->files.contains(editOf(RAW)));
    setExposure(RAW, 1.0f);
    waitForSave();
    write("IMG_1.xmp", lightroom("1"));
    EXPECT_EQ(listed(), Mark{4}) << "from now on the saved mark counts";
    start();
    EXPECT_EQ(listed(), Mark{4});
    EXPECT_EQ(loaded(RAW).mark(), Mark{4});
}

TEST_F(XmpMarks, ChangeOfAnotherProgramReachesALoadedPhoto)
{
    write("IMG_1.xmp", lightroom("4"));
    loaded(RAW);
    write("IMG_1.xmp", lightroom("2"));
    EXPECT_EQ(listed(), Mark{2});
    EXPECT_EQ(loaded(RAW).mark(), Mark{2});
    EXPECT_EQ(count(EventType::MarkChanged), 1);
    EXPECT_TRUE(workspace->unsavedPhotos().empty());

    write("IMG_1.xmp", lightroom("5").substr(0, 300));
    EXPECT_EQ(listed(), Mark{2}) << "a damaged file changes nothing";

    write("IMG_1.xmp", lightroom("3"));
    setExposure(RAW, 1.0f);
    waitForSave();
    EXPECT_EQ(loaded(RAW).mark(), Mark{3}) << "read again when the edit is saved";
    EXPECT_NE(files->files[editOf(RAW)].find("\"rating\": 3"), std::string::npos);
    EXPECT_TRUE(workspace->unsavedPhotos().empty());

    ASSERT_TRUE(core::startMarking(*workspace, {RAW}, {.rating = 1}));
    settle();
    write("IMG_1.xmp", lightroom("5"));
    EXPECT_EQ(listed(), Mark{1}) << "not saved yet";
    waitForSave();
    EXPECT_EQ(loaded(RAW).mark(), Mark{1});
}

TEST_F(XmpMarks, FileThatCannotBeReadIsReportedOnce)
{
    std::vector<fs::path> reported;
    core::EditFiles edits(files, FALLBACK, [&](const fs::path & file, const std::string &) { reported.push_back(file); });
    write("IMG_1.CR2.xmp", "damaged");
    write("IMG_1.xmp", lightroom("4"));
    EXPECT_EQ(edits.foreignMark(RAW), Mark{4});
    write("IMG_1.xmp", std::string(17 * 1024 * 1024, ' '));
    for (int i = 0; i < 3; ++i)
    {
        EXPECT_EQ(edits.foreignMark(RAW), std::nullopt);
        EXPECT_EQ(edits.listPhotos(FOLDER).value().size(), 4u);
        EXPECT_EQ(edits.load(RAW).value().foreign_mark, Mark());
    }
    EXPECT_EQ(reported, (std::vector{FOLDER / "IMG_1.CR2.xmp", FOLDER / "IMG_1.xmp"}));
}
