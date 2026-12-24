#pragma once

#include <expected>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <color/profile_store.h>
#include "look_reader.h"

namespace rawio
{
struct StoredLook
{
    std::shared_ptr<const LookFile> file;
    color::ProfileInfo info; /// can differ from the one in the file
    bool is_own = false; /// of the user. Photos never start with it unless it is chosen for their camera
    std::set<std::string> chosen_for = {}; /// cameras. It comes before the looks of the program for them
};

class LookStore : public color::ProfileStore
{
public:
    explicit LookStore(std::vector<StoredLook> looks);

    std::vector<color::ProfileInfo> list(const std::string & camera_model) const override;
    /// Only from looks of the program, because a file of a stranger could mix up cameras.
    std::vector<std::vector<std::string>> sameCameras() const override;
    std::expected<color::CameraProfile, std::string> build(const color::ProfileId & id,
        const color::CameraProfile & calibration) const override;
private:
    std::vector<StoredLook> m_looks;
};
}
