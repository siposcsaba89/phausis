#include "file_support.h"
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <random>
#include <file_replacing.h>
#include <model/tone.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace
{
std::shared_ptr<const model::EditState> state(float exposure)
{
    model::EditState result;
    result.profile = STANDARD.id;
    result.tone.exposure = exposure;
    return std::make_shared<const model::EditState>(result);
}

core::SavedEdit edit(float exposure = 0.7f)
{
    return {{{state(0.0f), Operation::Original}, {state(exposure), param::exposure, Actor::User}}, 1};
}

class EditFiles : public testing::Test
{
protected:
    EditFiles()
    {
        files->files[A.path] = "pixels a";
        files->files[B.path] = "pixels b";
    }

    core::LoadedEdit load(const model::PhotoId & photo)
    {
        return edits.load(photo).value();
    }

    core::SaveResult save(const model::PhotoId & photo, const core::SavedEdit & edit)
    {
        const core::LoadedEdit before = load(photo);
        return edits.save(photo, edit, before.fingerprint, before.content).value();
    }

    float exposure(const model::PhotoId & photo)
    {
        const auto loaded = load(photo).edit;
        return loaded ? loaded->history[loaded->position].state->tone.exposure : 0.0f;
    }

    std::shared_ptr<FakeFiles> files = std::make_shared<FakeFiles>();
    core::EditFiles edits{files, FALLBACK};
};

class EditFilesOnDisk : public testing::Test
{
protected:
    EditFilesOnDisk()
    {
#ifdef _WIN32
        const int process = _getpid();
#else
        const int process = getpid();
#endif
        folder = fs::temp_directory_path() / fs::path(u8"Phausis tesztképek őű " + number(process));
        fs::create_directories(folder / "photos");
        photo.path = folder / "photos" / fs::path(u8"Árvíztűrő kép 1.CR2");
        writeFile(photo.path, std::string(100000, 'x'));
    }
    ~EditFilesOnDisk() override
    {
        fs::remove_all(folder);
    }

    static std::u8string number(int value)
    {
        const std::string text = std::to_string(value);
        return {text.begin(), text.end()};
    }
    static void writeFile(const fs::path & path, const std::string & text)
    {
        std::ofstream(path, std::ios::binary) << text;
    }
    std::set<fs::path> names() const
    {
        std::set<fs::path> result;
        for (const auto & entry : fs::directory_iterator(folder / "photos"))
            result.insert(entry.path().filename());
        return result;
    }

    fs::path folder;
    model::PhotoId photo;
    core::EditFiles edits{std::make_shared<core::DiskFileSystem>(), {}};
};
}

TEST_F(EditFiles, RoundTripOfEverything)
{
    model::EditState full;
    full.process_version = 3;
    full.profile = {"me@home", 12};
    full.white_balance.custom.emplace(4321.123f, -0.1f);
    full.tone = {.exposure = 0.7f, .contrast = -33.3f,
                 .curve = {{{0.0f, 0.1f}, {0.33333334f, 0.4f}, {1.0f, 0.9f}}}};
    full.detail = {model::NoiseReduction::Custom, 20.0f, 70.5f, 0.0f};
    full.spots = {{{0.123456f, 0.9f}, 0.0071f, {0.2f, 0.8f}}, {{0.0f, 1.0f}, 0.03f, {0.5f, 0.5f}, true}};
    full.local_adjustments = {{model::LinearShape{{0.123456f, -0.5f}, {0.2f, 1.25f}}, {.exposure = -1.3f, .contrast = 7.0f}},
        {model::RadialShape{{0.3f, 0.7f}, 0.1f, 0.33333334f, -12.5f, 0.0f, true}, {.highlights = -100.0f, .shadows = 3.0f, .saturation = 1.0f}}};
    core::SavedEdit original = edit();
    original.history.push_back({std::make_shared<const model::EditState>(full), Operation::CopySettings, Actor::Ai,
                                core::GroupId(0xfedcba9876543210u)});
    original.history.back().label = "Árvíz \"quoted\"\n";
    original.history.push_back({state(1.5f), Operation::ExternalChange});
    original.position = 2;
    save(A, original);

    const core::LoadedEdit loaded = load(A);
    ASSERT_TRUE(loaded.edit);
    EXPECT_EQ(loaded.edit->position, 2u);
    ASSERT_EQ(loaded.edit->history.size(), original.history.size());
    for (size_t i = 0; i < original.history.size(); ++i)
    {
        const core::HistoryEntry & a = loaded.edit->history[i], & b = original.history[i];
        EXPECT_EQ(*a.state, *b.state);
        EXPECT_EQ(a.action, b.action);
        EXPECT_EQ(a.label, b.label);
        EXPECT_EQ(a.actor, b.actor);
        EXPECT_EQ(a.group, b.group);
    }
    EXPECT_FALSE(loaded.problem);
    EXPECT_FALSE(loaded.read_only);
}

