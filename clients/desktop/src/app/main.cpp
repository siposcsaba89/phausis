#include <cstdio>
#include <SDL3/SDL_main.h>
#include "app/start.h"
#include "system/system.h"

namespace
{
/// Until the module render is finished.
class NoRenderer final : public model::Renderer
{
public:
    void render(model::RenderRequest, RenderDone done) override
    {
        done(std::unexpected(ERROR_TEXT));
    }
    void probe(const model::PhotoId &, model::Point, float, ProbeDone done) override
    {
        done(std::unexpected(ERROR_TEXT));
    }
private:
    inline static const model::Error ERROR_TEXT{model::ErrorCode::Unsupported, "this version has no renderer"};
};
}

int main(int count, char ** arguments)
{
    desktop::system::useParentConsole();
    desktop::StartOptions options;
    for (int i = 1; i < count; ++i)
        if (!desktop::readOption(options, arguments[i]))
            std::fprintf(stderr, "Unknown option: %s\n", arguments[i]);
    return desktop::runDesktop(std::move(options), {.renderer = std::make_shared<NoRenderer>()});
}
