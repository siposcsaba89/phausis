#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <color/camera_look.h>
#include <color/profile_store.h>
#include "model/error.h"

namespace model
{
struct SavedLook
{
    color::ProfileId id;
    std::string label;
    std::vector<std::string> cameras;
    std::optional<std::string> picture_style; /// empty when it is unknown. Then photos never start with it
    bool is_provisional = false;
    bool is_own = false; /// of the user, so it can be changed. The others belong to the program
    bool is_in_use = false; /// unedited photos of its camera in its style start with it
    std::optional<int32_t> scenes; /// it was learned from
    std::optional<float> error; /// on scenes it had not seen, Delta E 76
};

struct SavedLooks
{
    std::vector<SavedLook> looks;
    std::vector<std::string> problems; /// one message for each file of the user that was left out
};

/// A look that was just learned.
struct NewLook
{
    color::CameraLookData look;
    std::vector<std::string> cameras; /// every name of the camera, the usual one first
    int32_t scenes = 0;
    float error = 0.0f;
};

/// The looks of the program and those of the user. The files of the user never change and are never replaced. Calls
/// block, so they belong on a worker, and can come from several workers at once.
class LookLibrary
{
public:
    virtual ~LookLibrary() = default;

    /// Reads the files again.
    virtual Result<SavedLooks> list() = 0;
    /// It is not in use before use().
    virtual Result<SavedLook> add(const NewLook & look) = 0;
    /// Replaces the choice for the same camera and style. Using a look of the program takes the choice of the user back.
    virtual Result<void> use(const color::ProfileId & id, bool is_used) = 0;
    virtual Result<void> rename(const color::ProfileId & id, const std::string & label) = 0;
    /// To the recycle bin. Edits that use it are repaired when the file comes back.
    virtual Result<void> remove(const color::ProfileId & id) = 0;
    /// Copies a file from anywhere. The look is not in use, and its label says that it comes from a file.
    virtual Result<SavedLook> importFile(const std::filesystem::path & file) = 0;
    /// Returns the new file, which never replaces another one.
    virtual Result<std::filesystem::path> exportFile(const color::ProfileId & id, const std::filesystem::path & folder) = 0;

    /// Every name the camera is sold under, or only the given one.
    virtual std::vector<std::string> cameraNames(const std::string & camera) = 0;
    virtual std::optional<color::CameraLookData> find(const color::ProfileId & id) = 0;
    /// As it was after the last call that has finished. Never null, and does not block.
    virtual std::shared_ptr<const color::ProfileStore> store() = 0;
};
}