TEST_F(EditFiles, FloatsReadBackExactlyAndStayShort)
{
    save(A, edit(0.7f));
    EXPECT_NE(files->files[editOf(A)].find("\"exposure\":0.7,"), std::string::npos) << files->files[editOf(A)];

    std::mt19937 random(1);
    core::SavedEdit many = edit();
    std::vector<float> values = {0.1f, -0.0f, 1e-45f, 3.4028235e38f, 16777216.0f, 1.0f / 3.0f};
    while (values.size() < 5000)
    {
        const uint32_t bits = random();
        float value;
        std::memcpy(&value, &bits, sizeof value);
        if (std::isfinite(value))
            values.push_back(value);
    }
    for (const float value : values)
        many.history.push_back({state(value), param::exposure});
    save(A, many);
    const auto loaded = load(A).edit.value();
    for (size_t i = 0; i < values.size(); ++i)
    {
        const float read = loaded.history[i + 2].state->tone.exposure;
        ASSERT_EQ(std::memcmp(&read, &values[i], sizeof read), 0) << values[i];
    }
    const std::string & text = files->files[editOf(A)];
    for (size_t at = text.find("\"exposure\":"); at != std::string::npos; at = text.find("\"exposure\":", at + 1))
    {
        const std::string number = text.substr(at + 11, text.find(',', at) - at - 11);
        const size_t digits = std::ranges::count_if(number.substr(0, number.find('e')),
                                                    [](char c) { return c >= '0' && c <= '9'; });
        if (number.find('e') != std::string::npos)
        {
            ASSERT_LE(digits, 9u) << number;
        }
    }
}

TEST_F(EditFiles, UnknownFieldsAreKept)
{
    const std::string text = R"({"format_version": 1, "position": 1, "keywords": {"stars": 5, "x": 0.1}, "history": [
        {"label": "Original", "actor": "program", "state": {"profile": "Standard look@1"}},
        {"label": "Crop", "actor": "user", "time": 12345678901234567,
         "state": {"profile": "Standard look@1", "exposure": 1, "masks": [0.1, 0.2]}}]})";
    files->files[editOf(A)] = text;
    core::SavedEdit loaded = load(A).edit.value();
    EXPECT_EQ(loaded.history[1].state->tone.exposure, 1.0f);
    EXPECT_EQ(loaded.history[1].state->tone.blacks, 0.0f);
    save(A, loaded);
    const std::string & written = files->files[editOf(A)];
    for (const char * part : {R"("keywords": {"stars":5,"x":0.1})", R"("time":12345678901234567)", R"("masks":[0.1,0.2])"})
        EXPECT_NE(written.find(part), std::string::npos) << part << " in " << written;
}

TEST_F(EditFiles, ShadowsWithoutBlacksIsTheOldBlackPoint)
{
    files->files[editOf(A)] = R"({"format_version": 1, "position": 0, "history": [
        {"label": "Original", "actor": "program", "state": {"profile": "Standard look@1", "shadows": 5.0}},
        {"action": "set:shadows", "label": "Shadows", "actor": "user", "state": {"profile": "Standard look@1", "shadows": 40.0}},
        {"label": "Shadows", "actor": "user", "state": {"profile": "Standard look@1", "shadows": -100.0}},
        {"label": "Blacks", "actor": "user", "state": {"profile": "Standard look@1", "shadows": 40.0, "blacks": -20.0}}]})";
    for (int round = 0; round < 2; ++round)
    {
        const core::SavedEdit loaded = load(A).edit.value();
        const auto tone = [&](size_t i) { return loaded.history[i].state->tone; };
        EXPECT_EQ(tone(0), model::Tone());
        EXPECT_NEAR(model::blackPointOf(tone(1).blacks), 40.0f, 1e-4f);
        EXPECT_NEAR(model::blackPointOf(tone(2).blacks), -100.0f, 1e-4f);
        EXPECT_EQ(tone(1).shadows, 0.0f);
        EXPECT_EQ(tone(3).shadows, 40.0f);
        EXPECT_EQ(tone(3).blacks, -20.0f);
        EXPECT_TRUE(loaded.history[3].state->spots.empty());
        save(A, loaded);
    }
}

