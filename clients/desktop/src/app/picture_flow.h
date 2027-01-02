#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include "app/comparison.h"
#include "app/jpeg_pictures.h"
#include "app/picture_source.h"
#include "app/tone_source.h"
#include "app/ui.h"
#include "app/whole_picture.h"
#include "gpu/graphics.h"
#include "logic/actions.h"
#include "logic/crop_tool.h"
#include "logic/curve_tool.h"
#include "logic/draw_reasons.h"
#include "logic/editor.h"
#include <logic/moving_size.h>
#include "logic/overview_map.h"
#include "logic/photo_counts.h"
#include "logic/picture_place.h"
#include "logic/picture_requests.h"
#include "logic/spot_tool.h"
#include "logic/view.h"
#include "logic/window_content.h"

namespace desktop
{
/// Brings the open photo onto the screen: asks for the pictures the window needs and shows the finished ones, also the photo
/// before its edits, both sides of a comparison, JPEGs, the tones behind the curve and the histogram. Belongs to the main thread. It must
/// end before all it was given.
class PictureFlow
{
public:
    struct Parts
    {
        std::shared_ptr<model::Renderer> renderer;
        std::shared_ptr<model::PhotoSource> source;
        gpu::Graphics & graphics;
        Ui & ui;
        Editor & editor;
        View & view;
        CropTool & crop;
        SpotTool & spots;
        GradientTool & gradients;
        CurveTool & curve;
        PhotoCounts & counts;
        OverviewMap & map;
    };
    struct Callbacks
    {
        std::function<void()> on_ready; /// a picture is finished. From any thread
        std::function<void(DrawReason)> on_change;
        std::function<void()> on_shown; /// what the window says about the picture is outdated
        std::function<void(const model::Error &)> fail; /// the graphics chip is lost
        std::function<float()> scale; /// of the window
    };

    PictureFlow(Parts parts, Callbacks callbacks);
    PictureFlow(const PictureFlow &) = delete;
    PictureFlow & operator=(const PictureFlow &) = delete;

    void addActions(Actions & actions);
    /// Another photo is open, or none.
    void startPhoto();
    /// The photo has its edits again and nothing beside it.
    void leavePhoto();
    /// The next picture for the crop tool gets a new size.
    void startTool();
    /// The renderer does not have the photo any more. The editor loads it when it is shown again.
    void loadAgain();
    /// The same, but at once. The picture on the screen stays until the finished one is there.
    void loadBehindPicture();
    /// True when a new picture can be there soon. The photo can be dragged by the pointer.
    bool requestPicture(Tool tool, bool is_dragged);
    /// For the tones of the curve, the numbers of the whole photo, the map and the photo behind the picture.
    void requestSmallPictures(Tool tool, bool is_dragged);
    bool hasNewPicture();
    bool hasSmallPictures() const;
    void takePicture();
    void takeSmallPictures();
    void showTones();
    void placePicture();
    /// After the elements were replaced.
    void showAgain();

    /// Every change goes back to the photo with its edits.
    void toggleBefore();
    /// The photo is shown without its edits.
    bool isUnedited() const;
    /// Ends also when the photo is not shown any more or a tool starts. Edits do not end it.
    void toggleComparison();
    void stopComparison();
    void updateBefore(bool in_gallery, Tool tool);
    /// It looks different without its edits.
    bool isEdited() const;

    /// Something has arrived or is missing.
    bool isWaiting() const;
    bool showsLastRequest() const;
    bool showsPhoto() const;
    /// The picture on the screen and the one that belongs there.
    bool hasGeometry(const color::Geometry & geometry) const;
    Comparison & comparison();
    const Comparison & comparison() const;
    /// It has its fringes, although they should be corrected.
    bool isMissingFringes() const;
    uint64_t shownPicture() const;
    uint64_t requestedPicture() const;
    double firstPictureTime() const;
private:
    struct ShownPicture
    {
        uint64_t number = 0;
        uint64_t photo_number = 0;
        color::Geometry geometry; /// of the image
        std::optional<model::Rect> region; /// empty without a picture
    };

    struct Before
    {
        std::shared_ptr<const model::EditState> state;
        uint64_t revision = 0; /// of the document
    };

    /// While the photo is compared. The request is for the edited side.
    bool requestPair(const core::Document & document, model::RenderRequest edited, bool is_dragged);
    bool requestJpeg(const core::Document & document);
    void measure(FinishedPicture & picture);
    void requestTones(const core::Document & document, bool is_dragged);
    void requestWhole(const core::Document & document);
    void showCounts();
    void placeMap();
    /// Of the picture, not of the controls.
    std::shared_ptr<const model::EditState> pictureState() const;
    /// The photo as it was at first, with the crop it has now. Null without a photo.
    std::shared_ptr<const model::EditState> stateBefore() const;
    void takePair();
    /// False when it cannot be shown.
    bool showPicture(FinishedPicture & picture, gpu::PictureSide side);
    PictureOutline pictureOutline() const;
    /// The small whole photo, for the parts that a late picture does not cover while the view moves.
    PictureOutline outlineBehind() const;

    gpu::Graphics & m_graphics;
    Ui & m_ui;
    Editor & m_editor;
    View & m_view;
    CropTool & m_crop;
    SpotTool & m_spots;
    GradientTool & m_gradients;
    CurveTool & m_curve;
    PhotoCounts & m_counts;
    OverviewMap & m_map;
    Callbacks m_callbacks;

    PictureSource m_pictures;
    JpegPictures m_jpegs;
    ToneSource m_tones;
    WholePicture m_whole;
    Comparison m_comparison;

    PictureRequests m_requests;
    MovingSize m_moving_size;
    PictureRequest m_asked; /// the last one
    ShownPicture m_shown;
    std::optional<Before> m_before; /// while the photo is shown without its edits
    bool m_before_toggled = false;
    std::optional<FinishedPicture> m_on_screen; /// only an image of the graphics chip
    std::optional<FinishedPicture> m_kept; /// the other one of before and after, so switching calculates nothing
    bool m_pair_is_outdated = false; /// another one is needed as soon as the last one is there
    std::optional<FinishedPicture> m_late_picture; /// from the end of a comparison
    uint64_t m_told_detail_skipped = 0; /// the last photo with this notice
    color::Geometry m_image_geometry; /// of the image that belongs into the view
    std::optional<ImageView> m_crop_view; /// while the crop tool is open
    model::Size m_crop_picture;
    bool m_fringes_missing = false;
    std::optional<HistogramLine> m_curve_inputs;
    double m_first_picture = 0.0;
};
}
