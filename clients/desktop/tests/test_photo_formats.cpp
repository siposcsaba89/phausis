#include <algorithm>
#include <sstream>
#include <core/edit_files.h>
#include <gtest/gtest.h>
#include <rawdecode/rawdecode.h>
#include "logic/photo_formats.h"

TEST(PhotoFormats, TheProgramListsWhatTheReadersRead)
{
    std::vector<std::string> read{".dng"};
    std::istringstream extensions(rawdecode::extensions());
    for (std::string extension; extensions >> extension;)
        read.push_back(extension);
    std::vector<std::string> listed(core::photoExtensions().begin(), core::photoExtensions().end());
    std::ranges::sort(read);
    std::ranges::sort(listed);
    EXPECT_EQ(listed, read);
}

TEST(PhotoFormats, AreShownInTheirOrder)
{
    EXPECT_TRUE(desktop::rawFormatNames().starts_with("CR2, CR3, NEF, ARW, ORF"));
    EXPECT_TRUE(desktop::openedExtensions().starts_with("cr2;cr3;nef;arw;orf;"));
    EXPECT_TRUE(desktop::openedExtensions().ends_with(";dng;jpg;jpeg"));
}
