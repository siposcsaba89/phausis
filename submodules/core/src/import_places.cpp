#include "core/import_places.h"

#include <utility>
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

std::shared_ptr<ImportSource> openPlace(const Services & services, const ImportPlace & place)
{
    return place.camera.empty() ? openFolderSource(services.disk, services.source, place.folder) :
        openCameraSource(services.places->open(place), place.name, services.source);
}
}
