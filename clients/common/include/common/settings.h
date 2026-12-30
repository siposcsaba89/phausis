#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <color/output_space.h>
#include <core/file_system.h>
#include <core/import_folders.h>
#include <core/import_list.h>
#include <core/photo_names.h>
#include <core/photo_search.h>
#include <model/error.h>

namespace common
{
/// What the window remembers of the gallery.
struct GallerySettings
{
    std::optional<std::filesystem::path> last_folder;
    std::vector<std::filesystem::path> favourites;
    std::vector<std::filesystem::path> recent; /// the last one first
    bool folders_shown = true;
    float folders_width = 240.0f; /// at 100 %
    bool include_subfolders = false;
    bool info_shown = true; /// the data of the selected photo
    bool filmstrip_shown = true; /// the small photos in the large view
    float filmstrip_height = 0.0f; /// at 100 %. 0: the one of the layout
    float filmstrip_height_upright = 0.0f; /// the same in a window that is higher than wide
    bool next_after_mark = false; /// the large view goes on when the photo gets stars or a flag
    bool touch_next_after_mark = true; /// the same in a layout for fingers
    float thumbnail_size = 208.0f;
    bool group_bursts = false;
    int burst_pause = 1; /// seconds between two photos of a group: 1, 2 or 5
    core::SortBy sort_by = core::SortBy::Time;
    bool descending = true;

    bool operator==(const GallerySettings &) const = default;
};

/// What the window remembers of the editor.
struct EditorSettings
{
    std::string curve_background; /// a name of the window. Empty: the default
    std::optional<std::vector<std::string>> folded; /// sections of the panel. Empty: the default
    std::vector<std::string> section_order; /// Empty: the standard one
    std::string histogram_area; /// a name of the window. Empty: the default
    bool map_shown = true; /// the small whole photo while zoomed in

    bool operator==(const EditorSettings &) const = default;
};

enum class ExportFormat
{
    Jpeg,
    Tiff
};

/// What the export dialog of the window remembers.
struct ExportSettings
{
    bool beside_photos = true; /// in a subfolder there, or else in the folder below
    std::optional<std::filesystem::path> folder; /// the last one the user has chosen
    std::optional<int> longest_side; /// empty: the size of the photo
    ExportFormat format = ExportFormat::Jpeg;
    color::OutputSpace colours = color::OutputSpace::Srgb;
    int quality = 99; /// only of a JPEG

    bool operator==(const ExportSettings &) const = default;
};

/// What the dialog for renaming several photos remembers.
struct RenameSettings
{
    bool has_date = true;
    core::NumberPart number = core::NumberPart::Original;

    bool operator==(const RenameSettings &) const = default;
};

/// What the import dialog of the window remembers.
struct ImportSettings
{
    std::optional<std::filesystem::path> folder; /// the one with all photos
    std::string folder_format{core::DEFAULT_FOLDER_FORMAT};
    core::PairChoice files = core::PairChoice::Both;
    bool jpegs_in_subfolder = false;
    bool videos = false;

    bool operator==(const ImportSettings &) const = default;
};

struct UpdateSettings
{
    std::optional<bool> is_allowed; /// empty: the user has not answered yet
    int64_t last_check_unix_time = 0;
    std::string skipped_version;

    bool operator==(const UpdateSettings &) const = default;
};

/// Empty: the program chooses.
struct GraphicsChip
{
    std::string id;
    std::string name; /// to tell the user when it is missing

    bool operator==(const GraphicsChip &) const = default;
};

/// Of the window when the program ended, in the units of the system. Without a size nothing is known.
struct WindowPlace
{
    int width = 0;
    int height = 0;
    bool has_position = false;
    int x = 0;
    int y = 0;
    bool is_maximised = false;

    bool operator==(const WindowPlace &) const = default;
};

struct Settings
{
    /// Real paths of the folders that AI programs can use through MCP. Empty: none.
    std::vector<std::filesystem::path> mcp_folders;
    GallerySettings gallery = {};
    EditorSettings editor = {};
    ExportSettings exporting = {};
    RenameSettings renaming = {};
    ImportSettings importing = {};
    UpdateSettings updates = {};
    std::string language = {}; /// of the window, a code such as hu. Empty: the one of the system
    std::string layout = {}; /// of the window. Empty: the one that fits the device
    int slider_hold = 100; /// milliseconds, until a finger that rests on a slider, or on something else that it can grab, has it. 0: at once, so nobody can scroll from a slider
    std::map<std::string, std::string> screen_colours = {}; /// the choice of the user for a screen, by names of the window
    WindowPlace window = {};
    GraphicsChip graphics_chip = {}; /// of the window, from its next start on
    /// The changed keys of an action of the window, such as ctrl+shift+z. An empty list: it has none.
    std::map<std::string, std::vector<std::string>> keys = {};

    bool operator==(const Settings &) const = default;
};

/// The settings of all Phausis programs of this user.
std::filesystem::path defaultSettingsFile();
/// A missing file gives the defaults, a damaged one an error. In the parts of the window, a value that cannot be used
/// gives its default.
model::Result<Settings> readSettings(core::FileSystem & files, const std::filesystem::path & file);
model::Result<Settings> parseSettings(std::string_view text);
/// Reads, changes and writes the settings while no other program does. Keeps what other versions have stored in the file.
/// Nothing is written when the function returns an error.
model::Result<Settings> changeSettings(core::FileSystem & files, const std::filesystem::path & file,
    const std::function<model::Result<void>(Settings &)> & change);
}
