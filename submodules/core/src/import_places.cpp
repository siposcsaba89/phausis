#include "core/import_places.h"

#include <utility>
#include <core/file_system.h>
#include "exceptions.h"

namespace core
{
void listPlaces(Workspace & workspace, std::function<void(model::Result<std::vector<ImportPlace>>)> done)
{
    workspace.services().start_thread([places = workspace.services().places,
        answer = workspace.onMainThread<model::Result<std::vector<ImportPlace>>>(std::move(done))] {
        answer(withoutExceptions([&] { return places ? places->list() : model::Result<std::vector<ImportPlace>>(); }));
    });
}

ImportPlace ImportPlaces::chosen(const std::filesystem::path & folder) const
{
    return {.name = toUtf8(folder), .folder = folder};
}

ImportPlace chosenPlace(const Services & services, const std::filesystem::path & folder)
{
    return services.places ? services.places->chosen(folder) : ImportPlace{.name = toUtf8(folder), .folder = folder};
}

std::shared_ptr<ImportSource> openPlace(const Services & services, const ImportPlace & place)
{
    return place.camera.empty() ? openFolderSource(services.disk, services.source, place.folder) :
        openCameraSource(services.places->open(place), place.name, services.source);
}
}