TEST_F(EditFiles, MissingAndUnknownActionsKeepTheStoredLabel)
{
    files->files[editOf(A)] = R"({"format_version": 1, "position": 0, "history": [
        {"label": "Original", "actor": "program", "state": {"profile": "Standard look@1"}},
        {"action": "set:exposure", "label": "Older label", "actor": "user", "state": {"profile": "Standard look@1"}},
        {"action": "set:grain", "label": "Grain", "actor": "user", "state": {"profile": "Standard look@1"}},
        {"action": "sharpen", "label": "Sharpen", "actor": "user", "state": {"profile": "Standard look@1"}}]})";
    const auto check = [&] {
        const core::SavedEdit loaded = load(A).edit.value();
        const std::vector<std::pair<std::string, std::optional<core::Action>>> expected = {
            {"Original", {}}, {"Older label", param::exposure}, {"Grain", {}}, {"Sharpen", {}}};
        std::vector<std::pair<std::string, std::optional<core::Action>>> entries;
        for (const core::HistoryEntry & entry : loaded.history)
            entries.push_back({entry.label, entry.action});
        EXPECT_EQ(entries, expected);
        return loaded;
    };
    save(A, check());
    check();
    const std::string & written = files->files[editOf(A)];
    for (const char * part : {R"([
    {"label":"Original")", R"("action":"set:grain")", R"("action":"sharpen")"})
        EXPECT_NE(written.find(part), std::string::npos) << part << " in " << written;
}

TEST_F(EditFiles, UnreadableEditIsRenamedAndNeverOverwritten)
{
    const std::string entry = R"({"label": "", "actor": "user", "state": {"profile": "a@1")";
    const std::string bad[] = {
        "", "{", "[]", "null", "{}", R"({"format_version": 0})", R"({"format_version": "1"})",
        R"({"format_version": 1, "position": 0, "history": []})", R"({"format_version": 1, "position": 0, "rating": 6, "history": []})",
        R"({"format_version": 1, "position": 1, "history": [)" + entry + "}}]}",
        R"({"format_version": 1, "position": 0, "history": [)" + entry + R"(, "exposure": "1"}}]})",
        R"({"format_version": 1, "position": 0, "history": [)" + entry + R"(, "exposure": 1e300}}]})",
        R"({"format_version": 1, "position": 0, "history": [)" + entry + R"(, "tone_curve": [[0.5, 1], [0.5, 0]]}}]})",
        R"({"format_version": 1, "position": 0, "history": [)" + entry + R"(, "white_balance_mode": "custom"}}]})",
        R"({"format_version": 1, "position": 0, "history": [)" + entry + R"(, "crop": {"x": 0, "y": 0, "width": 0, "height": 1}}}]})",
        R"({"format_version": 1, "position": 0, "history": [)" + entry + R"(, "crop": {"x": 0}}}]})",
        R"({"format_version": 1, "position": 0, "history": [)" + entry + R"(, "turn": "45"}}]})",
        R"({"format_version": 1, "position": 0, "history": [)" + entry + R"(, "white_balance_mode": "auto"}}]})",
    };
    fs::path aside = editOf(A) += ".corrupt";
    int number = 1;
    for (const std::string & text : bad)
    {
        files->files[editOf(A)] = text;
        const core::LoadedEdit loaded = load(A);
        EXPECT_FALSE(loaded.edit) << text;
        ASSERT_TRUE(loaded.problem) << text;
        EXPECT_EQ(loaded.problem->code, ErrorCode::Corrupt);
        EXPECT_FALSE(files->files.contains(editOf(A)));
        const fs::path expected = number == 1 ? aside : fs::path(aside) += std::to_string(number);
        ASSERT_TRUE(files->files.contains(expected)) << expected;
        EXPECT_EQ(files->files[expected], text);
        ++number;
    }
}

TEST_F(EditFiles, NewerFormatCanOnlyBeViewed)
{
    save(A, edit());
    std::string & text = files->files[editOf(A)];
    text.replace(text.find("\"format_version\": 1"), 19, "\"format_version\": 3");
    const std::string before = text;
    const core::LoadedEdit loaded = load(A);
    EXPECT_TRUE(loaded.read_only);
    EXPECT_EQ(loaded.edit->history[1].state->tone.exposure, 0.7f);
    EXPECT_EQ(edits.save(A, edit(1.0f), {}, loaded.content).error().code, ErrorCode::ReadOnly);
    EXPECT_EQ(files->files[editOf(A)], before);

    files->files[editOf(B)] = R"({"format_version": 7, "layers": []})";
    const core::LoadedEdit other_layout = load(B);
    EXPECT_TRUE(other_layout.read_only);
    EXPECT_FALSE(other_layout.edit);
    EXPECT_TRUE(files->files.contains(editOf(B)));
}

TEST_F(EditFiles, OnlyAFileWithGradientsInItsHistoryHasTheSecondFormat)
{
    core::SavedEdit original = edit();
    save(A, original);
    EXPECT_NE(files->files[editOf(A)].find("\"format_version\": 1"), std::string::npos);
    EXPECT_EQ(files->files[editOf(A)].find("local_adjustments"), std::string::npos);
    model::EditState with_gradient;
    with_gradient.local_adjustments = {{model::LinearShape{{0.0f, 0.0f}, {0.0f, 1.0f}}, {.exposure = -1.0f}}};
    original.history.insert(original.history.begin() + 1, {std::make_shared<const model::EditState>(with_gradient), Operation::AddLocalAdjustment});
    save(A, original);
    EXPECT_NE(files->files[editOf(A)].find("\"format_version\": 2"), std::string::npos);
    EXPECT_FALSE(load(A).read_only);
}

TEST_F(EditFiles, AGradientThatCannotBeShownIsLeftOutOnlyInANewerFile)
{
    const auto text = [](int version) {
        return std::format(R"({{"format_version": {}, "position": 1, "history": [
            {{"label": "", "actor": "user", "state": {{"profile": "a@1", "local_adjustments": [{{"shape": "brush"}}]}}}},
            {{"label": "", "actor": "user", "state": {{"profile": "a@1", "local_adjustments": [{{"shape": "brush", "size": 3}},
                {{"shape": "linear", "start_x": 0, "start_y": 0, "end_x": 0, "end_y": 1, "exposure": -50, "contrast": 0, "highlights": 0,
                "shadows": 0, "saturation": 0}}, {{"shape": "radial", "x": 0}},
                {{"shape": "linear", "start_x": 0, "start_y": 0, "end_x": 0, "end_y": 1, "exposure": -1, "contrast": 0, "highlights": 0,
                "shadows": 0, "saturation": 0, "hue": 5}}]}}}}]}})", version);
    };
    const std::string newer = files->files[editOf(A)] = text(3);
    const core::LoadedEdit loaded = load(A);
    EXPECT_TRUE(loaded.read_only);
    ASSERT_TRUE(loaded.edit);
    EXPECT_TRUE(loaded.edit->history[0].state->local_adjustments.empty());
    EXPECT_EQ(loaded.edit->history[1].state->local_adjustments,
        (model::LocalAdjustments{{model::LinearShape{{0.0f, 0.0f}, {0.0f, 1.0f}}, {.exposure = -1.0f}}}));
    EXPECT_EQ(edits.save(A, edit(), {}, loaded.content).error().code, ErrorCode::ReadOnly);
    EXPECT_EQ(files->files[editOf(A)], newer);
    files->files[editOf(B)] = text(2);
    EXPECT_EQ(load(B).problem.value().code, ErrorCode::Corrupt);
}

