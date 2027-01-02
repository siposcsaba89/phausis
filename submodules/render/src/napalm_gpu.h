#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include <CVLight/convert.h>
#include <CVLight/detail.h>
#include <CVLight/histogram.h>
#include <CVLight/highlights.h>
#include <CVLight/hue_sat_map_correction.h>
#include <CVLight/light_base.h>
#include <CVLight/picture.h>
#include <CVLight/retouch.h>
#include <CVLight/rgb_linearize.h>
#include <CVLight/tone_mapping.h>
#include <napalm/napalm.h>
#include "gpu.h"
#include "spot_plan.h"

namespace render
{
enum class Stage
{
    Linear,
    Demosaiced,
    Colour,
    Tone
};

/// Shows the images between the stages to the tool for the reference images. The row is where the strip starts.
using StageListener = std::function<void(Stage stage, const napalm::Img & image, int32_t first_row)>;

struct NapalmPhoto;

class NapalmGpu : public Gpu
{
public:
    /// The memory is for tests. Not set: what the device has.
    explicit NapalmGpu(napalm::ContextOptions options, StageListener listener = {}, std::optional<uint64_t> memory = {},
        std::function<void(const std::string &)> log = {});
    ~NapalmGpu() override;

    model::Size maxImageSize() const override;
    bool hasLittleMemory() const override;
    std::unique_ptr<GpuPhoto> load(const model::PhotoInfo & info, std::span<const std::byte> samples, bool with_highlights) override;
    bool hasHighlights(const GpuPhoto & photo, bool rebuilt) const override;
    /// RGBA values. For the tool that compares the colour steps with the Python model.
    std::unique_ptr<GpuPhoto> loadDemosaiced(model::Size size, std::span<const uint16_t> colours);
    std::unique_ptr<GpuPhoto> loadLinear(const model::PhotoInfo & info, std::span<const std::byte> samples);
    bool hasDetail(const GpuPhoto & photo, const DetailSettings & settings) const override;
    void chooseDetail(GpuPhoto & photo, const DetailSettings & settings, const DetailSettings * other) override;
    bool hasTwoDetails(const GpuPhoto & photo) const override;
    void dropOtherDetail(GpuPhoto & photo) override;
    bool improveDetail(GpuPhoto & photo, const DetailSettings & settings, const DetailSettings * other) override;
    bool canSharpen(const GpuPhoto & photo, const DetailSettings & settings) const override;
    size_t keptBytes(const GpuPhoto & photo) const override;
    uint64_t bytesForDetail(const GpuPhoto & photo, const DetailSettings & settings, const DetailSettings * other) const override;
    void dropKeptDetail(GpuPhoto & photo) override;
    void dropBuffers() override;
    void render(const GpuPhoto & photo, const RenderSetup & setup, const Strip & strip, std::span<std::byte> pixels,
        StripStatistics * statistics) override;
    void render(const GpuPhoto & photo, const RenderSetup & setup, const Strip & strip, const WindowImage & target,
        StripStatistics * statistics) override;
    std::vector<Eigen::Vector3f> read(const GpuPhoto & photo, const PixelRect & area) override;
    std::vector<float> readSensor(const GpuPhoto & photo, const PixelRect & area) override;
    const napalm::DeviceInfo & device() const;
private:
    using ImgPtr = std::unique_ptr<napalm::Img>;
    using BufferPtr = std::unique_ptr<napalm::Buffer>;

    struct DestroyContext
    {
        void operator()(napalm::Context * context) const { napalm::destroyContext(context); }
    };

    /// Keeps a copy of what is on the GPU, so that only changes are sent.
    struct UploadedTable
    {
        std::optional<HueSatTable> values;
        ImgPtr image;
    };
    struct UploadedCurve
    {
        std::vector<float> values;
        ImgPtr image;
    };
    struct UploadedBuffer
    {
        std::vector<float> values;
        BufferPtr buffer;
    };

    struct Inputs
    {
        const napalm::Img & photo;
        const napalm::Img * light_base = nullptr;
        WhiteSetup white;
    };

    /// Images with the size of a strip, only for pictures that do not go to the window.
    struct Stages
    {
        ImgPtr colour;
        ImgPtr tone;
    };

    struct KnownNoise
    {
        model::SensorNoise sensor;
        std::array<float, 3> multipliers;
        bool is_xtrans = false;
        cvl::DetailNoise noise;
    };

