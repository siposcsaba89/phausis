#include <dev/gallery_tour.h>

#include <algorithm>
#include <format>
#include <app/large_view.h>
#include <app/side_by_side_view.h>
#include <dev/fingers.h>

namespace desktop::dev
{
namespace
{
class GalleryTour
{
public:
    GalleryTour(Application & application, Script & script, Report & report, std::filesystem::path folder, std::string direction, float dp) :
        m_application(application), m_script(script), m_fingers(script), m_report(report), m_folder(std::move(folder)),
        m_direction(std::move(direction)), m_dp(dp)
    {
    }

    void run()
    {
        m_script.wheel(100.0f, m_script.middleOf(m_script.find("#gallery")));
        save("11_gallery");
        useFolders();
        useMenus();
        gallery().group({true, std::chrono::seconds(2)});
        useBurst();
        gallery().group({false, std::chrono::seconds(2)});
        choose();
        useLarge();
        useEditor();
    }
private:
    Gallery & gallery() { return m_application.gallery(); }

    void check(const std::string & what, bool is_right) { m_report.check(m_direction + ", " + what, is_right); }

    void save(const std::string & name)
    {
        m_script.settle();
        m_script.runFor(250);
        m_script.settle();
        m_script.savePicture(m_folder / (name + "_" + m_direction + ".jpg"));
    }

    void back()
    {
        m_script.key(SDLK_AC_BACK);
        m_script.settle();
    }

    void tap(const std::string & selector)
    {
        Rml::ElementList found;
        m_application.ui().document().QuerySelectorAll(found, selector);
        const auto element = std::ranges::find_if(found, [](Rml::Element * one) { return one->IsVisible(true); });
        if (element == found.end())
            return check("there is " + selector, false);
        tap(m_script.middleOf(*element));
    }

    void tap(model::Point point)
    {
        m_script.runFor(550); // not a double tap
        m_fingers.tap(point);
        m_script.settle();
    }

    model::Point onPhoto(int photo)
    {
        m_script.settle();
        Rml::Element * element = m_application.ui().gallery().elementOf(photo);
        if (!element)
            check("photo " + std::to_string(photo) + " is visible", false);
        return element ? m_script.middleOf(element) : model::Point();
    }

    void hold(model::Point point)
    {
        m_fingers.down(FIRST, point);
        m_script.runFor(650);
        m_fingers.up(FIRST, point);
        m_script.settle();
    }

    int entry(size_t position) { return gallery().entries()[position]; }

    void useFolders()
    {
        tap("#folders-button");
        save("20_folders");
        check("the folders slide in", m_application.explorer().isShown());
        Rml::ElementList rows;
        m_script.find("#tree")->QuerySelectorAll(rows, ".folder.can-open");
        if (!rows.empty())
            tap(m_script.middleOf(rows.back()->QuerySelector(".arrow")));
        save("20_folders_open");
        back();
        check("back closes the folders", !m_application.explorer().isShown() && !m_script.find("#folders")->IsVisible(true));
    }

    void useMenus()
    {
        tap("#view-button");
        save("21_view");
        back();
        check("back closes the view menu", !m_script.find("#help")->IsVisible());
        tap("#gallery-more");
        save("22_more");
        back();
        check("back closes a menu", !m_application.dialogs().isMenu());
        tap(".gallery-bar icon[name=\"search\"]");
        m_script.type("020");
        save("23_search");
        check("the search finds photos", gallery().entries().size() < gallery().count() && !gallery().entries().empty());
        back();
        check("back ends the search", gallery().searchText().empty());
    }

    void useBurst()
    {
        const auto closed = std::ranges::find_if(gallery().entries(), [&](int photo) { return gallery().groupOf(photo); });
        if (closed == gallery().entries().end())
            return check("there is a burst", false);
        const int photo = *closed;
        gallery().visit(photo);
        m_application.ui().gallery().showCursor();
        tap(onPhoto(photo));
        save("24_burst");
        check("a tap opens a burst", gallery().groupOf(photo)->is_open && !m_application.large().isOpen());
        tap(".burst .beside");
        check("a burst side by side", m_application.sideBySide().isOpen());
        save("25_beside");
        const std::vector<int> shown(m_application.sideBySide().photos().shown().begin(), m_application.sideBySide().photos().shown().end());
        Rml::ElementList places;
        m_script.find("#beside-photos")->QuerySelectorAll(places, ".place.used");
        tap(m_script.middleOf(places[1]->QuerySelector(".pick")));
        check("each photo has its own marks", gallery().photos()[size_t(shown[1])].mark.flag == core::Flag::Picked &&
            gallery().photos()[size_t(shown[0])].mark.flag == core::Flag::None);
        tap("#beside-top icon[name=\"undo\"]");
        check("undo of the mark", gallery().photos()[size_t(shown[1])].mark.flag == core::Flag::None);
        tap(m_script.middleOf(places[1]->QuerySelector(".after")));
        check("each photo has its own arrows", m_application.sideBySide().photos().shown()[1] != shown[1] &&
            m_application.sideBySide().photos().shown()[0] == shown[0]);
        back();
        check("back from two photos", !m_application.sideBySide().isOpen() && m_application.isInGallery());
        m_script.wheel(100.0f, m_script.middleOf(m_script.find("#gallery")));
        m_script.settle();
        gallery().toggleGroup(photo);
    }

