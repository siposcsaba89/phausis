#include "core/workspace.h"

#include <algorithm>
#include <format>
#include <ranges>
#include "exceptions.h"
#include "main_queue.h"

namespace core
{
namespace
{
model::Error closing()
{
    return {model::ErrorCode::Cancelled, "the program is closing"};
}

uint64_t millisecondsSinceEpoch()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}
}

Document & Command::document(size_t index) const
{
    return *m_workspace->m_photos.at(m_photos.at(index)).document;
}

void Command::finish(model::Result<CommandResult> result)
{
    const auto command = m_workspace->m_commands.find(m_number);
    if (command != m_workspace->m_commands.end())
        m_workspace->complete(std::shared_ptr(command->second), std::move(result));
}

std::function<void(std::any)> Command::resumeWith(std::function<void(Command &, std::any)> next)
{
    m_next = std::move(next);
    return [queue = m_workspace->m_queue, workspace = m_workspace, number = m_number](std::any value) {
        queue->post([workspace, number, value = std::move(value)] { workspace->resume(number, value); });
    };
}

Workspace::Workspace(Services services, WorkspaceSettings settings) :
    m_services(std::move(services)),
    m_settings(settings),
    m_queue(std::make_shared<MainQueue>(m_services.wake)),
    m_jobs([this](uint64_t job) {
        m_events.push_back({EventType::JobChanged, {}, {}, job});
        m_queue->wake();
    }),
    m_next_revision(millisecondsSinceEpoch()) // numbers from an earlier run of the program must be too low
{
}

Workspace::~Workspace()
{
    m_queue->close();
    m_closing = true;
    m_jobs.close();
    while (!m_commands.empty())
        complete(std::shared_ptr(m_commands.begin()->second), std::unexpected(closing()));
    m_ready.clear();
}

void Workspace::submit(std::vector<model::PhotoId> photos, std::function<void(Command &)> action, CommandDone done)
{
    auto command = std::make_shared<Command>();
    command->m_photos = std::move(photos);
    command->m_action = std::move(action);
    command->m_done = std::move(done);
    submit(std::move(command));
}

void Workspace::submit(std::shared_ptr<Command> command)
{
    if (m_closing && !command->m_runs_while_closing)
    {
        command->m_photos.clear();
        command->m_action = [](Command & command) { command.finish(std::unexpected(closing())); };
    }
    command->m_workspace = this;
    command->m_number = m_next_number++;
    m_commands.emplace(command->m_number, command);
    for (const model::PhotoId & id : command->m_photos)
    {
        Photo & photo = m_photos[id];
        photo.queue.push_back(command);
        if (!photo.document && photo.load_number == 0 &&
            std::ranges::all_of(photo.queue, [](const auto & waiting) { return waiting->m_needs_document; }))
            startLoad(id, photo);
    }
    m_ready.push_back(std::move(command));
    m_queue->wake();
}

void Workspace::submitMove(model::PhotoId photo, std::optional<model::PhotoId> new_photo,
    std::function<model::Result<MovedFiles>()> work, std::function<void(model::Result<MovedFiles>)> done,
    bool runs_while_closing)
{
    const auto move = std::make_shared<Move>(std::move(new_photo), std::move(work));
    auto command = std::make_shared<Command>();
    command->m_photos = {std::move(photo)};
    command->m_needs_document = false;
    command->m_runs_while_closing = runs_while_closing;
    command->m_action = [this, move](Command & command) { startMove(command, move); };
    command->m_done = [move, done = std::move(done)](const model::Result<CommandResult> & result) {
        if (done)
            done(result.transform([&](const CommandResult &) { return std::move(move->result); }));
    };
    submit(std::move(command));
}

void Workspace::post(std::function<void()> function)
{
    m_queue->post(std::move(function));
}

std::function<void(std::function<void()>)> Workspace::poster() const
{
    return [queue = m_queue](std::function<void()> function) { queue->post(std::move(function)); };
}

void Workspace::runPending()
{
    if (m_running)
        return;
    struct Running
    {
        explicit Running(bool & value) : value(value) { value = true; }
        ~Running() { value = false; }
        bool & value;
    } running(m_running);

    for (;;)
    {
        deliverEvents();
        if (m_closing)
            cancelStuckCommands();
        if (const auto function = m_queue->take())
            function();
        else if (!m_ready.empty())
        {
            const auto command = std::move(m_ready.front());
            m_ready.pop_front();
            tryRun(command);
        }
        else if (m_events.empty())
            break;
    }
    startDueSaves();
    releaseDocuments();
}

