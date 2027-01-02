#include "dev/script.h"

#include <algorithm>
#include <cstdio>
#include <dev/picture_files.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/StringUtilities.h>

namespace desktop::dev
{
namespace
{
double now()
{
    return double(SDL_GetTicksNS()) * 1e-6;
}
}

Script::Script(Application & application) :
    m_application(application)
{
}

bool Script::waitUntil(const std::function<bool()> & reached, double limit_ms)
{
    const double end = now() + limit_ms;
    while (!reached())
    {
        if (now() > end)
            return false;
        m_application.step(std::chrono::duration<double, std::milli>(20.0));
    }
    return true;
}

bool Script::settle()
{
    m_application.step(std::chrono::duration<double, std::milli>(0.0));
    return waitUntil([this] { return m_application.isSettled(); });
}

void Script::goToFirstPhoto()
{
    const Gallery & gallery = m_application.gallery();
    key(SDLK_HOME);
    settle();
    while (gallery.currentTile() >= 0 && !gallery.shown().empty())
    {
        key(SDLK_DOWN);
        settle();
    }
}

bool Script::rest()
{
    return settle() && waitUntil([this] { return m_application.editor().saveState() != SaveState::Waiting; }) && settle();
}

void Script::runFor(double milliseconds)
{
    const double end = now() + milliseconds;
    while (now() < end)
        m_application.step(std::chrono::duration<double, std::milli>(std::max(0.0, end - now())));
}

void Script::send(SDL_Event event)
{
    SDL_PushEvent(&event);
}

void Script::move(model::Point point, bool pressed)
{
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.which = DEVICE;
    event.motion.state = pressed ? SDL_BUTTON_LMASK : 0;
    const float density = SDL_GetWindowPixelDensity(m_application.window());
    event.motion.x = point.x / density;
    event.motion.y = point.y / density;
    send(event);
}

void Script::press(model::Point point)
{
    move(point);
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.which = DEVICE;
    event.button.button = SDL_BUTTON_LEFT;
    send(event);
}

void Script::release(model::Point point)
{
    move(point, true);
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.which = DEVICE;
    event.button.button = SDL_BUTTON_LEFT;
    send(event);
}

void Script::click(model::Point point, SDL_Keymod modifiers)
{
    const SDL_Keymod before = SDL_GetModState();
    SDL_SetModState(modifiers);
    press(point);
    release(point);
    if (modifiers != SDL_KMOD_NONE)
        settle(); // the state must not change before the events are handled
    SDL_SetModState(before);
}

void Script::startDrag(model::Point from, model::Point to, SDL_Keymod modifiers)
{
    const SDL_Keymod before = SDL_GetModState();
    SDL_SetModState(modifiers);
    press(from);
    settle();
    SDL_SetModState(before);
    move(to, true);
    settle();
}

void Script::drag(model::Point from, model::Point to)
{
    press(from);
    move({(from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f}, true);
    runFor(30);
    move(to, true);
    runFor(30);
    release(to);
    settle();
}

model::Point Script::onWindow(model::Point on_canvas)
{
    const Rml::Vector2f start = find("#photo")->GetAbsoluteOffset(Rml::BoxArea::Content);
    return {start.x + on_canvas.x, start.y + on_canvas.y};
}

model::Point Script::onPhoto(float x, float y)
{
    const PixelRect image = m_application.view().place({});
    return onWindow({image.x + x * image.width, image.y + y * image.height});
}

void Script::doubleClick(model::Point point)
{
    click(point);
    click(point);
}

void Script::rightClick(model::Point point)
{
    move(point);
    for (const auto type : {SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP})
    {
        SDL_Event event{};
        event.type = type;
        event.button.which = DEVICE;
        event.button.button = SDL_BUTTON_RIGHT;
        event.button.x = point.x / SDL_GetWindowPixelDensity(m_application.window());
        event.button.y = point.y / SDL_GetWindowPixelDensity(m_application.window());
        send(event);
    }
}

void Script::wheel(float steps, model::Point point, float to_the_right)
{
    move(point);
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.which = DEVICE;
    event.wheel.x = to_the_right;
    event.wheel.y = steps;
    send(event);
}

void Script::finger(SDL_EventType type, SDL_FingerID finger, model::Point point)
{
    const Rml::Vector2i window = m_application.ui().context().GetDimensions();
    SDL_Event event{};
    event.type = type;
    event.tfinger.timestamp = SDL_GetTicksNS();
    event.tfinger.touchID = 1;
    event.tfinger.fingerID = finger;
    event.tfinger.x = point.x / float(window.x);
    event.tfinger.y = point.y / float(window.y);
    send(event);
}

void Script::keyDown(SDL_Keycode key, SDL_Keymod modifiers)
{
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.which = DEVICE;
    event.key.key = key;
    event.key.mod = modifiers;
    send(event);
}

void Script::keyUp(SDL_Keycode key)
{
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_UP;
    event.key.which = DEVICE;
    event.key.key = key;
    send(event);
}

void Script::key(SDL_Keycode key, SDL_Keymod modifiers)
{
    keyDown(key, modifiers);
    keyUp(key);
}

void Script::type(const char * text)
{
    SDL_Event event{};
    event.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = text;
    send(event);
}

void Script::savePicture(const std::filesystem::path & jpeg)
{
    const model::Image rgba = m_application.graphics().screen().readImage();
    model::Image rgb{rgba.size, model::OutputFormat::Rgb8, {}};
    for (size_t i = 0; i < rgba.pixels.size(); i += 4)
        rgb.pixels.insert(rgb.pixels.end(), {rgba.pixels[i], rgba.pixels[i + 1], rgba.pixels[i + 2]});
    const auto written = pictureFiles().writeJpeg(rgb, jpeg, {.quality = 97}, model::ExistingFile::Replace);
    if (!written)
        std::fprintf(stderr, "%s\n", written.error().message.c_str());
}

Rml::Element * Script::find(const std::string & selector)
{
    return m_application.ui().document().QuerySelector(selector);
}

Rml::Element * Script::control(const std::string & param)
{
    return find(".control[param=\"" + param + "\"]");
}

Rml::Element * Script::menuItem(const char * text)
{
    if (!m_application.dialogs().isMenu())
        return nullptr;
    Rml::ElementList names;
    m_application.dialogs().document().QuerySelectorAll(names, "#menu button .name");
    const auto name = std::ranges::find(names, Rml::StringUtilities::EncodeRml(m_application.texts()(text)), [](Rml::Element * element) {
        return element->GetInnerRML();
    });
    return name == names.end() ? nullptr : (*name)->GetParentNode();
}

model::Point Script::middleOf(Rml::Element * element)
{
    if (!element)
    {
        std::fprintf(stderr, "The element to point at is missing\n");
        return {};
    }
    const Rml::Vector2f middle = element->GetAbsoluteOffset(Rml::BoxArea::Border) +
        element->GetBox().GetSize(Rml::BoxArea::Border) * 0.5f;
    return {middle.x, middle.y};
}

void Script::scrollTo(const std::string & param)
{
    control(param)->ScrollIntoView();
}

model::Point Script::onRail(const std::string & param, float position)
{
    Rml::Element * rail = control(param)->QuerySelector(".rail");
    const Rml::Vector2f start = rail->GetAbsoluteOffset(Rml::BoxArea::Content);
    const Rml::Vector2f size = rail->GetBox().GetSize();
    return {start.x + position * size.x, start.y + size.y * 0.5f};
}

model::Point Script::onThumb(const std::string & param)
{
    return middleOf(control(param)->QuerySelector(".thumb"));
}

model::Point Script::onCurve(float x, float y)
{
    Rml::Element * curve = find("#curve");
    const Rml::Vector2f start = curve->GetAbsoluteOffset(Rml::BoxArea::Content);
    const Rml::Vector2f size = curve->GetBox().GetSize();
    return {start.x + x * size.x, start.y + (1.0f - y) * size.y};
}

model::Point Script::onCrop(float x, float y)
{
    const Rml::Vector2f start = find("#crop")->GetAbsoluteOffset(Rml::BoxArea::Content);
    const PixelRect frame = m_application.crop().frame();
    return {start.x + frame.x + x * frame.width, start.y + frame.y + y * frame.height};
}

std::string Script::textOf(const std::string & param)
{
    return rmlui_dynamic_cast<Rml::ElementFormControl *>(control(param)->QuerySelector("input"))->GetValue();
}

void Script::enter(const std::string & param, const char * text)
{
    Rml::Element * field = control(param)->QuerySelector("input");
    click(middleOf(field));
    settle();
    rmlui_dynamic_cast<Rml::ElementFormControlInput *>(field)->Select();
    type(text);
    settle();
}
}
