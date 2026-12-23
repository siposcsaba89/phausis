#pragma once

#include <memory>
#include <string>
#include <vector>
#include "core/camera.h"
#include "core/import_places.h"

namespace core
{
/// Without opening them. USB drives and cards are left out, although Windows lists them too.
model::Result<std::vector<ImportPlace>> listCameras();
std::shared_ptr<CameraDevice> cameraDevice(const std::string & id);
}