TEST_F(EditFiles, FileThatCannotBeOpenedIsAFailedLoad)
{
    save(A, edit());
    files->unreadable.insert(editOf(A));
    EXPECT_EQ(edits.load(A).error().code, ErrorCode::IoFailure);
    EXPECT_TRUE(files->files.contains(editOf(A)));
}

TEST_F(EditFiles, CrashBetweenWritingAndReplacingKeepsTheOldFile)
{
    save(A, edit(1.0f));
    files->crash_before_replace = true;
    EXPECT_THROW(save(A, edit(2.0f)), std::runtime_error);
    files->crash_before_replace = false;
    EXPECT_TRUE(files->files.contains(editOf(A) += ".tmp"));
    EXPECT_EQ(exposure(A), 1.0f);
    save(A, edit(3.0f));
    EXPECT_EQ(exposure(A), 3.0f);
    EXPECT_FALSE(files->files.contains(editOf(A) += ".tmp"));
}

TEST_F(EditFiles, WhereNothingCanBeReplacedACrashOrFailureAtAnyStepLeavesAWholeEdit)
{
    files->replaces = false;
    const auto without_edit = files->files;
    save(A, edit(1.0f));
    const auto saved_once = files->files;
    auto left_by_crash = saved_once;
    left_by_crash[core::nameOfOld(editOf(A))] = left_by_crash.at(editOf(A));
    for (const auto & [before, old] : {std::pair(without_edit, 0.0f), {saved_once, 1.0f}, {left_by_crash, 1.0f}})
    {
        files->files = before;
        files->changes = 0;
        save(A, edit(2.0f));
        EXPECT_EQ(files->files.size(), 3u);
        const int steps = files->changes;
        ASSERT_GE(steps, 2);
        for (const bool crash : {true, false})
            for (int step = 0; step < steps; ++step)
            {
                SCOPED_TRACE(std::format("{} {} {}", crash ? "crash" : "failure", old, step));
                files->files = before;
                const core::LoadedEdit loaded = load(A);
                files->changes = 0;
                files->fail_at = step;
                files->fail_from_there = crash;
                const bool is_saved = edits.save(A, edit(2.0f), loaded.fingerprint, loaded.content).has_value();
                files->fail_at.reset();
                const auto left = files->files;
                const float now = exposure(A);
                EXPECT_TRUE(now == 2.0f || (now == old && !is_saved)) << now;
                files->files = left;
                const auto listed = edits.listPhotos(A.path.parent_path()).value();
                ASSERT_EQ(listed.size(), 2u);
                EXPECT_EQ(listed[0].is_edited, now != 0.0f);
                EXPECT_FALSE(listed[1].has_edit);
                EXPECT_EQ(exposure(A), now);
                save(A, edit(3.0f));
                EXPECT_EQ(exposure(A), 3.0f);
                EXPECT_EQ(files->files.size(), 3u);
            }
    }
}