std::optional<Time> Workspace::nextDeadline() const
{
    std::optional<Time> result;
    for (const Photo & photo : m_photos | std::views::values)
        if (photo.save_at && !photo.saving && !photo.is_moving && (!result || *photo.save_at < *result))
            result = photo.save_at;
    return result;
}

std::shared_ptr<const model::EditState> KeptStates::of(const model::PhotoId & photo) const
{
    const auto state = m_states.find(photo);
    return state == m_states.end() ? nullptr : state->second;
}

void KeptStates::keep(const model::PhotoId & photo, const Document & document)
{
    if (m_wanted.erase(photo) > 0)
        m_states[photo] = document.state();
}

std::shared_ptr<const KeptStates> Workspace::keepStates(const std::vector<model::PhotoId> & photos)
{
    const auto states = std::make_shared<KeptStates>();
    m_kept_states.push_back(states);
    for (const model::PhotoId & id : photos)
    {
        const auto photo = m_photos.find(id);
        if (photo != m_photos.end() && !photo->second.queue.empty())
        {
            submit({id}, [id, states](Command & command) {
                states->m_wanted.insert(id);
                states->keep(id, command.document());
                command.finish(CommandResult{false, command.document().revision()});
            }, [](const model::Result<CommandResult> &) {});
            continue;
        }
        states->m_wanted.insert(id);
        if (photo != m_photos.end() && photo->second.document)
            states->keep(id, *photo->second.document);
    }
    return states;
}

const Document * Workspace::find(const model::PhotoId & id)
{
    const auto it = m_photos.find(id);
    if (it == m_photos.end())
        return nullptr;
    it->second.last_used = m_next_number++;
    return it->second.document.get();
}

model::Result<EditSession> Workspace::begin(const model::PhotoId & id, Action action, Actor actor, GroupId group)
{
    if (m_closing)
        return std::unexpected(closing());
    if (!find(id))
        return std::unexpected(model::Error{model::ErrorCode::NotFound,
            std::format("{} is not loaded", toUtf8(id.path))});
    if (m_photos.at(id).is_moving)
        return std::unexpected(model::Error{model::ErrorCode::Busy, std::format("{} is being moved", toUtf8(id.path))});
    Document & document = *m_photos.at(id).document;
    if (const auto editable = document.checkEditable(); !editable)
        return std::unexpected(model::Error{editable.error().code,
            std::format("{}: {}", toUtf8(id.path), editable.error().message)});
    return document.begin(action, actor, group);
}

void Workspace::noteForeignMark(const ListedPhoto & listed)
{
    const auto known = listed.has_foreign_mark ? m_photos.find(listed.photo) : m_photos.end();
    if (known == m_photos.end())
        return;
    Photo & photo = known->second;
    if (!photo.document || photo.document->isReadOnly() || photo.saving || hasOwnMark(photo))
        return;
    photo.saved_mark = listed.mark;
    static_cast<void>(photo.document->setMark(listed.mark));
}

void Workspace::setProfileStore(std::shared_ptr<const color::ProfileStore> store)
{
    m_services.profiles = std::move(store);
    for (auto & [id, photo] : m_photos)
    {
        if (!photo.document)
            continue;
        const auto before = photo.document->profiles().list();
        photo.document->setProfileStore(m_services.profiles);
        if (photo.document->profiles().list() != before)
            report(EventType::ProfilesChanged, id);
        checkProfile(id, photo);
    }
}

model::Renderer & Workspace::renderer() const
{
    return *m_services.renderer;
}

const Services & Workspace::services() const
{
    return m_services;
}

Jobs & Workspace::jobs()
{
    return m_jobs;
}

int Workspace::subscribe(std::function<void(const Event &)> listener)
{
    const int subscription = m_listeners.empty() ? 1 : m_listeners.rbegin()->first + 1;
    m_listeners.emplace(subscription, std::move(listener));
    return subscription;
}

void Workspace::unsubscribe(int subscription)
{
    m_listeners.erase(subscription);
}