    void choose()
    {
        m_script.wheel(100.0f, m_script.middleOf(m_script.find("#gallery")));
        m_script.settle();
        Rml::ElementList buttons;
        m_application.ui().document().QuerySelectorAll(buttons, ".notice button");
        if (std::ranges::any_of(buttons, [](Rml::Element * button) { return button->IsVisible(true); }))
            tap(".notice button");
        tap(".gallery-bar icon[name=\"select\"]");
        check("the button begins with no photo", m_application.touchGallery().isChoosing() && gallery().selectedCount() == 0);
        save("26_nothing_chosen");
        back();
        check("back ends choosing", !m_application.touchGallery().isChoosing());
        hold(onPhoto(entry(0)));
        check("a long press begins with the photo", m_application.touchGallery().isChoosing() && gallery().selectedCount() == 1);
        tap(onPhoto(entry(1)));
        check("a tap adds one", gallery().selectedCount() == 2);
        hold(onPhoto(entry(3)));
        check("a long press adds all between", gallery().selectedCount() == 4);
        tap(".day-heading.chosen .circle");
        const size_t count = gallery().selectedCount();
        check("the circle of a day takes its photos away", count < 4);
        tap(onPhoto(entry(2)));
        save("27_chosen");
        tap(".named.more");
        save("28_chosen_more");
        back();
        const std::vector<int> chosen = gallery().selection();
        tap(".named icon[name=\"side_by_side\"]");
        check("the chosen photos side by side", m_application.sideBySide().isOpen());
        back();
        check("they are still chosen after that", m_application.touchGallery().isChoosing() && gallery().selection() == chosen);
        back();
        check("nothing is chosen after choosing", gallery().selectedCount() == 0 && m_application.isInGallery());
    }

    void swipe(float right, const std::string & selector = "#large-photo")
    {
        const model::Point from = m_script.middleOf(m_script.find(selector));
        m_fingers.down(FIRST, from);
        m_fingers.move(FIRST, from, {from.x + right * m_dp, from.y});
        m_fingers.up(FIRST, {from.x + right * m_dp, from.y});
        m_script.settle();
    }