TEST_F(EditFiles, ReadingBetweenTwoStepsOfSavingFindsTheOldEditAndDoesNotStopTheSaving)
{
    files->replaces = false;
    core::EditFiles other(files, FALLBACK);
    for (const bool is_listed : {true, false})
        for (const int times : {1, 100})
        {
            SCOPED_TRACE(std::format("{} {}", is_listed, times));
            save(A, edit(1.0f));
            const core::LoadedEdit loaded = load(A);
            int reads = 0;
            files->after_rename = [&](const fs::path & name) {
                if (name != core::nameOfOld(editOf(A)) || reads >= times)
                    return;
                ++reads;
                EXPECT_TRUE(is_listed ? other.listPhotos(A.path.parent_path()).value()[0].is_edited : other.load(A).value().edit.has_value());
            };
            const auto saved = edits.save(A, edit(2.0f), loaded.fingerprint, loaded.content);
            files->after_rename = nullptr;
            EXPECT_EQ(saved.has_value(), times == 1);
            EXPECT_EQ(exposure(A), times == 1 ? 2.0f : 1.0f);
            EXPECT_EQ(files->files.size(), 3u);
        }
}

TEST_F(EditFiles, AListFindsFilesWithTheirOtherNameAndAsksNothingWithoutOne)
{
    const fs::path folder = A.path.parent_path(), jpeg = folder / "c.jpg";
    save(A, edit(1.0f));
    files->files[jpeg] = "jpeg";
    files->questions = 0;
    ASSERT_EQ(edits.listPhotos(folder).value().size(), 3u);
    EXPECT_EQ(files->questions, 0);
    const auto whole = files->files;
    for (const bool replaces : {true, false})
    {
        files->replaces = replaces;
        for (const fs::path & file : {editOf(A), jpeg})
            files->files[core::nameOfOld(file)] = files->files.extract(file).mapped();
        const auto listed = edits.listPhotos(folder).value();
        ASSERT_EQ(listed.size(), 3u);
        EXPECT_TRUE(listed[0].is_edited);
        EXPECT_EQ(listed[2].photo.path, jpeg);
        EXPECT_EQ(files->files, whole);
    }
}