std::vector<model::PhotoId> Workspace::unsavedPhotos() const
{
    std::vector<model::PhotoId> result;
    for (const auto & [id, photo] : m_photos)
        if (isUnsaved(photo))
            result.push_back(id);
    return result;
}

void Workspace::saveNow()
{
    if (m_running)
        return;
    const auto photos = m_photos | std::views::values;
    runPending();
    for (Photo & photo : photos)
        if (isUnsaved(photo))
            photo.save_at = m_services.now();
    runPending();
    while (std::ranges::any_of(photos, &Photo::saving))
    {
        m_queue->waitUntilNotEmpty();
        runPending();
    }
}

void Workspace::close()
{
    m_closing = true;
    m_jobs.close();
    for (Photo & photo : m_photos | std::views::values)
        photo.save_at = isUnsaved(photo) ? std::optional(m_services.now()) : std::nullopt;
    m_queue->wake();
}

bool Workspace::isClosed() const
{
    return m_closing && m_commands.empty() && m_events.empty() && m_queue->isEmpty() && m_jobs.isIdle() &&
        std::ranges::none_of(m_photos | std::views::values,
            [](const Photo & photo) { return photo.saving || photo.save_at; });
}

void Workspace::waitUntilClosed()
{
    close();
    runPending();
    while (!isClosed())
    {
        m_queue->waitUntilNotEmpty();
        runPending();
    }
}

void Workspace::advance(const model::PhotoId & id)
{
    const auto it = m_photos.find(id);
    if (it == m_photos.end())
        return;
    Photo & photo = it->second;
    const bool is_loading = !photo.document && photo.load_number != 0;
    if (photo.queue.empty())
    {
        if (!photo.document && !is_loading)
            m_photos.erase(it);
    }
    else if (photo.document || !photo.queue.front()->m_needs_document)
        m_ready.push_back(photo.queue.front());
    else if (!is_loading && !m_closing)
        startLoad(id, photo);
}

void Workspace::startLoad(const model::PhotoId & id, Photo & photo)
{
    photo.load_number = m_next_number++;
    m_services.workers->run(WorkKind::Load, [this, id, queue = m_queue, source = m_services.source,
        files = m_services.files, number = photo.load_number] {
        auto result = withoutExceptions([&]() -> model::Result<LoadedPhoto> {
            auto info = source->readInfo(id);
            if (!info)
                return std::unexpected(info.error());
            auto edit = files->load(id);
            if (!edit)
                return std::unexpected(edit.error());
            return LoadedPhoto{std::move(*info), std::move(*edit)};
        });
        queue->post([this, id, number, result = std::move(result)]() mutable {
            loaded(id, number, std::move(result));
        });
    });
}

void Workspace::loaded(const model::PhotoId & id, uint64_t load_number, model::Result<LoadedPhoto> result)
{
    const auto it = m_photos.find(id);
    if (it == m_photos.end() || it->second.load_number != load_number)
        return;
    if (!result)
        return failLoad(id, result.error());

    Photo & photo = it->second;
    LoadedEdit & edit = result->edit;
    std::optional<History> history;
    photo.saved_mark = edit.foreign_mark;
    if (edit.edit)
    {
        if (!edit.edit->history.empty())
            history.emplace(std::move(edit.edit->history), edit.edit->position);
        photo.saved_mark = edit.edit->mark;
        photo.unknown_fields = std::move(edit.edit->unknown_fields);
    }
    auto document = Document::create(id, std::move(result->info), m_services.profiles, std::move(history),
        m_next_revision, photo.saved_mark);
    if (!document)
        return failLoad(id, document.error());

    photo.document = std::move(*document);
    photo.document->setReadOnly(edit.read_only);
    photo.document->setListener([this, id, &photo](DocumentChange change) { changed(id, photo, change); });
    photo.saved_revision = photo.document->revision();
    photo.saved_content = edit.content;
    photo.fingerprint = std::move(edit.fingerprint);
    std::erase_if(m_kept_states, [&](const std::weak_ptr<KeptStates> & kept) {
        const std::shared_ptr<KeptStates> states = kept.lock();
        if (states)
            states->keep(id, *photo.document);
        return !states;
    });
    if (edit.problem)
        report(edit.read_only ? EventType::EditReadOnly : EventType::EditUnreadable, id, edit.problem->message);
    checkProfile(id, photo);
    advance(id);
}

