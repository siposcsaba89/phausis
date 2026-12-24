#include <algorithm>
#include <cstddef>
#include <deque>
#include <format>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include "core/photo_names.h"
#include "file_names.h"
#include "rename_steps.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
const fs::path NAME_IN_BETWEEN = "~renaming"; /// no digits, so that the number of the photo is still found
const size_t MOST_OTHER_NAMES = 99;

struct Item
{
    model::PhotoId photo;
    model::PhotoId new_photo;
    std::optional<model::Result<JobResult>> result = {}; /// known from the start
    std::optional<FileStamp> expected = {};
};

struct Move
{
    size_t item = 0;
    bool is_parking = false; /// the photo gets a name in between, because others need its name first
    size_t last_together = 0; /// the last move that must follow once this one was made
};

using Key = std::pair<fs::path, fs::path::string_type>;

/// Two photos with the same name and another extension have the same key.
Key keyOf(const model::PhotoId & photo)
{
    return {photo.path.parent_path(), nameKey(photo.path.stem())};
}

model::PhotoId betweenNames(const model::PhotoId & photo)
{
    return {photo.path.parent_path() / ((photo.path.stem() += NAME_IN_BETWEEN) += photo.path.extension())};
}

/// An order in which every name is free when it is needed.
class MoveOrder
{
public:
    explicit MoveOrder(const std::vector<Item> & items) : m_items(items), m_photos(items.size())
    {
        for (size_t i = 0; i < items.size(); ++i)
            if (!items[i].result)
                m_holders[keyOf(items[i].photo)].push_back(i);
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (items[i].result)
                continue;
            const Key target = keyOf(items[i].new_photo);
            m_waiting[target].push_back(i);
            if (const auto holders = m_holders.find(target); holders != m_holders.end())
                m_photos[i].blockers = holders->second.size() - std::ranges::count(holders->second, i);
            if (m_photos[i].blockers == 0)
                m_ready.push_back(i);
        }
    }

    std::vector<Move> find()
    {
        for (size_t i = 0; i < m_items.size(); ++i)
            while (!m_items[i].result && !m_photos[i].is_done)
            {
                finishReady();
                if (!m_photos[i].is_done)
                    park(findInCircle(i));
            }
        return std::move(m_moves);
    }
private:
    struct Photo
    {
        size_t blockers = 0; /// photos that still have the name it needs
        bool is_done = false;
        std::optional<size_t> parked_by = {}; /// the move
    };

    void finishReady()
    {
        while (!m_ready.empty())
        {
            const size_t i = m_ready.front();
            m_ready.pop_front();
            m_photos[i].is_done = true;
            if (const auto parked = m_photos[i].parked_by)
                m_moves[*parked].last_together = m_moves.size();
            m_moves.push_back({i});
            if (!m_photos[i].parked_by)
                leave(i);
        }
    }
    void leave(size_t left)
    {
        for (const size_t i : m_waiting[keyOf(m_items[left].photo)])
            if (i != left && --m_photos[i].blockers == 0)
                m_ready.push_back(i);
    }
    size_t findInCircle(size_t i) const
    {
        std::set<size_t> seen;
        while (seen.insert(i).second)
            i = *std::ranges::find_if(m_holders.at(keyOf(m_items[i].new_photo)), [&](size_t holder) {
                return holder != i && !m_photos[holder].is_done && !m_photos[holder].parked_by;
            });
        return i;
    }
    void park(size_t i)
    {
        m_photos[i].parked_by = m_moves.size();
        m_moves.push_back({i, true});
        leave(i);
    }

    const std::vector<Item> & m_items;
    std::vector<Photo> m_photos;
    std::map<Key, std::vector<size_t>> m_holders;
    std::map<Key, std::vector<size_t>> m_waiting;
    std::deque<size_t> m_ready;
    std::vector<Move> m_moves;
};

/// Renames the photos of a job one after the other.
class Renaming : public std::enable_shared_from_this<Renaming>
{
public:
    Renaming(Workspace & workspace, std::vector<Item> items, GroupId group, bool is_new_group) :
        m_workspace(workspace), m_items(std::move(items)), m_group(group), m_is_new_group(is_new_group),
        m_parked(m_items.size()), m_must_end(m_items.size()), m_moves(MoveOrder(m_items).find())
    {
    }

    uint64_t start(JobKind kind)
    {
        std::vector<model::PhotoId> photos;
        for (const Item & item : m_items)
            photos.push_back(item.photo);
        const size_t count = photos.size();
        return m_workspace.jobs().start(kind, std::move(photos), [self = shared_from_this()](const JobStep & step) {
            self->m_steps.push_back(step);
            if (self->m_steps.size() == self->m_items.size())
                self->m_workspace.post([self] { self->begin(); });
        }, {count, m_group});
    }
private:
    void begin()
    {
        for (size_t i = 0; i < m_items.size(); ++i)
            if (m_items[i].result)
                m_steps[i].finish(*m_items[i].result);
        next();
    }

