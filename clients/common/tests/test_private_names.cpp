#include <gtest/gtest.h>
#include <common/private_names.h>

using common::PrivateNames;

namespace
{
std::string utf8(const char8_t * text)
{
    return reinterpret_cast<const char *>(text);
}

PrivateNames someNames()
{
    PrivateNames names;
    names.addKnown(u8"C:\\Users\\Ádám\\AppData\\Local\\PixelLight", "<data>");
    names.addFolder(u8"D:\\Családi fotók\\2024 nyár");
    names.addWord(L"\u00C1d\u00E1m", "<user>");
    names.addWord(L"al", "<user>");
    names.addWord(L"NAGYGEP", "<computer>");
    return names;
}
}

TEST(PrivateNames, EachFolderGetsItsNumber)
{
    PrivateNames names = someNames();
    const auto replaced = [&](const char8_t * text) { return names.replaceIn(utf8(text)); };
    EXPECT_EQ(replaced(u8"\"D:\\Családi fotók\\2024 nyár\\IMG_1.CR2\" opened"), "\"<photos1>\\IMG_1.CR2\" opened");
    EXPECT_EQ(replaced(u8"cannot read d:/CSALÁDI FOTÓK/2024 Nyár/IMG_2.CR2: damaged"), "cannot read <photos1>/IMG_2.CR2: damaged");
    EXPECT_EQ(replaced(u8"\"last_folder\": \"D:\\\\Családi fotók\\\\2024 nyár\","), "\"last_folder\": \"<photos1>\",");
    EXPECT_EQ(replaced(u8"D:\\Családi fotók\\2024 nyár could not be opened"), "<photos1> could not be opened");
    EXPECT_EQ(replaced(u8"\"D:\\Családi fotók\\2024 nyár\\Kati\\\" and \\\\NAS\\képek\\a.jpg"), "\"<photos2>\\\" and <photos3>\\a.jpg");
    EXPECT_EQ(replaced(u8"\\\\?\\UNC\\nas\\Képek\\b.jpg, \\\\?\\D:\\Családi fotók\\2024 nyár\\c.jpg"),
        "<photos3>\\b.jpg, \\\\?\\<photos1>\\c.jpg");
    EXPECT_EQ(replaced(u8"move C:\\Users\\DM5A~1\\Pictures\\d.CR2 to E:\\Kati\\d.CR2"), "move <photos4>\\d.CR2 to <photos5>\\d.CR2");
}

TEST(PrivateNames, UnknownFoldersInASentenceAreLeftOutCompletely)
{
    PrivateNames names = someNames();
    EXPECT_EQ(names.replaceIn("E:\\Kati and Joe could not be opened\nnext line"), "<photos1>\nnext line");
    EXPECT_EQ(names.replaceIn("cannot create E:\\Kati and Joe (system error 183)"), "cannot create <photos2> (system error 183)");
    EXPECT_EQ(names.replaceIn("\"E:\\Kati and Joe\\\": 7 photos"), "\"<photos2>\\\": 7 photos");
}

TEST(PrivateNames, OtherTextStays)
{
    PrivateNames names = someNames();
    const auto replaced = [&](const char8_t * text) { return names.replaceIn(utf8(text)); };
    EXPECT_EQ(replaced(u8"C:\\Users\\Ádám\\AppData\\Local\\PixelLight\\edits\\x.json"), "<data>\\edits\\x.json");
    EXPECT_EQ(replaced(u8"ÁDÁM on nagygep, Ádámka, normal alarm"), utf8(u8"<user> on <computer>, Ádámka, normal alarm"));
    EXPECT_EQ(replaced(u8"https://www.pixellight.example/a 10:30 and/or 1/125"), "https://www.pixellight.example/a 10:30 and/or 1/125");
    EXPECT_EQ(replaced(u8""), "");
}

#ifndef _WIN32
TEST(PrivateNames, PathsFromTheRootAreFound)
{
    PrivateNames names;
    names.addKnown("/home/kati/.local/share/PixelLight", "<data>");
    names.addFolder(u8"/home/kati/Családi fotók");
    names.addWord(L"kati", "<user>");
    const auto replaced = [&](const char8_t * text) { return names.replaceIn(utf8(text)); };
    EXPECT_EQ(replaced(u8"Folder \"/home/kati/Családi fotók/\" opened"), "Folder \"<photos1>/\" opened");
    EXPECT_EQ(replaced(u8"cannot read /home/kati/Családi fotók/a.CR2: damaged"), "cannot read <photos1>/a.CR2: damaged");
    EXPECT_EQ(replaced(u8"/home/kati/Családi fotók could not be opened"), "<photos1> could not be opened");
    EXPECT_EQ(replaced(u8"\"/media/Joe: 2024 \\ * trip/b.CR2\" opened"), "\"<photos2>/b.CR2\" opened");
    EXPECT_EQ(replaced(u8"/home/kati/.local/share/PixelLight/edits/x.json of kati"), "<data>/edits/x.json of <user>");
    EXPECT_EQ(replaced(u8"https://www.pixellight.example/a 1/125 and/or +/-2 é/b"), utf8(u8"https://www.pixellight.example/a 1/125 and/or +/-2 é/b"));
}
#endif
