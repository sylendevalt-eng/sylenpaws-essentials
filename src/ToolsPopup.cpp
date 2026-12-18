#include "ToolsPopup.hpp"
#include "EffectsPopup.hpp"
#include "Ui.hpp"

#include <algorithm>

using namespace geode::prelude;

namespace sylen {
    using namespace ui;

    namespace {
        // Everything is measured from the bottom left of the window
        constexpr float W = 380.f, H = 250.f, EDGE = 14.f;
        constexpr float PAD = 36.f, PAD_Y = 214.f, PAD_STEP = 46.f;
        constexpr float MAP_Y = 128.f, MAP_H = 42.f, MAP_W = W - EDGE * 2;
        constexpr float LIST_Y = 14.f, LIST_H = 94.f, ROW = 28.f, CELL = 170.f;
        constexpr int PER_PAGE = 6;

        CCNode* area(CCNode* parent) {
            auto node = CCNode::create();
            node->setContentSize({W, H});
            parent->addChild(node, 2);
            return node;
        }

        std::string withCommas(int number) {
            auto text = std::to_string(number);
            for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3) text.insert(i, ",");
            return text;
        }
    }

    ToolsPopup* ToolsPopup::create(EditorUI* editor) {
        auto ret = new ToolsPopup();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool ToolsPopup::init(EditorUI* editor) {
        if (!Popup::init(W, H)) return false;
        this->setID("tools-popup"_spr);
        m_editor = editor;
        m_load = Load::measure(editor->m_editorLayer);
        m_bookmarks = bookmarks::load(editor->m_editorLayer->m_level);

        m_pads = area(m_mainLayer);

        // Top right: the busiest spot, with a button that takes you there
        float infoX = 128.f, infoW = W - EDGE - infoX;
        box(m_mainLayer, "square02b_001.png", {infoX, 194.f, infoW, 40.f}, BROWN, 255, .6f);
        label(m_mainLayer, "Busiest spot", "goldFont.fnt", {infoX + 9.f, 223.f}, .42f, WHITE);
        label(
            m_mainLayer,
            m_load.most ? fmt::format("{} objects on screen", withCommas(m_load.most)) : "Nothing here yet",
            "bigFont.fnt", {infoX + 9.f, 206.f}, .33f, WHITE, {0.f, .5f}, infoW - 64.f
        );
        if (m_load.most) {
            auto face = ButtonSprite::create("Go", 40, true, "goldFont.fnt", "GJ_button_01.png", 30.f, .8f);
            limitNodeSize(face, {42.f, 26.f}, 1.f, .1f);
            button(m_mainLayer, face, {W - EDGE - 28.f, 214.f}, [this] {
                this->goTo(m_load.mostAt, m_editor->m_editorLayer->m_objectLayer->getScale());
            });
        }

        // The whole level as one strip. Clicking it goes there.
        box(m_mainLayer, "square02b_small.png", {EDGE, MAP_Y, MAP_W, MAP_H}, {0, 0, 0}, 130, .5f);
        m_map = CCDrawNode::create();
        m_mainLayer->addChild(m_map, 2);
        auto touch = CCNode::create();
        touch->setContentSize({MAP_W, MAP_H});
        touch->setAnchorPoint({.5f, .5f});
        button(m_mainLayer, touch, {W / 2.f, MAP_Y + MAP_H / 2.f}, [this] { this->clickMap(); })->m_animationEnabled = false;
        label(
            m_mainLayer, "Click the map to go there. Green is light, red is heavy.", "chatFont.fnt",
            {W / 2.f, 118.f}, .55f, WHITE, {.5f, .5f}, MAP_W
        );

        box(m_mainLayer, "square02b_001.png", {EDGE, LIST_Y, MAP_W, LIST_H}, BROWN, 255);
        m_list = area(m_mainLayer);

        this->rebuildPads();
        this->rebuildList();
        this->redrawMap();
        return true;
    }

    CCMenuItemSpriteExtra* ToolsPopup::button(
        CCNode* parent, CCNode* face, CCPoint center, geode::Function<void()> callback
    ) {
        auto item = CCMenuItemExt::createSpriteExtra(face, [cb = std::move(callback)](auto) mutable { cb(); });
        item->setPosition(center);
        menuIn(parent, {W, H})->addChild(item);
        return item;
    }

    // Buttons that replace themselves have to finish their click first
    void ToolsPopup::later(geode::Function<void(ToolsPopup*)> action) {
        Loader::get()->queueInMainThread([self = Ref(this), action = std::move(action)]() mutable {
            if (self->getParent()) action(self);
        });
    }

    void ToolsPopup::rebuildPads() {
        m_pads->removeAllChildren();
        auto pad = [this](int slot, char const* name, bool on, CCNode* picture, geode::Function<void()> callback) {
            float x = EDGE + PAD / 2.f + slot * PAD_STEP;
            auto face = CCNode::create();
            face->setContentSize({PAD, PAD});
            face->setAnchorPoint({.5f, .5f});
            box(face, on ? "GJ_button_02.png" : "GJ_button_01.png", {0.f, 0.f, PAD, PAD}, WHITE, 255, .9f);
            picture->setPosition({PAD / 2.f, PAD / 2.f + .5f});
            face->addChild(picture, 2);
            button(m_pads, face, {x, PAD_Y}, std::move(callback));
            label(m_pads, name, "bigFont.fnt", {x, PAD_Y - 27.f}, .3f, on ? PICKED : WHITE, {.5f, .5f}, PAD_STEP - 2.f);
        };

        pad(0, "Effects", false, icon(kindIcon(Kind::Shake), 25.f), [this] {
            auto editor = m_editor;
            Ref<ToolsPopup> keep = this;
            this->onClose(nullptr);
            if (auto popup = EffectsPopup::create(editor)) popup->show();
        });

        // A little piece of the map itself
        auto bars = CCDrawNode::create();
        bars->setContentSize({24.f, 20.f});
        bars->setAnchorPoint({.5f, .5f});
        float heights[] {6.f, 11.f, 20.f, 14.f};
        float heats[] {.2f, .5f, 1.f, .75f};
        for (int i = 0; i < 4; i++) {
            auto color = heatColor(heats[i]);
            color.a = 1.f;
            rect(bars, i * 6.f, -.5f, 5.5f, heights[i] + 1.f, {0.f, 0.f, 0.f, 1.f});
            rect(bars, i * 6.f + .5f, 0.f, 4.5f, heights[i], color);
        }
        pad(1, "Lag map", BarOverlay::lagMapOn(), bars, [this] {
            bool on = !BarOverlay::lagMapOn();
            Mod::get()->setSavedValue("lag-map", on);
            if (auto overlay = BarOverlay::get()) overlay->refresh();
            Notification::create(
                on ? "Lag map shown on the bar at the top" : "Lag map hidden", NotificationIcon::None, 1.f
            )->show();
            this->later([](ToolsPopup* self) { self->rebuildPads(); });
        });
    }

    void ToolsPopup::redrawMap() {
        m_map->clear();
        auto screen = CCDirector::get()->getWinSize();
        float length = std::max(m_load.length, screen.width);
        float inner = MAP_W - 8.f, left = EDGE + 4.f, bottom = MAP_Y + 4.f, high = MAP_H - 8.f;

        // Taller and redder where more objects are on screen
        constexpr int PIECES = 172;
        for (int i = 0; i < PIECES; i++) {
            float from = length * i / PIECES, to = length * (i + 1) / PIECES, heat = 0.f;
            for (float at = from; at < to + Load::STEP; at += Load::STEP) {
                heat = std::max(heat, m_load.heat(std::min(at, to) - screen.width / 2.f));
            }
            if (heat <= 0.f) continue;
            auto color = heatColor(heat);
            color.a = std::max(color.a, .6f);
            rect(m_map, left + inner * i / PIECES, bottom, inner / PIECES + .1f, std::max(1.f, high * .8f * std::min(heat, 1.f)), color);
        }

        auto place = [&](float x) { return left + inner * std::clamp(x / length, 0.f, 1.f); };
        auto here = bookmarks::here(m_editor, "");
        rect(m_map, place(here.x) - .5f, bottom, 1.f, high, {1.f, 1.f, 1.f, .9f});
        for (auto const& mark : m_bookmarks) {
            float x = place(mark.x);
            CCPoint flag[] {{x, bottom + high}, {x + 7.f, bottom + high - 3.f}, {x, bottom + high - 6.f}};
            rect(m_map, x - .5f, bottom, 1.f, high, {.35f, 1.f, 1.f, 1.f});
            m_map->drawPolygon(flag, 3, {.35f, 1.f, 1.f, 1.f}, 0.f, {0.f, 0.f, 0.f, 0.f});
        }
    }

    void ToolsPopup::clickMap() {
        float length = std::max(m_load.length, CCDirector::get()->getWinSize().width);
        float x = m_mainLayer->convertToNodeSpace(getMousePos()).x;
        float part = std::clamp((x - EDGE - 4.f) / (MAP_W - 8.f), 0.f, 1.f);
        auto here = bookmarks::here(m_editor, "");
        this->goTo({part * length, here.y}, here.zoom);
    }

    void ToolsPopup::goTo(CCPoint center, float zoom) {
        auto editor = m_editor;
        Ref<ToolsPopup> keep = this;
        this->onClose(nullptr);
        moveCamera(editor, center, zoom);
    }

    void ToolsPopup::rebuildList() {
        m_list->removeAllChildren();

        // The last cell is always the one that adds a new bookmark
        int total = static_cast<int>(m_bookmarks.size()) + 1;
        int pages = (total + PER_PAGE - 1) / PER_PAGE;
        m_page = std::clamp(m_page, 0, pages - 1);

        for (int slot = 0; slot < PER_PAGE; slot++) {
            int index = m_page * PER_PAGE + slot;
            if (index >= total) break;
            float x = EDGE + 6.f + (slot % 2) * CELL;
            float y = LIST_Y + LIST_H - 19.f - (slot / 2) * ROW;

            bool add = index == total - 1;
            float wide = add ? CELL - 4.f : CELL - 44.f;
            auto face = CCNode::create();
            face->setContentSize({wide, 24.f});
            face->setAnchorPoint({.5f, .5f});
            box(face, add ? "GJ_button_05.png" : "GJ_button_04.png", {0.f, 0.f, wide, 24.f}, WHITE, 255, .6f);

            if (add) {
                auto plus = icon("GJ_plus3Btn_001.png", 12.f);
                plus->setPosition({14.f, 12.f});
                face->addChild(plus, 2);
                label(face, "Add bookmark here", "bigFont.fnt", {26.f, 13.f}, .35f, WHITE, {0.f, .5f}, wide - 34.f);
                button(m_list, face, {x + wide / 2.f, y}, [this] { this->addBookmark(); });
                continue;
            }

            auto const& mark = m_bookmarks[index];
            float part = m_load.length > 0.f ? std::clamp(mark.x / m_load.length, 0.f, 1.f) : 0.f;
            label(face, mark.name, "bigFont.fnt", {8.f, 13.f}, .35f, WHITE, {0.f, .5f}, wide - 42.f);
            label(
                face, fmt::format("{}%", static_cast<int>(std::round(part * 100.f))), "bigFont.fnt",
                {wide - 7.f, 13.f}, .28f, PICKED, {1.f, .5f}
            );
            button(m_list, face, {x + wide / 2.f, y}, [this, mark] { this->goTo({mark.x, mark.y}, mark.zoom); });

            size_t which = index;
            button(m_list, icon("GJ_chatBtn_001.png", 16.f), {x + wide + 11.f, y}, [this, which] { this->rename(which); });
            button(m_list, icon("GJ_trashBtn_001.png", 16.f), {x + wide + 30.f, y}, [this, which] { this->remove(which); });
        }

        if (pages > 1) {
            auto turn = [this, pages](int by) {
                this->later([pages, by](ToolsPopup* self) {
                    self->m_page = (self->m_page + by + pages) % pages;
                    self->rebuildList();
                });
            };
            float y = LIST_Y + LIST_H / 2.f;
            auto next = icon("GJ_arrow_03_001.png", 18.f);
            next->setFlipX(true);
            button(m_list, next, {W - 6.f, y}, [turn] { turn(1); });
            button(m_list, icon("GJ_arrow_03_001.png", 18.f), {6.f, y}, [turn] { turn(-1); });
        }
    }

    void ToolsPopup::changed() {
        std::ranges::stable_sort(m_bookmarks, {}, &Bookmark::x);
        bookmarks::save(m_editor->m_editorLayer->m_level, m_bookmarks);
        this->rebuildList();
        this->redrawMap();
    }

    void ToolsPopup::addBookmark() {
        auto popup = NamePopup::create(
            "Name this spot", bookmarks::freeName(m_bookmarks), "Bookmark name",
            [self = Ref(this)](std::string name) {
                self->m_bookmarks.push_back(bookmarks::here(self->m_editor, name));
                self->changed();
            }
        );
        if (popup) popup->show();
    }

    void ToolsPopup::rename(size_t index) {
        if (index >= m_bookmarks.size()) return;
        auto popup = NamePopup::create(
            "Rename bookmark", m_bookmarks[index].name, "Bookmark name",
            [self = Ref(this), index](std::string name) {
                if (index >= self->m_bookmarks.size()) return;
                self->m_bookmarks[index].name = name;
                self->changed();
            }
        );
        if (popup) popup->show();
    }

    void ToolsPopup::remove(size_t index) {
        if (index >= m_bookmarks.size()) return;
        createQuickPopup(
            "Delete bookmark", fmt::format("Delete <cy>{}</c>?", m_bookmarks[index].name), "Cancel", "Delete",
            [self = Ref(this), index](auto, bool confirmed) {
                if (!confirmed || index >= self->m_bookmarks.size()) return;
                self->m_bookmarks.erase(self->m_bookmarks.begin() + index);
                self->changed();
            }
        );
    }
}
