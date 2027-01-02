#pragma once

#include <memory>
#include <core/import_places.h>

namespace picked
{
/// Cameras that the user chooses in the dialog of Android, which reads them itself. Other apps that offer folders there work in the
/// same way when they tell the sizes of their files. Canon cameras on Wi-Fi are found without the dialog. The other half is
/// CameraFiles.java, and this needs its connect() before.
std::shared_ptr<core::ImportPlaces> cameraPlaces();
}