TEST_F(EditFiles, ReadOnlyFolderUsesTheFallbackFolder)
{
    const model::PhotoId same_name{testPath("D:/other/a.CR2")};
    files->files[same_name.path] = "pixels";
    files->read_only_folders = {testPath("D:/photos"), testPath("D:/other")};
    save(A, edit(1.0f));
    save(same_name, edit(2.0f));
    EXPECT_FALSE(files->files.contains(editOf(A)));
    EXPECT_EQ(files->fileNames(FALLBACK)->size(), 2u);
    EXPECT_EQ(exposure(A), 1.0f);
    EXPECT_EQ(exposure(same_name), 2.0f);

    files->read_only_folders.clear();
    save(A, edit(3.0f));
    EXPECT_TRUE(files->files.contains(editOf(A)));
    EXPECT_EQ(files->fileNames(FALLBACK)->size(), 1u);
    EXPECT_EQ(exposure(A), 3.0f);
}

TEST_F(EditFiles, ReusedCardGivesEachPhotoItsOwnEdit)
{
    files->read_only_folders = {testPath("D:/photos")};
    const std::string first = files->files[A.path], second = "another photo";
    save(A, edit(1.0f));
    const auto only_first = files->files;

    files->files[A.path] = second;
    EXPECT_FALSE(load(A).edit);
    EXPECT_FALSE(load(A).problem);
    EXPECT_EQ(files->files.size(), only_first.size());
    save(A, edit(2.0f));
    save(A, edit(3.0f));
    EXPECT_EQ(exposure(A), 3.0f);
    EXPECT_EQ(files->fileNames(FALLBACK)->size(), 2u);
    for (const auto & [path, text] : only_first)
        if (path != fs::path(A.path))
            EXPECT_EQ(files->files[path], text);

    files->files[A.path] = first;
    EXPECT_EQ(exposure(A), 1.0f);
    save(A, edit(4.0f));
    EXPECT_EQ(exposure(A), 4.0f);
    files->files[A.path] = second;
    EXPECT_EQ(exposure(A), 3.0f);
}

TEST_F(EditFiles, SameStartWithAnotherSizeIsAnotherPhoto)
{
    files->read_only_folders = {testPath("D:/photos")};
    files->files[A.path] = std::string(70000, 'x');
    save(A, edit(1.0f));
    EXPECT_EQ(exposure(A), 1.0f);
    files->files[A.path] = std::string(70001, 'x');
    EXPECT_FALSE(load(A).edit);
}

TEST_F(EditFiles, WritingBesideThePhotoKeepsTheFallbackOfAnotherPhoto)
{
    files->read_only_folders = {testPath("D:/photos")};
    const std::string first = files->files[A.path];
    save(A, edit(1.0f));
    files->files[A.path] = "another photo";
    save(A, edit(2.0f));
    files->read_only_folders.clear();
    save(A, edit(3.0f));
    EXPECT_EQ(exposure(A), 3.0f);
    EXPECT_EQ(files->fileNames(FALLBACK)->size(), 1u);
    files->files.erase(editOf(A));
    files->files[A.path] = first;
    EXPECT_EQ(exposure(A), 1.0f);
}

TEST_F(EditFiles, PhotoWithAnUnknownFingerprintUsesTheEditOfItsPathAndLeavesItsOwner)
{
    files->read_only_folders = {testPath("D:/photos")};
    const std::string first = files->files[A.path];
    save(A, edit(1.0f));
    files->unreadable.insert(A.path);
    EXPECT_FALSE(load(A).fingerprint);
    EXPECT_EQ(exposure(A), 1.0f);
    save(A, edit(2.0f));
    EXPECT_EQ(exposure(A), 2.0f);

    files->unreadable.clear();
    EXPECT_EQ(exposure(A), 2.0f);
    files->files[A.path] = "another photo";
    EXPECT_FALSE(load(A).edit);

    files->files[A.path] = first;
    files->unreadable.insert(A.path);
    files->read_only_folders.clear();
    save(A, edit(3.0f));
    EXPECT_EQ(exposure(A), 3.0f);
    EXPECT_EQ(files->fileNames(FALLBACK)->size(), 1u);
}

TEST_F(EditFiles, FallbackSavedWithoutAFingerprintIsUsed)
{
    files->read_only_folders = {testPath("D:/photos")};
    files->unreadable.insert(A.path);
    save(A, edit(1.0f));
    files->unreadable.clear();
    EXPECT_EQ(exposure(A), 1.0f);
}