void Workspace::failLoad(const model::PhotoId & id, const model::Error & error)
{
    Photo & photo = m_photos.at(id);
    photo.load_number = 0;
    std::vector<std::shared_ptr<Command>> waiting;
    std::ranges::copy_if(photo.queue, std::back_inserter(waiting), &Command::m_needs_document);
    std::erase_if(photo.queue, [](const auto & command) { return command->m_needs_document; });
    advance(id);
    for (const auto & command : waiting)
        complete(command, std::unexpected(model::Error{error.code,
            std::format("{}: {}", toUtf8(id.path), error.message)}));
}

void Workspace::tryRun(const std::shared_ptr<Command> & command)
{
    if (command->m_running || !m_commands.contains(command->m_number))
        return;
    for (const model::PhotoId & id : command->m_photos)
    {
        const Photo & photo = m_photos.at(id);
        const bool can_run = photo.document || (!command->m_needs_document && photo.load_number == 0);
        if (!can_run || photo.queue.front() != command)
            return;
    }
    command->m_running = true;
    command->m_action(*command);
}

void Workspace::resume(uint64_t number, std::any value)
{
    const auto it = m_commands.find(number);
    if (it == m_commands.end() || !it->second->m_next)
        return;
    const std::shared_ptr<Command> command = it->second;
    const auto next = std::exchange(command->m_next, nullptr);
    next(*command, std::move(value));
}

void Workspace::complete(const std::shared_ptr<Command> & command, model::Result<CommandResult> result)
{
    if (m_commands.erase(command->m_number) == 0)
        return;
    for (const model::PhotoId & id : command->m_photos)
    {
        const auto it = m_photos.find(id);
        if (it == m_photos.end())
            continue;
        Photo & photo = it->second;
        photo.last_used = m_next_number++;
        if (command->m_running)
        {
            photo.is_moving = false;
            photo.after_save = nullptr;
        }
        std::erase(photo.queue, command);
        advance(id);
    }
    if (const auto done = std::exchange(command->m_done, nullptr))
        done(std::move(result));
}

void Workspace::cancelStuckCommands()
{
    std::vector<std::shared_ptr<Command>> stuck;
    for (const auto & command : m_commands | std::views::values)
        if (!command->m_moves_files && !command->m_runs_while_closing && (command->m_running || std::ranges::any_of(command->m_photos,
            [this](const model::PhotoId & id) { return !m_photos.at(id).document; })))
            stuck.push_back(command);
    for (const auto & command : stuck)
        complete(command, std::unexpected(closing()));
    std::erase_if(m_photos, [](const auto & item) {
        return !item.second.document && !item.second.is_moving && item.second.queue.empty();
    });
}

void Workspace::startMove(Command & command, const std::shared_ptr<Move> & move)
{
    const model::PhotoId & id = command.m_photos.front();
    Photo & photo = m_photos.at(id);
    if (photo.document && photo.document->openSessions() > 0)
        return command.finish(std::unexpected(model::Error{model::ErrorCode::Busy,
            std::format("{} is being edited, finish that first", toUtf8(id.path))}));
    photo.is_moving = true;
    photo.after_save = command.continueWith<model::Result<void>>(
        [this, move](Command & command, const model::Result<void> & saved) {
            if (saved)
                return moveFiles(command, move);
            command.finish(std::unexpected(model::Error{saved.error().code,
                std::format("the edits could not be saved, so the photo stays where it is: {}", saved.error().message)}));
        });
    if (!photo.saving)
        continueAfterSave(id, photo, {});
}

void Workspace::moveFiles(Command & command, const std::shared_ptr<Move> & move)
{
    if (const auto known = move->new_photo ? m_photos.find(*move->new_photo) : m_photos.end(); known != m_photos.end())
    {
        if (isInUse(known->second))
            return command.finish(std::unexpected(model::Error{model::ErrorCode::Busy,
                std::format("{} is in use", toUtf8(known->first.path))}));
        release(known);
    }
    command.m_moves_files = true;
    m_services.workers->run(WorkKind::Save, [work = move->work, resume = command.continueWith<model::Result<MovedFiles>>(
        [this, move](Command & command, model::Result<MovedFiles> result) {
            filesMoved(command, *move, std::move(result));
        }), catalogue = m_services.catalogue, photo = command.m_photos.front()] {
        auto result = withoutExceptions(work);
        if (catalogue && result && !result->is_copy)
            catalogue->move(photo.path, result->photo);
        resume(std::move(result));
    });
}

