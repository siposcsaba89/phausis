#include <dev/script.h>

#include <format>
#include <dev/report.h>

namespace desktop::dev
{
namespace
{
void slide(Script & script, const char * name, float position)
{
    script.drag(script.onThumb(name), script.onRail(name, position));
}

void draw(Script & script, const char * shape, model::Point from, model::Point to)
{
    script.click(script.middleOf(script.find(std::format(".gradient-panel [data-event-click=\"act('draw_{}_gradient')\"]", shape))));
    script.settle();
    script.drag(script.onPhoto(from.x, from.y), script.onPhoto(to.x, to.y));
}
}

void checkGradients(Application & application, Script & script, Report & report)
{
    Editor & editor = application.editor();
    const auto gradients = [&] { return editor.shownState()->local_adjustments; };
    const auto history = [&] { return editor.document()->history().position(); };
    const auto handle = [&](size_t index, size_t number) { return script.onWindow(application.gradients().marks().at(index).handles.at(number)); };
    editor.resetAll();
    script.settle();
    const size_t before = history();

    script.key(SDLK_L);
    script.settle();
    script.click(script.middleOf(script.find(".shapes button")));
    script.settle();
    const bool chosen = application.gradients().chosenShape().has_value();
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("Escape takes the chosen shape back and the tool stays", chosen && !application.gradients().chosenShape() &&
        application.tool() == Tool::Gradients);
    draw(script, "linear", {0.5f, 0.1f}, {0.5f, 0.5f});
    draw(script, "radial", {0.4f, 0.6f}, {0.6f, 0.7f});
    report.check("L and a drag draw both shapes, each as one step", application.tool() == Tool::Gradients && gradients().size() == 2 &&
        history() == before + 2 && application.gradients().selected() == 1 && !application.gradients().chosenShape(),
        std::format("{} gradients, {} steps", gradients().size(), history() - before));
    if (gradients().size() != 2)
        return;

    slide(script, "local.exposure", 0.7f);
    const float exposure = gradients()[1].settings.exposure;
    report.check("a slider changes only the selected gradient, as one step", exposure > 1.0f && gradients()[0].settings == model::LocalSettings() &&
        editor.shownState()->tone.exposure == 0.0f && history() == before + 3, std::format("{}", exposure));

    const auto radial = [&] { return std::get<model::RadialShape>(gradients()[1].shape); };
    const model::RadialShape old = radial();
    const model::Point right = handle(1, 1);
    script.drag(right, {right.x + 40.0f, right.y});
    const model::RadialShape wider = radial();
    const model::Point turn = script.onWindow(application.gradients().marks().at(1).turn.value());
    script.drag(turn, {turn.x, turn.y + 60.0f});
    report.check("the handles change the size and the angle", wider.radius_x > old.radius_x && wider.radius_y == old.radius_y &&
        radial().angle != wider.angle && radial().radius_x == wider.radius_x && history() == before + 5);

    script.press(handle(1, 0));
    script.move(script.onPhoto(0.8f, 0.3f), true);
    script.runFor(30);
    script.key(SDLK_ESCAPE);
    script.release(script.onPhoto(0.8f, 0.3f));
    script.settle();
    const bool stays = history() == before + 5 && application.tool() == Tool::Gradients;
    script.key(SDLK_DELETE);
    script.waitUntil([&] { return gradients().size() == 1; }, 3000.0);
    script.settle();
    report.check("Escape cancels a drag, Delete removes the gradient and not the photo", stays && gradients().size() == 1 && editor.document() &&
        history() == before + 6 && !application.dialogs().isOpen());
    script.key(SDLK_H);
    script.settle();
    const bool hidden = application.gradients().marks().empty();
    script.key(SDLK_H);
    script.key(SDLK_L);
    script.settle();
    report.check("H hides the lines and L closes the tool", hidden && application.tool() == Tool::None);
    editor.resetAll();
    script.settle();
}

int runGradientChecks(Application & application, Script & script)
{
    Report report;
    checkGradients(application, script, report);
    report.check("the UI files have no problems", application.ui().warnings() == 0, std::format("{} messages", application.ui().warnings()));
    return report.finish();
}

void showGradients(Application & application, Script & script, const std::string & name, const std::function<void(const std::string &)> & save)
{
    script.key(SDLK_L);
    script.settle();
    save("gradients_empty_" + name);
    draw(script, "linear", {0.5f, 0.15f}, {0.45f, 0.5f});
    slide(script, "local.exposure", 0.3f);
    script.move(script.onPhoto(0.9f, 0.9f));
    script.settle();
    save("gradients_linear_" + name);
    draw(script, "radial", {0.45f, 0.65f}, {0.65f, 0.78f});
    slide(script, "local.exposure", 0.62f);
    slide(script, "local.saturation", 0.7f);
    script.settle();
    script.move(script.onPhoto(0.9f, 0.9f));
    script.settle();
    save("gradients_radial_" + name);
    script.click(script.middleOf(script.find(".shapes button")));
    script.settle();
    save("gradients_drawing_" + name);
    script.key(SDLK_L);
    application.editor().resetAll();
    script.settle();
}
}
