#include "rawio/user_look_files.h"

#include <algorithm>
#include <array>
#include <system_error>
#include <utility>
#include "failure.h"
#include "look_choices.h"
#include "look_store.h"
#include "look_writer.h"
#include "profile_list.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace rawio
{
namespace
{
using LookPtr = std::shared_ptr<const LookFile>;

constexpr std::string_view CHOICES = "choices";
constexpr std::string_view IMPORTED = "From a file: ";

const LookFile * findLook(const std::vector<LookPtr> & looks, const color::ProfileId & id)
{
    const auto look = std::ranges::find(looks, id, [](const LookPtr & file) { return file->info.id; });
    return look == looks.end() ? nullptr : look->get();
}

/// Otherwise a later look of the program with the same name could change photos that use the one of the user.
void leaveOutProgramNames(ReadLooks & read)
{
    std::erase_if(read.looks, [&](const ReadLook & look) {
        if (hasRandomEnding(look.file->info.id.name))
            return false;
        read.problems.push_back(toUtf8(look.path.filename()) + ": a look from outside must be imported");
        return true;
    });
}

std::string shortened(const std::string & text, size_t max_characters)
{
    size_t characters = 0;
    const auto end = std::ranges::find_if(text, [&](unsigned char c) { return (c & 0xC0) != 0x80 && ++characters > max_characters; });
    return {text.begin(), end};
}

std::string importedLabel(std::string label, const std::string & mark)
{
    for (const std::string_view known : {std::string_view(mark), IMPORTED})
        if (label.starts_with(known))
            label.erase(0, known.size());
    return shortened(mark + label, MAX_LOOK_LABEL);
}

bool isChoicesFile(const std::string & name)
{
    return name == std::string(CHOICES) + ".json" || name.starts_with(std::string(CHOICES) + " damaged");
}

json withoutLabel(json content)
{
    content.erase("label");
    return content;
}

/// The name of a look from outside gets another ending at each import.
bool haveSameContent(json a, json b)
{
    a.erase("name");
    b.erase("name");
    return withoutLabel(std::move(a)) == withoutLabel(std::move(b));
}
}

struct UserLookFiles::Content
{
    std::vector<LookPtr> program;
    std::vector<LookPtr> own;
    std::vector<ReadLook> files; /// of the user, also those with the same look twice
    std::vector<std::string> problems;
    LookChoices choices;
    std::optional<Failure> bad_choices;
    std::shared_ptr<const color::ProfileStore> store;

    const LookFile & at(const color::ProfileId & id) const
    {
        if (const LookFile * look = findLook(own, id))
            return *look;
        if (const LookFile * look = findLook(program, id))
            return *look;
        throw Failure(model::ErrorCode::NotFound, "there is no look with this id");
    }
    const LookFile & ownAt(const color::ProfileId & id) const
    {
        const LookFile & look = at(id);
        if (!findLook(own, id))
            reject("this look belongs to PixelLight and stays as it is");
        return look;
    }
    std::string labelOf(const LookFile & look) const
    {
        const auto label = std::ranges::find(choices.labels, look.info.id, &LookLabel::id);
        return label == choices.labels.end() ? look.info.label : label->label;
    }
    /// With a number when another look of the user has this label.
    std::string freeLabel(const std::string & label) const
    {
        std::string result = label;
        for (int number = 2; std::ranges::any_of(own, [&](const LookPtr & look) { return labelOf(*look) == result; }); ++number)
        {
            const std::string ending = " " + std::to_string(number);
            result = shortened(label, MAX_LOOK_LABEL - ending.size()) + ending;
        }
        return result;
    }

    std::shared_ptr<const color::ProfileStore> makeStore() const
    {
        std::vector<StoredLook> looks;
        for (const LookPtr & file : program)
            looks.push_back({file, file->info});
        for (const LookPtr & file : own)
        {
            StoredLook & look = looks.emplace_back(file, file->info, true);
            look.info.label = labelOf(*file);
            for (const LookChoice & choice : choices.in_use)
                if (choice.id == file->info.id && choice.picture_style == file->info.picture_style)
                    look.chosen_for.insert(choice.camera);
        }
        return std::make_shared<LookStore>(std::move(looks));
    }

    model::SavedLook describe(const color::ProfileId & id) const
    {
        const LookFile & file = at(id);
        model::SavedLook look{.id = id, .label = labelOf(file), .cameras = file.cameras,
            .picture_style = file.info.picture_style, .is_provisional = file.info.provisional,
            .is_own = findLook(own, id) != nullptr};
        look.is_in_use = look.picture_style && std::ranges::any_of(file.cameras, [&](const std::string & camera) {
            const auto listed = store->list(camera);
            const auto * start = color::findStartProfile(listed, look.picture_style);
            return start && start->id == id;
        });
        if (const auto scenes = file.content.find("scenes"); scenes != file.content.end() && scenes->is_number_unsigned())
            look.scenes = scenes->get<int32_t>();
        if (const auto error = file.content.find("unseen_scene_dE76"); error != file.content.end() && error->is_number())
            look.error = error->get<float>();
        return look;
    }
};

UserLookFiles::UserLookFiles(const fs::path & program_folder, fs::path user_folder, model::OpenFile open,
    model::SaveFile save, Recycle recycle) :
    m_folder(std::move(user_folder)), m_open(std::move(open)), m_save(std::move(save)), m_recycle(std::move(recycle))
{
    ReadLooks read = readLooks(m_open, {&program_folder, 1});
    auto program = std::make_unique<Content>();
    program->program = uniqueLooks(read);
    program->problems = std::move(read.problems);
    m_program = std::move(program);
    m_store = this->read().store;
}

UserLookFiles::~UserLookFiles() = default;

const std::vector<std::string> & UserLookFiles::programProblems() const
{
    return m_program->problems;
}

UserLookFiles::Content UserLookFiles::read() const
{
    std::vector<fs::path> paths;
    const auto listed = guarded(m_folder, [&] {
        if (fs::exists(m_folder))
            for (const fs::directory_entry & entry : fs::directory_iterator(m_folder))
                if (entry.path().extension() == ".json" && !isChoicesFile(toUtf8(entry.path().filename())))
                    paths.push_back(entry.path());
    });
    std::ranges::sort(paths);

    Content content;
    ReadLooks read = readLooks(m_open, paths);
    leaveOutProgramNames(read);
    content.program = m_program->program;
    content.own = uniqueLooks(read);
    content.files = std::move(read.looks);
    content.problems = std::move(read.problems);
    if (!listed)
        content.problems.push_back(listed.error().message);
    try
    {
        content.choices = readChoices(m_open, choicesFile());
    }
    catch (const Failure & failure)
    {
        content.bad_choices = failure;
        content.problems.push_back(toUtf8(choicesFile().filename()) + ": " + failure.what());
    }
    content.store = content.makeStore();
    return content;
}

fs::path UserLookFiles::choicesFile() const
{
    return m_folder / (std::string(CHOICES) + ".json");
}

/// A damaged file is kept under another name.
void UserLookFiles::saveChoices(const Content & content) const
{
    createFolder();
    if (content.bad_choices && content.bad_choices->code() != model::ErrorCode::InvalidValue)
        throw *content.bad_choices;
    if (content.bad_choices)
    {
        std::error_code error;
        fs::rename(choicesFile(), m_folder / (withRandomEnding(std::string(CHOICES) + " damaged") + ".json"), error);
        if (error)
            throw Failure(model::ErrorCode::IoFailure, "the damaged list of the looks in use cannot be renamed");
    }
    writeChoices(m_save, choicesFile(), content.choices);
}

void UserLookFiles::createFolder() const
{
    std::error_code error;
    fs::create_directories(m_folder, error);
    if (error)
        throw Failure(model::ErrorCode::IoFailure, "the folder for looks cannot be created");
}

/// Afterwards store() has what the function did, also when it has failed in the middle.
template <typename Function>
auto UserLookFiles::locked(Function function) -> model::Result<decltype(function())>
{
    const std::lock_guard lock(m_mutex);
    auto result = guarded({}, function);
    static_cast<void>(guarded({}, [&] {
        const auto store = read().store;
        const std::lock_guard store_lock(m_store_mutex);
        m_store = store;
    }));
    return result;
}

model::Result<model::SavedLooks> UserLookFiles::list()
{
    return locked([&] {
        const Content content = read();
        model::SavedLooks result{.problems = content.problems};
        for (const auto * looks : {&content.program, &content.own})
            for (const LookPtr & look : *looks)
                result.looks.push_back(content.describe(look->info.id));
        return result;
    });
}

model::Result<model::SavedLook> UserLookFiles::add(const model::NewLook & look)
{
    return locked([&] {
        createFolder();
        json content = lookContent(look);
        content["label"] = read().freeLabel(content["label"]);
        const LookFile file = parseLook(std::move(content));
        writeNewLook(m_save, m_folder, file);
        return read().describe(file.info.id);
    });
}

model::Result<void> UserLookFiles::use(const color::ProfileId & id, bool is_used)
{
    return locked([&] {
        Content content = read();
        const LookFile & look = content.at(id);
        const bool is_own = findLook(content.own, id) != nullptr;
        if (!look.info.picture_style)
            reject("the picture style of this look is not known, so photos cannot start with it");
        if (!is_used && !is_own)
            reject("a look of PixelLight goes out of use when another one for the same style is used");
        std::erase_if(content.choices.in_use, [&](const LookChoice & choice) {
            return choice.id == id || (is_used && choice.picture_style == look.info.picture_style &&
                std::ranges::contains(look.cameras, choice.camera));
        });
        if (is_used && is_own)
            for (const std::string & camera : look.cameras)
                content.choices.in_use.push_back({camera, *look.info.picture_style, id});
        saveChoices(content);
    });
}

model::Result<void> UserLookFiles::rename(const color::ProfileId & id, const std::string & label)
{
    return locked([&] {
        checkText(label, "label", MAX_LOOK_LABEL);
        Content content = read();
        content.ownAt(id);
        std::erase_if(content.choices.labels, [&](const LookLabel & known) { return known.id == id; });
        content.choices.labels.push_back({id, label});
        saveChoices(content);
    });
}

model::Result<void> UserLookFiles::remove(const color::ProfileId & id)
{
    return locked([&] {
        const Content content = read();
        const LookFile & listed = content.ownAt(id);
        for (const auto & [look, path] : content.files)
            if (look->info.id == id && look->content == listed.content)
                if (const auto recycled = m_recycle(path); !recycled)
                    throw Failure(recycled.error().code, recycled.error().message);
    });
}

model::Result<model::SavedLook> UserLookFiles::importFile(const fs::path & path, const std::string & mark)
{
    return locked([&] {
        const auto given = guarded(path, [&] { return parseLook(readSmallJson(m_open, path)); });
        if (!given)
            throw Failure(given.error().code, given.error().message);
        json shared = sharedContent(given->content);
        const std::string name = shared["name"];
        Content content = read();
        if (!hasRandomEnding(name) && std::ranges::any_of(content.own, [&](const LookPtr & known) {
                return haveSameContent(sharedContent(known->content), shared);
            }))
            throw Failure(model::ErrorCode::AlreadyExists, "this look is there already");
        if (!hasRandomEnding(name))
            shared["name"] = withRandomEnding(name);
        shared["label"] = content.freeLabel(importedLabel(shared.contains("label") ? shared["label"].get<std::string>() : name,
            mark.empty() ? std::string(IMPORTED) : mark));
        const LookFile file = parseLook(std::move(shared));

        if (const LookFile * known = findLook(content.own, file.info.id))
            throw Failure(model::ErrorCode::AlreadyExists, withoutLabel(sharedContent(known->content)) ==
                withoutLabel(file.content) ? "this look is there already" : "there is another look with the same id");
        if (content.choices.forget(file.info.id))
            saveChoices(content);
        createFolder();
        writeNewLook(m_save, m_folder, file);
        return read().describe(file.info.id);
    });
}

model::Result<fs::path> UserLookFiles::exportFile(const color::ProfileId & id, const fs::path & folder)
{
    return locked([&] {
        const Content content = read();
        const LookFile & look = content.ownAt(id);
        json shared = sharedContent(look.content);
        shared["label"] = content.labelOf(look);
        return writeNewLook(m_save, folder, parseLook(std::move(shared)));
    });
}

std::optional<color::CameraLookData> UserLookFiles::find(const color::ProfileId & id)
{
    const std::lock_guard lock(m_mutex);
    const auto look = guarded({}, [&] { return read().at(id).look; });
    return look ? std::optional(*look) : std::nullopt;
}

std::shared_ptr<const color::ProfileStore> UserLookFiles::store()
{
    const std::lock_guard lock(m_store_mutex);
    return m_store;
}
}