void Workspace::filesMoved(Command & command, Move & move, model::Result<MovedFiles> result)
{
    command.m_moves_files = false;
    if (!result)
        return command.finish(std::unexpected(result.error()));
    const model::PhotoId id = command.m_photos.front();
    move.result = std::move(*result);
    if (move.result.is_copy)
    {
        m_services.renderer->forget(*move.new_photo);
        return command.finish(CommandResult());
    }
    const std::deque<std::shared_ptr<Command>> waiting = m_photos.at(id).queue;
    release(m_photos.find(id));
    m_services.renderer->forget(id);
    std::string what = "was moved to the recycle bin";
    const model::PhotoId new_photo{move.result.photo};
    if (move.new_photo)
    {
        m_services.renderer->forget(new_photo);
        m_services.gallery->rename(id, new_photo);
        what = "is now " + toUtf8(new_photo.path);
    }
    m_events.push_back({move.new_photo ? EventType::PhotoMoved : EventType::PhotoRemoved, id, {}, 0, new_photo});
    m_queue->wake();
    command.finish(CommandResult{true});
    for (const auto & later : waiting)
        complete(later, std::unexpected(model::Error{model::ErrorCode::NotFound,
            std::format("{} {}", toUtf8(id.path), what)}));
}

void Workspace::changed(const model::PhotoId & id, Photo & photo, DocumentChange change)
{
    switch (change)
    {
    case DocumentChange::Edit: report(EventType::EditChanged, id); break;
    case DocumentChange::Image: report(EventType::ImageChanged, id); break;
    case DocumentChange::Mark: report(EventType::MarkChanged, id); break;
    }
    checkProfile(id, photo);
    if (!isUnsaved(photo))
        return;
    const Time due = m_services.now() + (m_closing ? std::chrono::milliseconds(0) : m_settings.save_delay);
    photo.save_at = photo.save_at ? std::min(*photo.save_at, due) : due;
}

void Workspace::checkProfile(const model::PhotoId & id, Photo & photo)
{
    const bool missing = photo.document->isProfileMissing();
    if (missing && !photo.profile_missing)
        report(EventType::ProfileMissing, id, color::toString(photo.document->state()->profile));
    photo.profile_missing = missing;
}

void Workspace::report(EventType type, const model::PhotoId & photo, std::string message)
{
    m_events.push_back({type, photo, std::move(message)});
    m_queue->wake();
}

void Workspace::deliverEvents()
{
    const std::vector<Event> events = std::exchange(m_events, {});
    if (events.empty())
        return;
    const std::map<int, std::function<void(const Event &)>> listeners = m_listeners;
    for (const Event & event : events)
        for (const auto & [subscription, listener] : listeners)
            if (m_listeners.contains(subscription))
                listener(event);
}

bool Workspace::hasOwnMark(const Photo & photo)
{
    return photo.saved_content || photo.document->mark() != photo.saved_mark;
}

bool Workspace::isUnsaved(const Photo & photo)
{
    if (!photo.document || photo.document->isReadOnly())
        return false;
    return photo.document->mark() != photo.saved_mark ||
        (photo.document->history().entries().size() > 1 && photo.document->revision() != photo.saved_revision);
}

void Workspace::startDueSaves()
{
    const Time now = m_services.now();
    for (auto & [id, photo] : m_photos)
        if (photo.save_at && *photo.save_at <= now && !photo.saving && !photo.is_moving)
            startSave(id, photo);
}

