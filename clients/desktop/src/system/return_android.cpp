#include <system/return_android.h>

#include <utility>
#include <SDL3/SDL_events.h>

namespace desktop::system::android
{
namespace
{
bool SDLCALL tell(void * function, SDL_Event * event)
{
    if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND)
        (*static_cast<std::function<void()> *>(function))();
    return true;
}
}

std::shared_ptr<void> onReturn(std::function<void()> function)
{
    const std::shared_ptr<std::function<void()>> watch(new std::function(std::move(function)), [](std::function<void()> * ended) {
        SDL_RemoveEventWatch(tell, ended);
        delete ended;
    });
    SDL_AddEventWatch(tell, watch.get());
    return watch;
}
}
