#pragma once

#include <format>
#include <fstream>
#include <logic/editor.h>
#include <workspace_support.h>

/// An editor for photos in a folder of its own.
class EditorFolderTest : public WorkspaceTest
{
protected:
    EditorFolderTest()
    {
        folder = fs::canonical(fs::temp_directory_path()) / std::format("phausis_editor_{}",
            std::chrono::steady_clock::now().time_since_epoch().count());
        fs::create_directories(folder);
        editor = std::make_unique<desktop::Editor>(*workspace, workers, [this] { ++changes; });
    }
    ~EditorFolderTest() override
    {
        editor.reset();
        fs::remove_all(folder);
    }

    model::PhotoId makePhoto(const char * name, model::PhotoInfo info = photoInfo())
    {
        std::ofstream(folder / name) << "pixels";
        const model::PhotoId photo{fs::canonical(folder / name)};
        addPhoto(photo, std::move(info));
        return photo;
    }

    fs::path folder;
    int changes = 0;
    std::unique_ptr<desktop::Editor> editor;
};