TEST_F(EditFiles, FallbackIsUsedUntilTheFileBesideThePhotoChanges)
{
    save(A, edit(1.0f));
    files->read_only_folders = {testPath("D:/photos")};
    save(A, edit(2.0f));
    EXPECT_EQ(exposure(A), 2.0f);
    save(A, edit(3.0f));
    EXPECT_EQ(exposure(A), 3.0f);

    files->read_only_folders.clear();
    std::string & beside = files->files[editOf(A)];
    beside.replace(beside.find("\"exposure\":1.0"), 14, "\"exposure\":4.0");
    EXPECT_EQ(exposure(A), 4.0f);
}

TEST_F(EditFiles, UnreadableEditInAReadOnlyFolderStaysAndTheFallbackIsUsed)
{
    files->files[editOf(A)] = "broken";
    files->read_only_folders = {testPath("D:/photos")};
    EXPECT_TRUE(load(A).problem);
    EXPECT_TRUE(edits.save(A, edit(2.0f), {}, {})->problem);
    EXPECT_EQ(files->files[editOf(A)], "broken");
    EXPECT_EQ(exposure(A), 2.0f);
    EXPECT_FALSE(load(A).problem);
}

TEST_F(EditFiles, FailureOtherThanAReadOnlyFolderDoesNotUseTheFallback)
{
    files->disk_full = true;
    EXPECT_EQ(edits.save(A, edit(), {}, {}).error().code, ErrorCode::IoFailure);
    EXPECT_TRUE(files->fileNames(FALLBACK)->empty());
}

TEST_F(EditFiles, EditIsFoundAgainAfterARename)
{
    save(A, edit(1.0f));
    ASSERT_TRUE(files->rename(A.path, C.path));
    EXPECT_EQ(exposure(C), 1.0f);
    EXPECT_FALSE(files->files.contains(editOf(A)));
    EXPECT_EQ(exposure(C), 1.0f);
    EXPECT_EQ(exposure(B), 0.0f);

    save(C, edit(2.0f));
    EXPECT_NE(files->files[editOf(C)].find("\"photo_name\": \"c.CR2\""), std::string::npos);
}

TEST_F(EditFiles, RenamedPhotoInAReadOnlyFolder)
{
    save(A, edit(1.0f));
    ASSERT_TRUE(files->rename(A.path, C.path));
    files->read_only_folders = {testPath("D:/photos")};
    const core::LoadedEdit loaded = load(C);
    ASSERT_TRUE(loaded.edit);
    EXPECT_FALSE(edits.save(C, edit(2.0f), loaded.fingerprint, loaded.content)->external_change);
    EXPECT_EQ(exposure(C), 2.0f);
    EXPECT_TRUE(files->files.contains(editOf(A)));
}

TEST_F(EditFiles, CopyOfAPhotoStartsWithoutEditsUnlessItsFileIsCopiedToo)
{
    save(A, edit(1.0f));
    files->files[C.path] = files->files[A.path];
    EXPECT_FALSE(load(C).edit);
    EXPECT_EQ(exposure(A), 1.0f);
    files->files[editOf(C)] = files->files[editOf(A)];
    EXPECT_EQ(exposure(C), 1.0f);
    save(C, edit(2.0f));
    EXPECT_EQ(exposure(A), 1.0f);
    EXPECT_EQ(exposure(C), 2.0f);
}

TEST_F(EditFiles, OnlyTheSameContentIsARename)
{
    save(A, edit(1.0f));
    files->files.erase(A.path);
    EXPECT_FALSE(load(B).edit);
    files->files[C.path] = "pixels c";
    EXPECT_FALSE(load(C).edit);
    EXPECT_TRUE(files->files.contains(editOf(A)));
}

TEST_F(EditFilesOnDisk, SavesLoadsAndLeavesNoOtherFile)
{
    const core::LoadedEdit before = edits.load(photo).value();
    EXPECT_FALSE(before.edit);
    ASSERT_TRUE(before.fingerprint);
    EXPECT_EQ(before.fingerprint->size, 100000u);
    EXPECT_EQ(names().size(), 1u);

    const auto first = edits.save(photo, edit(1.0f), before.fingerprint, before.content);
    ASSERT_TRUE(first) << first.error().message;
    ASSERT_TRUE(edits.save(photo, edit(2.0f), before.fingerprint, first->content));
    EXPECT_EQ(names(), (std::set<fs::path>{photo.path.filename(), editOf(photo).filename()}));
    const core::LoadedEdit after = edits.load(photo).value();
    EXPECT_EQ(after.edit->history[1].state->tone.exposure, 2.0f);
}

