#include "common/program.h"

#include <algorithm>
#include <thread>
#include <utility>
#include <analysis/photo_analysis.h>
#include <catalog/catalogue_file.h>
#include <catalog/imported_files.h>
#include <core/edit_files.h>
#include <core/export_files.h>
#include <core/file_saver.h>
#include <core/file_system.h>
#include <core/looks.h>
#include <core/parallel.h>
#include <core/presets.h>
#include <core/workers.h>
#include <log/log.h>
#include <lookfit/camera_look_fitter.h>
#include <rawio/jpeg_files.h>
#include <rawio/photo_files.h>
#include <rawio/user_look_files.h>
#include "work_log.h"
#ifdef _WIN32
#include <Windows.h>
#endif

namespace fs = std::filesystem;

namespace common
{
namespace
{
fs::path given_program_folder; /// empty: beside the program file

constexpr size_t WORKER_THREADS = 3; /// two write exported photos, so one is free for the photo the user opens

const std::shared_ptr<const rawio::LensList> & lensList()
{
    static const auto lenses = std::make_shared<const rawio::LensList>(programFolder() / "lenses" / "lensfun");
    return lenses;
}

std::shared_ptr<rawio::UserLookFiles> openLooks(std::shared_ptr<core::FileSystem> files)
{
    model::OpenFile open = core::opener(files);
    model::SaveFile save = core::saver(files);
    return std::make_shared<rawio::UserLookFiles>(programFolder() / "profiles", core::defaultLookFolder(), std::move(open), std::move(save),
        [files = std::move(files)](const fs::path & file) {
            return files->canRecycle(file).and_then([&] { return files->recycle(file); }).transform([](const fs::path &) {});
        });
}

/// The photos are read by the workers in the background. The pool is not kept alive, because it cannot end on its own thread.
std::shared_ptr<model::LookFitter> makeLookFitter(std::shared_ptr<model::PhotoSource> source, core::Workers & background, size_t threads)
{
    return std::make_shared<lookfit::CameraLookFitter>(std::move(source),
        [&background, helpers = threads - 1](size_t count, const std::function<void(size_t)> & function) {
            core::runParallel(background, helpers, count, function);
        });
}
}

Program::Program(DataLock lock, std::shared_ptr<core::FileSystem> files, std::shared_ptr<model::Renderer> renderer,
    std::function<void()> wake, std::shared_ptr<core::GalleryHistory> gallery, std::shared_ptr<core::ImportPlaces> places,
    std::optional<fs::path> catalogue) :
    m_lock(std::move(lock)), m_workspace(services(std::move(files), std::move(renderer), std::move(wake), std::move(gallery),
        std::move(places), std::move(catalogue))),
    m_work_log(std::make_unique<WorkLog>(m_workspace))
{
    for (const std::string & problem : m_profile_problems)
        logging::warning("{}", problem);
}

Program::~Program() = default;

core::Services Program::services(std::shared_ptr<core::FileSystem> files, std::shared_ptr<model::Renderer> renderer,
    std::function<void()> wake, std::shared_ptr<core::GalleryHistory> gallery, std::shared_ptr<core::ImportPlaces> places,
    std::optional<fs::path> catalogue)
{
    const auto source = openPhotoFiles(files);
    const auto looks = openLooks(files);
    m_profile_problems = looks->programProblems();
    const size_t background_threads = std::clamp(std::thread::hardware_concurrency() / 4, 1u, 3u);
    const auto background = std::make_shared<core::WorkerThreads>(background_threads, true);
    return {
        .source = source,
        .renderer = std::move(renderer),
        .files = std::make_shared<core::EditFiles>(files, core::defaultEditFolder(), [](const fs::path & file, const std::string & reason) {
            logging::warning("The stars in {} cannot be read: {}", logging::quoted(file), reason);
        }),
        .workers = std::make_shared<core::WorkerThreads>(WORKER_THREADS),
        .profiles = looks->store(),
        .writer = std::make_shared<rawio::JpegFiles>(core::saver(files)),
        .exports = std::make_shared<core::ExportFiles>(files, core::defaultExportList()),
        .analysis = std::make_shared<analysis::PhotoAnalysis>(source),
        .disk = files,
        .gallery = std::move(gallery),
        .presets = std::make_shared<core::PresetFiles>(files, core::defaultPresetFolder()),
        .looks = looks,
        .look_fitter = makeLookFitter(source, *background, background_threads),
        .imported = catalog::openImportedFiles(catalog::defaultImportedFile()),
        .catalogue = catalog::openCatalogue(catalogue.value_or(catalog::defaultCatalogueFile()),
            [](const std::string & problem) { logging::warning("{}", problem); }),
        .background = background,
        .places = std::move(places),
        .wake = std::move(wake)};
}

core::Workspace & Program::workspace()
{
    return m_workspace;
}

const std::vector<std::string> & Program::profileProblems() const
{
    return m_profile_problems;
}

void setProgramFolder(fs::path folder)
{
    given_program_folder = std::move(folder);
}

fs::path programFolder()
{
    if (!given_program_folder.empty())
        return given_program_folder;
#ifdef _WIN32
    std::wstring file(32768, L'\0');
    file.resize(GetModuleFileNameW(nullptr, file.data(), DWORD(file.size())));
    return fs::path(file).parent_path();
#else
    std::error_code error;
    return fs::weakly_canonical("/proc/self/exe", error).parent_path();
#endif
}

std::shared_ptr<model::PhotoSource> openPhotoFiles(std::shared_ptr<core::FileSystem> files)
{
    return std::make_shared<rawio::PhotoFiles>(core::opener(std::move(files)), lensList());
}

void readLensData()
{
    lensList()->prepare();
}

std::string_view problemOf(core::EventType type)
{
    switch (type)
    {
    case core::EventType::ProfileMissing: return "the colour profile of the edit is missing, the default one is used";
    case core::EventType::EditUnreadable: return "the saved edit could not be read";
    case core::EventType::EditReadOnly: return "the edit was saved by a newer PixelLight and can only be viewed";
    case core::EventType::ExternalChange: return "another program has changed the saved edit";
    case core::EventType::SaveFailed: return "the edit could not be saved";
    case core::EventType::SaveRecovered: return "the edit could be saved now";
    case core::EventType::EditChanged:
    case core::EventType::ImageChanged:
    case core::EventType::MarkChanged:
    case core::EventType::ProfilesChanged:
    case core::EventType::JobChanged:
    case core::EventType::PhotoMoved:
    case core::EventType::PhotoRemoved: return {};
    }
    std::unreachable();
}

std::string_view nameOf(model::ErrorCode code)
{
    switch (code)
    {
    case model::ErrorCode::NotFound: return "not_found";
    case model::ErrorCode::Unsupported: return "unsupported";
    case model::ErrorCode::Corrupt: return "corrupt";
    case model::ErrorCode::ProfileMissing: return "profile_missing";
    case model::ErrorCode::InvalidValue: return "invalid_value";
    case model::ErrorCode::StaleRevision: return "stale_revision";
    case model::ErrorCode::ReadOnly: return "read_only";
    case model::ErrorCode::IoFailure: return "io_failure";
    case model::ErrorCode::AccessDenied: return "access_denied";
    case model::ErrorCode::AlreadyExists: return "already_exists";
    case model::ErrorCode::NotEmpty: return "not_empty";
    case model::ErrorCode::GpuFailure: return "gpu_failure";
    case model::ErrorCode::Busy: return "busy";
    case model::ErrorCode::Replaced: return "replaced";
    case model::ErrorCode::Cancelled: return "cancelled";
    case model::ErrorCode::Disconnected: return "disconnected";
    case model::ErrorCode::OutOfMemory: return "out_of_memory";
    }
    std::unreachable();
}
}
