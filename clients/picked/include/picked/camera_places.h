#pragma once

#include <memory>
#include <core/import_places.h>

namespace picked
{
/// Cameras that the user chooses in the dialog of Android, which reads them itself. Other apps that offer folders there work in the
/// same way when they tell the sizes of their files. The other half is CameraFiles.java, and nothing here works before its connect().
std::shared_ptr<core::ImportPlaces> cameraPlaces();
}