TEST_F(EditFilesOnDisk, FindsARenamedPhotoAndMovesACorruptFile)
{
    const auto fingerprint = edits.load(photo)->fingerprint;
    ASSERT_TRUE(edits.save(photo, edit(1.0f), fingerprint, {}));
    const model::PhotoId renamed{folder / "photos" / fs::path(u8"új név ő.CR2")};
    fs::rename(photo.path, renamed.path);
    EXPECT_EQ(edits.load(renamed)->edit->history[1].state->tone.exposure, 1.0f);
    EXPECT_EQ(names(), (std::set<fs::path>{renamed.path.filename(), editOf(renamed).filename()}));

    writeFile(editOf(renamed), "{ broken");
    EXPECT_TRUE(edits.load(renamed)->problem);
    EXPECT_EQ(names(), (std::set<fs::path>{renamed.path.filename(), (editOf(renamed) += ".corrupt").filename()}));
}

TEST_F(EditFilesOnDisk, FileSystemReportsTheReason)
{
    core::DiskFileSystem disk;
    const fs::path missing = folder / "missing" / "a.json";
    EXPECT_EQ(disk.read(missing, 10).error().code, ErrorCode::NotFound);
    EXPECT_EQ(disk.size(missing).error().code, ErrorCode::NotFound);
    EXPECT_EQ(disk.write(missing, "x").error().code, ErrorCode::NotFound);
    EXPECT_EQ(disk.remove(missing).error().code, ErrorCode::NotFound);
    EXPECT_FALSE(fs::exists(missing.parent_path()));
    EXPECT_EQ(disk.read(photo.path, 10)->size(), 10u);
    writeFile(folder / "other", "other");
    EXPECT_FALSE(disk.rename(folder / "other", photo.path));
    EXPECT_EQ(disk.read(photo.path, 200000)->size(), 100000u);
}

#ifdef _WIN32
TEST_F(EditFilesOnDisk, FolderWithoutWritePermissionUsesTheFallbackFolder)
{
    const std::wstring photos = L"\"" + (folder / "photos").native() + L"\"";
    ASSERT_EQ(_wsystem((L"icacls " + photos + L" /deny *S-1-1-0:(WD,AD) >nul").c_str()), 0);
    core::EditFiles with_fallback{std::make_shared<core::DiskFileSystem>(), folder / "new" / "edits"};
    const auto saved = with_fallback.save(photo, edit(1.0f), {}, {});
    const auto loaded = with_fallback.load(photo);
    const size_t count = names().size();
    ASSERT_EQ(_wsystem((L"icacls " + photos + L" /remove:d *S-1-1-0 >nul").c_str()), 0);
    ASSERT_TRUE(saved) << saved.error().message;
    EXPECT_EQ(count, 1u);
    EXPECT_EQ(loaded->edit->history[1].state->tone.exposure, 1.0f);
}
#endif

TEST_F(EditFilesOnDisk, NamesWithAStartAreFoundInAnyCase)
{
    core::DiskFileSystem disk;
    for (const char8_t * name : {u8"Őr.CR2", u8"őR.xmp", u8"Őr 2.jpg", u8"Ő.CR2", u8"xŐr.CR2"})
        writeFile(folder / "photos" / name, "x");
    fs::create_directory(folder / "photos" / "jpeg");
    writeFile(folder / "photos" / "jp.txt", "x");
    const auto found = disk.fileNames(folder / "photos", u8"Őr").value();
    EXPECT_EQ(std::set(found.begin(), found.end()), (std::set<fs::path>{u8"Őr.CR2", u8"őR.xmp", u8"Őr 2.jpg"}));
    EXPECT_EQ(disk.folderNames(folder / "photos", "JP").value(), std::vector<fs::path>{"jpeg"});
    EXPECT_TRUE(disk.fileNames(folder / "photos", "none").value().empty());
    EXPECT_FALSE(disk.fileNames(folder / "missing", "a"));
}

TEST(JpegPhotoNames, LeaveOutOnlyUnfinishedExports)
{
    EXPECT_FALSE(core::isJpegPhotoName(".IMG_1.jpg.0123456789abcdef.tmp.jpg"));
    for (const char * name : {"IMG_1.jpg", ".IMG_1.jpg", "IMG_1.jpg.0123456789abcdef.tmp.jpg", ".IMG_1.jpg.0123.tmp.jpg", ".IMG_1.tmp.jpg"})
        EXPECT_TRUE(core::isJpegPhotoName(name)) << name;
}