    void useLarge()
    {
        const int first = entry(1), second = entry(2);
        tap(onPhoto(first));
        check("a tap opens the large view", m_application.large().isOpen() && gallery().current() == first);
        save("13_large");
        swipe(-200.0f);
        check("a swipe to the next photo", gallery().current() == second);
        swipe(200.0f);
        check("a swipe back", gallery().current() == first);
        const float cell = m_script.find("#filmstrip .film-cell")->GetOffsetWidth() / m_dp;
        const auto isInMiddle = [&](int photo) {
            Rml::Element * const element = m_application.large().filmstrip().elementOf(photo);
            return element && std::abs(m_script.middleOf(element).x - m_script.middleOf(m_script.find("#filmstrip")).x) <= 1.0f;
        };
        const int last = gallery().entries().back();
        swipe(40.0f * cell, "#filmstrip");
        const bool is_at_start = isInMiddle(gallery().entries().front());
        swipe(-40.0f * cell, "#filmstrip");
        check("the filmstrip scrolls to both ends, and the large photo stays", is_at_start && isInMiddle(last) && gallery().current() == first);
        tap("#filmstrip");
        check("a tap in the scrolled filmstrip shows that photo", gallery().current() == last && isInMiddle(last));
        const auto heightOf = [&] { return m_script.find("#filmstrip")->GetOffsetHeight() / m_dp; };
        const float height = heightOf();
        if (m_direction == "upright")
        {
            const auto top = [&](const char * name) { return m_script.find(name)->GetAbsoluteOffset(Rml::BoxArea::Border).y; };
            const auto bottom = [&](const char * name) { return top(name) + m_script.find(name)->GetOffsetHeight(); };
            const float room = m_script.find("#large-photo")->GetOffsetHeight() - m_script.find("#large-photo")->GetOffsetWidth() / 1.5f;
            const float below = bottom("#large") - bottom("#large .marks-row"), place = top("#filmstrip");
            check(std::format("a usual photo has the same room above and below as the marks: {:.0f}, {:.0f}", room * 0.5f, below),
                below > 10.0f * m_dp && std::abs(room * 0.5f - below) <= 3.0f);
            bool stays = true;
            for (const int photo : gallery().entries())
            {
                gallery().select(photo);
                m_script.settle();
                save("13_photo_" + std::to_string(photo));
                stays &= top("#filmstrip") == place;
            }
            check("the filmstrip and the marks stay in their place for each photo", stays);
        }
        const auto slide = [&](float share) {
            Rml::Element * const slider = m_script.find(".film-size .range");
            const model::Point from = m_script.middleOf(slider), to{from.x + (share - 0.5f) * slider->GetOffsetWidth(), from.y};
            m_fingers.down(FIRST, from);
            m_fingers.move(FIRST, from, to);
            m_fingers.up(FIRST, to);
            m_script.settle();
        };
        slide(0.9f);
        const float largest = heightOf();
        save("13_large_strip");
        Rml::ElementList stars;
        m_application.ui().document().QuerySelectorAll(stars, "#large .star-key");
        const float line = m_script.find("#large .line-below")->GetAbsoluteOffset(Rml::BoxArea::Border).y;
        const bool is_free = std::ranges::none_of(stars, [&](Rml::Element * star) {
            return star->IsVisible(true) && star->GetAbsoluteOffset(Rml::BoxArea::Border).y + star->GetOffsetHeight() > line + 1.0f;
        });
        slide(0.05f);
        check(std::format("the slider changes the height of the filmstrip: {:.0f}, {:.0f}, {:.0f}", height, largest, heightOf()),
            largest > height + 60.0f && heightOf() < height);
        if (m_direction == "sideways")
            check("a high filmstrip covers no star", is_free);
        gallery().select(first);
        m_script.settle();
        tap("#large-photo");
        check("one tap does not zoom", m_application.large().view().isFit());
        m_script.runFor(550);
        const model::Point middle = m_script.middleOf(m_script.find("#large-photo"));
        m_fingers.tap(middle);
        m_fingers.tap(middle);
        m_script.settle();
        check("a double tap zooms", !m_application.large().view().isFit());
        save("13_zoomed");
        swipe(-200.0f);
        check("no swipe while it is zoomed", gallery().current() == first);
        tap("#large .key.on icon[name=\"whole_photo\"]");
        const core::Mark before = gallery().photos()[size_t(first)].mark;
        tap(".mark-key icon[name=\"flag\"]");
        m_script.savePicture(m_folder / ("14_marked_" + m_direction + ".jpg"));
        check("the next photo comes after a mark", gallery().current() == second &&
            gallery().photos()[size_t(first)].mark.flag == core::Flag::Picked && m_script.find(".marked")->IsVisible());
        tap(".marked .key");
        check("undo leads back to it", gallery().current() == first && gallery().photos()[size_t(first)].mark == before);
        Rml::ElementList flags;
        m_script.find("#large")->QuerySelectorAll(flags, ".mark-key icon[name=\"flag\"]");
        m_script.runFor(550);
        const model::Point flag = m_script.middleOf(*std::ranges::find_if(flags, [](Rml::Element * one) { return one->IsVisible(true); }));
        for (int i = 0; i < 2; ++i)
        {
            m_fingers.down(FIRST, flag);
            m_fingers.up(FIRST, flag);
        }
        m_script.settle();
        check("a double tap marks one photo", gallery().current() == second &&
            gallery().photos()[size_t(second)].mark.flag == core::Flag::None);
        tap(".marked .key");
        tap(".star-key:last-child");
        m_script.runFor(3700);
        m_script.settle();
        check("the message goes away", !m_script.find(".marked")->IsVisible());
        tap("#large icon[name=\"undo\"]");
        check("the undo button stays", gallery().photos()[size_t(first)].mark == before);
        tap("#large icon[name=\"more\"]");
        save("15_large_more");
        back();
        m_application.explorer().toggleInfo();
        save("16_info");
        back();
        check("back closes the info", !m_application.explorer().isInfoShown() && m_application.large().isOpen());
    }

    void useEditor()
    {
        if (m_direction == "sideways")
        {
            m_application.shared().actions.run("show_editor");
            check("the photo is still opening", m_application.isInGallery());
            back();
            m_script.rest();
            check("back while the photo opens leads to the gallery", m_application.isInGallery() && !m_application.large().isOpen());
            tap(onPhoto(entry(2)));
        }
        tap("#large icon[name=\"edit\"]");
        m_script.waitUntil([&] { return !m_application.isInGallery(); });
        m_script.rest();
        back();
        check("back from the editor to the large view", m_application.isInGallery() && m_application.large().isOpen());
        back();
        check("back to the gallery", !m_application.large().isOpen());
    }

    Application & m_application;
    Script & m_script;
    Fingers m_fingers;
    Report & m_report;
    std::filesystem::path m_folder;
    std::string m_direction;
    float m_dp;
};
}

void tourGallery(Application & application, Script & script, Report & report, const std::filesystem::path & folder,
    const std::string & direction, float dp)
{
    GalleryTour(application, script, report, folder, direction, dp).run();
}
}