void Workspace::startSave(const model::PhotoId & id, Photo & photo)
{
    photo.saving = true;
    photo.save_at.reset();
    const Document & document = *photo.document;
    SavedEdit edit{{}, document.history().position(), document.mark(), photo.unknown_fields};
    if (document.hasEdit())
        edit.history = document.history().entries();
    m_services.workers->run(WorkKind::Save, [this, id, queue = m_queue, files = m_services.files,
        edit = std::move(edit), has_own_mark = hasOwnMark(photo), fingerprint = photo.fingerprint, content = photo.saved_content,
        revision = document.revision(), is_edited = document.isEdited(), catalogue = m_services.catalogue]() mutable {
        const Mark mark = edit.mark;
        auto result = withoutExceptions([&] {
            if (!has_own_mark)
                edit.mark = files->foreignMark(id).value_or(mark);
            return files->save(id, edit, fingerprint, content);
        });
        if (catalogue && result && !result->external_change)
            catalogue->storeEdit(id, !edit.history.empty(), is_edited, edit.mark);
        queue->post([this, id, revision, mark, saved_mark = edit.mark, result = std::move(result)]() mutable {
            saved(id, revision, mark, saved_mark, std::move(result));
        });
    });
}

void Workspace::saved(const model::PhotoId & id, uint64_t revision, Mark mark, Mark saved_mark, model::Result<SaveResult> result)
{
    const auto known = m_photos.find(id);
    if (known == m_photos.end())
        return;
    Photo & photo = known->second;
    photo.saving = false;
    if (!result)
    {
        if (!photo.retry || m_closing)
            report(EventType::SaveFailed, id, result.error().message);
        photo.retry = photo.retry ? std::min(*photo.retry * 2, m_settings.longest_retry) : m_settings.first_retry;
        if (m_closing)
            photo.save_at.reset();
        else if (!photo.save_at)
            photo.save_at = m_services.now() + *photo.retry;
        return continueAfterSave(id, photo, std::unexpected(result.error()));
    }
    if (result->problem)
        report(EventType::EditUnreadable, id, result->problem->message);
    photo.saved_content = result->content;
    if (auto & external = result->external_change)
    {
        photo.unknown_fields = std::move(external->unknown_fields);
        if (std::exchange(photo.saved_mark, external->mark) == photo.document->mark())
            static_cast<void>(photo.document->setMark(external->mark));
        photo.save_at = m_services.now();
        if (external->history.empty())
            return continueAfterSave(id, photo, {});
        HistoryEntry & current = external->history[external->position];
        HistoryEntry change(current.state, Operation::ExternalChange);
        change.unknown_state_fields = std::move(current.unknown_state_fields);
        if (photo.document->addExternalChange(std::move(change)) == CommitResult::Added)
            report(EventType::ExternalChange, id);
        return continueAfterSave(id, photo, {});
    }
    photo.saved_revision = revision;
    photo.saved_mark = saved_mark;
    if (photo.document->mark() == mark)
        static_cast<void>(photo.document->setMark(saved_mark));
    if (!isUnsaved(photo))
        photo.save_at.reset();
    else if (!photo.save_at)
        photo.save_at = m_services.now();
    if (std::exchange(photo.retry, std::nullopt))
        report(EventType::SaveRecovered, id);
    continueAfterSave(id, photo, {});
}

void Workspace::continueAfterSave(const model::PhotoId & id, Photo & photo, model::Result<void> result)
{
    if (!photo.after_save)
        return;
    if (result && (photo.save_at || isUnsaved(photo)))
        return startSave(id, photo);
    std::exchange(photo.after_save, nullptr)(std::move(result));
}

bool Workspace::isInUse(const Photo & photo)
{
    return !photo.document || !photo.queue.empty() || photo.document->openSessions() > 0 || photo.saving ||
        isUnsaved(photo);
}

void Workspace::release(std::map<model::PhotoId, Photo>::iterator photo)
{
    if (const auto & document = photo->second.document)
        m_next_revision = std::max(m_next_revision, document->revision() + 1);
    m_photos.erase(photo);
}

void Workspace::releaseDocuments()
{
    size_t count = std::ranges::count_if(m_photos | std::views::values,
        [](const Photo & photo) { return photo.document != nullptr; });
    while (count > m_settings.max_documents)
    {
        auto oldest = m_photos.end();
        for (auto it = m_photos.begin(); it != m_photos.end(); ++it)
        {
            const Photo & photo = it->second;
            if (!isInUse(photo) && (oldest == m_photos.end() || photo.last_used < oldest->second.last_used))
                oldest = it;
        }
        if (oldest == m_photos.end())
            return;
        release(oldest);
        --count;
    }
}
}