    void takeDetailStep(NapalmPhoto & photo, const DetailSettings & settings, const DetailSettings * other);
    bool hasRoomForTwo(const NapalmPhoto & photo) const;
    bool hasRoomToKeep(const NapalmPhoto & photo, bool has_two_details) const;
    /// The noise reduction for these settings will be kept, because only the sharpening has changed.
    bool willKeep(const NapalmPhoto & photo, const DetailSettings & settings, bool has_two_details) const;
    /// The new image is the one that is shown. The old one stays when it is the best one for the other settings.
    void replaceImage(NapalmPhoto & photo, ImgPtr image, const DetailSettings * other);
    /// The image is about to be written again. When the one before is needed for the other settings, it gets a new one.
    void prepareImage(NapalmPhoto & photo, const DetailSettings & settings, const DetailSettings * other);
    void demosaic(NapalmPhoto & photo, bool with_highlights);
    cvl::Highlights::Photo clippedPhoto(NapalmPhoto & photo);
    const cvl::DetailNoise & noiseOf(const model::PhotoInfo & info);
    void startDetail(const NapalmPhoto & photo, const DetailSettings & settings);
    ImgPtr createImage(napalm::ImgChannelFormat channels, napalm::DataType type, int32_t width, int32_t height) const;
    /// The image has these spots repaired afterwards, and is the same as if they were the only ones ever.
    void repairSpots(const GpuPhoto & photo, const model::Spots & spots);
    void updateHalves(const GpuPhoto & photo, const std::vector<cvl::Retouch::Box> & changed);
    BufferPtr bufferFor(size_t size);
    /// Of the uploaded numbers the ones with this white, null when there are none.
    napalm::Buffer * numbersWith(const std::array<float, 4> & white) const;
    /// The photo in the size that the setup asks for. The halves are kept until the white balance changes.
    const napalm::Img & sourceImage(const GpuPhoto & photo, const RenderSetup & setup);
    const napalm::Img & lightBase(const GpuPhoto & photo, float exposure);
    Inputs prepare(const GpuPhoto & photo, const RenderSetup & setup);
    /// The target holds only the strip.
    void calculate(const Inputs & inputs, const RenderSetup & setup, const Strip & strip, napalm::Img & target);
    /// The target holds the whole picture.
    void calculateForWindow(const Inputs & inputs, const RenderSetup & setup, const Strip & strip, napalm::Img & target);
    void startStatistics(const napalm::Img & image, const cvl::HistogramRows & rows);
    void readStatistics(StripStatistics & statistics);
    Stages & stages(int32_t width, int32_t rows);
    napalm::Img & toneImage(int32_t width, int32_t rows);
    void upload(UploadedTable & target, const std::optional<HueSatTable> & table);
    void upload(UploadedCurve & target, const std::vector<float> & curve);
    void upload(UploadedBuffer & target, std::span<const float> values);
    void show(Stage stage, const napalm::Img & image, int32_t first_row = 0) const;

    std::unique_ptr<napalm::Context, DestroyContext> m_context;
    const uint64_t m_memory;
    StageListener m_listener;
    std::function<void(const std::string &)> m_log;
    cvl::RGBLinearize m_demosaic;
    cvl::Highlights m_highlights;
    cvl::Detail m_detail;
    uint64_t m_detail_work = 0; /// the last one that was started
    std::vector<KnownNoise> m_known_noise;
    cvl::LightBase m_light_base;
    cvl::Retouch m_retouch;
    std::vector<BufferPtr> m_free_buffers; /// for what is under the spots
    cvl::HSVCorrection m_colour;
    cvl::ToneMapping m_tone;
    cvl::Picture m_picture;
    cvl::Convert m_convert;
    cvl::Histogram m_histogram;

    UploadedBuffer m_output_to_source;
    UploadedBuffer m_camera_to_pro_photo;
    UploadedBuffer m_camera_white;
    UploadedBuffer m_uncut_white; /// only with gradients that move the white
    UploadedTable m_hue_sat_map;
    UploadedTable m_look_table;
    UploadedCurve m_look_curve;
    UploadedBuffer m_look_stage;
    UploadedCurve m_tone_curve;
    UploadedCurve m_user_curve;
    UploadedBuffer m_pro_photo_to_output;
    UploadedBuffer m_output_space;
    UploadedBuffer m_light;
    UploadedBuffer m_base;

    std::array<Stages, 2> m_stages; /// the last used first, so a preview between the strips of an export creates nothing
    BufferPtr m_pixels;
    BufferPtr m_clipped;
};
}
