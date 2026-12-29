#include "desktop_camera.h"

#include <algorithm>
#include <memory>
#include <string_view>
#if defined(__linux__) && !defined(__ANDROID__)
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;

namespace core
{
bool isDesktopCamera(const fs::path & folder)
{
    return std::ranges::any_of(folder, [](const fs::path & part) {
        const auto name = part.u8string();
        return name.starts_with(u8"gphoto2:host=") || name.starts_with(u8"mtp:host=");
    });
}

#if defined(__linux__) && !defined(__ANDROID__)
namespace
{
const size_t LARGEST_THUMBNAIL = 4 << 20;
const char * const PREVIEW = "preview::icon";

/// Loaded only here, because not every desktop has it.
struct Gio
{
    template <typename F>
    static F * find(void * library, const char * name)
    {
        return reinterpret_cast<F *>(library ? ::dlsym(library, name) : nullptr);
    }

    void * library = ::dlopen("libgio-2.0.so.0", RTLD_LAZY | RTLD_LOCAL | RTLD_NODELETE);
    void * (*fileForPath)(const char *) = find<void *(const char *)>(library, "g_file_new_for_path");
    void * (*queryInfo)(void *, const char *, int, void *, void **) =
        find<void *(void *, const char *, int, void *, void **)>(library, "g_file_query_info");
    void * (*attribute)(void *, const char *) = find<void *(void *, const char *)>(library, "g_file_info_get_attribute_object");
    void * (*loadIcon)(void *, int, char **, void *, void **) =
        find<void *(void *, int, char **, void *, void **)>(library, "g_loadable_icon_load");
    int (*readAll)(void *, void *, size_t, size_t *, void *, void **) =
        find<int(void *, void *, size_t, size_t *, void *, void **)>(library, "g_input_stream_read_all");
    void (*release)(void *) = find<void(void *)>(library, "g_object_unref");

    bool isComplete() const
    {
        return fileForPath && queryInfo && attribute && loadIcon && readAll && release;
    }
};
}

model::Result<std::string> readDesktopThumbnail(const fs::path & file)
{
    static const Gio gio;
    const auto missing = std::unexpected(model::Error{model::ErrorCode::Unsupported, "the camera gives no thumbnail"});
    if (!gio.isComplete())
        return missing;
    const auto release = [](void * object) { gio.release(object); };
    using Object = std::unique_ptr<void, decltype(release)>;
    const Object place(gio.fileForPath(file.c_str()), release);
    const Object info(place ? gio.queryInfo(place.get(), PREVIEW, 0, nullptr, nullptr) : nullptr, release);
    void * const icon = info ? gio.attribute(info.get(), PREVIEW) : nullptr; // belongs to info
    const Object stream(icon ? gio.loadIcon(icon, 0, nullptr, nullptr, nullptr) : nullptr, release);
    if (!stream)
        return missing;
    std::string jpeg(LARGEST_THUMBNAIL, '\0');
    size_t size = 0;
    if (!gio.readAll(stream.get(), jpeg.data(), jpeg.size(), &size, nullptr, nullptr) || size == 0 || size == jpeg.size())
        return missing;
    jpeg.resize(size);
    return jpeg;
}
#else
model::Result<std::string> readDesktopThumbnail(const fs::path &)
{
    return std::unexpected(model::Error{model::ErrorCode::Unsupported, "only on the Linux desktop"});
}
#endif
}
