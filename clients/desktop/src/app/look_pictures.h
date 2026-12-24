#pragma once

#include <cstdint>
#include <memory>
#include <color/profile.h>
#include "app/alive.h"
#include "app/jpeg_pictures.h"
#include "app/part.h"
#include "app/picture_source.h"
#include "gpu/graphics.h"
#include "logic/dialog_content.h"

namespace desktop
{
/// A photo as its camera has shown it, and with a look, for a dialog. Belongs to the main thread.
class LookPictures
{
public:
    LookPictures(const Shared & shared, gpu::Graphics & graphics);

    void show(const model::PhotoId & photo, const color::ProfileId & look);
    /// Gives back their memory.
    void hide();
    DialogPictures describe(const Texts & texts) const;
private:
    void request(const core::Document & document, const color::ProfileId & look);
    void take(FinishedPicture picture, gpu::PictureSide side, model::Size & size);

    const Shared & m_shared;
    gpu::Graphics & m_graphics;
    uint64_t m_number = 0;
    model::Size m_camera_size; /// empty while it is not there
    model::Size m_look_size;
    Alive m_alive;
    PictureSource m_look;
    JpegPictures m_camera;
};
}