    void next()
    {
        while (m_next < m_moves.size())
        {
            const size_t number = m_next++;
            const Move & move = m_moves[number];
            if (m_items[move.item].result || !startWriting(number))
                continue;
            const Item & item = m_items[move.item];
            if (move.is_parking)
                return rename({item.photo, betweenNames(item.photo), {}, item.expected},
                    [this, i = move.item](model::Result<RenamedFiles> renamed) {
                        if (renamed)
                            m_parked[i] = betweenNames(m_items[i].photo);
                        else
                            finish(i, std::unexpected(renamed.error()));
                        next();
                    });
            if (m_parked[move.item])
                return leaveParking(move.item, 0);
            const bool same_name = keyOf(item.photo) == keyOf(item.new_photo);
            return rename({item.photo, item.new_photo, same_name ? std::optional(betweenNames(item.photo)) : std::nullopt,
                item.expected}, [this, i = move.item](model::Result<RenamedFiles> renamed) {
                    finish(i, std::move(renamed));
                    next();
                });
        }
    }

    /// A cancel does not stop photos that change names with each other.
    bool startWriting(size_t number)
    {
        const Move & move = m_moves[number];
        if (!m_must_end[move.item] && !m_steps[move.item].startWriting())
            return false;
        if (move.is_parking)
            for (size_t i = number; i <= move.last_together; ++i)
                m_must_end[m_moves[i].item] = m_must_end[m_moves[i].item] || m_steps[m_moves[i].item].startWriting();
        return true;
    }

    /// The wanted name first, then the old one, then one that is like the wanted one.
    void leaveParking(size_t i, size_t attempt)
    {
        const Item & item = m_items[i];
        model::PhotoId name = attempt == 1 ? item.photo : item.new_photo;
        if (attempt > 1)
            name.path.replace_filename((name.path.stem() += std::format(" ({})", attempt)) += name.path.extension());
        rename({*m_parked[i], name}, [this, i, attempt](model::Result<RenamedFiles> renamed) {
            if (renamed && attempt == 1)
                finish(i, std::unexpected(m_problem));
            else if (renamed)
            {
                renamed->files.has_other_name = attempt > 1;
                finish(i, std::move(renamed));
            }
            else if (renamed.error().code == model::ErrorCode::Cancelled || attempt == MOST_OTHER_NAMES)
                finish(i, std::unexpected(model::Error{renamed.error().code, std::format("{}. The photo is now {}",
                    renamed.error().message, toUtf8(m_parked[i]->path))}));
            else
            {
                if (attempt == 0)
                    m_problem = renamed.error();
                return leaveParking(i, attempt + 1);
            }
            next();
        });
    }

    void rename(RenameStep step, std::function<void(model::Result<RenamedFiles>)> done)
    {
        step.lost_edits = m_lost_edits;
        renameFiles(m_workspace, step, [self = shared_from_this(), done = std::move(done)](model::Result<RenamedFiles> renamed) {
            done(std::move(renamed));
        });
    }

    void finish(size_t i, model::Result<RenamedFiles> renamed)
    {
        Item & item = m_items[i];
        if (renamed && m_is_new_group)
        {
            const model::PhotoId now{renamed->files.photo};
            m_workspace.services().gallery->add(m_group, {now, {}, NameChange{item.photo, now, renamed->stamp}});
        }
        if (!renamed && renamed.error().code == model::ErrorCode::StaleRevision)
            item.result = JobResult();
        else
            item.result = std::move(renamed).transform([](RenamedFiles && files) {
                return JobResult{files.files.photo, true, {}, std::move(files.files)};
            });
        m_steps[i].finish(*item.result);
    }

    Workspace & m_workspace;
    std::vector<Item> m_items;
    GroupId m_group;
    bool m_is_new_group;
    std::vector<std::optional<model::PhotoId>> m_parked; /// where the photo is in between
    std::vector<bool> m_must_end; /// also after a cancel
    std::vector<Move> m_moves;
    std::vector<JobStep> m_steps;
    size_t m_next = 0;
    std::shared_ptr<LostEdits> m_lost_edits = std::make_shared<LostEdits>();
    model::Error m_problem{model::ErrorCode::IoFailure, {}};
};

model::ErrorCode codeOf(NameProblem problem)
{
    switch (problem)
    {
    case NameProblem::NotFound: return model::ErrorCode::NotFound;
    case NameProblem::Unreadable: return model::ErrorCode::Corrupt;
    default: return model::ErrorCode::InvalidValue;
    }
}
}

model::Result<uint64_t> startRenaming(Workspace & workspace, const std::vector<PlannedName> & plan)
{
    if (!workspace.services().disk)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "this program cannot rename files"});
    std::vector<Item> items;
    for (const PlannedName & name : plan)
    {
        Item & item = items.emplace_back(name.photo, name.new_photo);
        if (name.problem != NameProblem::None)
            item.result = std::unexpected(model::Error{codeOf(name.problem), describe(name.problem)});
        else if (!name.isChange())
            item.result = JobResult{name.photo.path, false, {}, {name.photo.path}};
    }
    const GroupId group = randomGroupId();
    workspace.services().gallery->begin(group);
    return std::make_shared<Renaming>(workspace, std::move(items), group, true)->start(JobKind::Rename);
}

uint64_t startRenamingStep(Workspace & workspace, GroupId group, bool back)
{
    std::vector<Item> items;
    for (const ChangedPhoto & changed : *workspace.services().gallery->find(group))
    {
        const auto & [before, after, file] = *changed.name;
        Item & item = items.emplace_back(changed.photo, back ? before : after);
        item.expected = file;
        if (changed.photo != (back ? after : before))
            item.result = JobResult();
    }
    return std::make_shared<Renaming>(workspace, std::move(items), group, false)->start(
        back ? JobKind::UndoGroup : JobKind::RedoGroup);
}
}
