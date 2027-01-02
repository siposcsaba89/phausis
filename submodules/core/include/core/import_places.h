#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <model/error.h>
#include "core/camera.h"
#include "core/workspace.h"

namespace core
{
/// Where new photos can come from: a camera on the cable or the network, or a card.
struct ImportPlace
{
    std::string name; /// no other place has it
    std::string camera = {}; /// the id of the system, empty for a card
    std::filesystem::path folder = {}; /// of a card, empty for a camera

    bool operator==(const ImportPlace &) const = default;
};

class ImportPlaces
{
public:
    virtual ~ImportPlaces() = default;

    /// Cameras on the cable come first. It does not open them. Blocks, and a bad drive can make it hang.
    virtual model::Result<std::vector<ImportPlace>> list() = 0;
    /// Calls the function from any thread when a place has perhaps come or gone, until the result is destroyed.
    virtual std::shared_ptr<void> watch(std::function<void()> changed) = 0;
    /// Asks nothing of the camera.
    virtual std::shared_ptr<CameraDevice> open(const ImportPlace & camera) = 0;
    /// For so long after list() the watch can still find a camera on the network.
    virtual std::chrono::seconds searchTime() const { return {}; }
    /// False when the user has to choose every place.
    virtual bool canFind() const { return true; }
    /// False when the user has to choose some of them, as those on the cable on Android.
    virtual bool canFindAll() const { return canFind(); }
    /// For the answer of the dialog in which the user chooses where the photos come from.
    virtual ImportPlace chosen(const std::filesystem::path & folder) const;
};

/// Cameras and memory cards with a folder DCIM that are connected to this computer. On Linux a camera on the cable is a place with a
/// folder, because the desktop opens it. None on other systems.
std::shared_ptr<ImportPlaces> systemImportPlaces();

/// The places of the services. The function is never called when a drive makes it hang.
void listPlaces(Workspace & workspace, std::function<void(model::Result<std::vector<ImportPlace>>)> done);
ImportPlace chosenPlace(const Services & services, const std::filesystem::path & folder);
std::shared_ptr<ImportSource> openPlace(const Services & services, const ImportPlace & place);
}
