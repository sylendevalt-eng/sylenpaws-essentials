#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/TextInput.hpp>

// Small drawing helpers shared by the mod's windows, all made from the game's own textures
namespace sylen::ui {
    using namespace geode::prelude;

    inline constexpr ccColor3B WHITE {255, 255, 255};
    inline constexpr ccColor3B PICKED {90, 255, 255};
    inline constexpr ccColor3B BROWN {130, 64, 33}; // the darker brown the game uses inside its windows

    // A stretched game texture. Small boxes are drawn smaller so the corners stay neat.
    inline NineSlice* box(CCNode* parent, char const* sprite, CCRect area, ccColor3B color, GLubyte opacity, float scale = 1.f) {
        auto node = NineSlice::create(sprite);
        node->setScale(scale);
        node->setContentSize(area.size / scale);
        node->setPosition({area.getMidX(), area.getMidY()});
        node->setColor(color);
        node->setOpacity(opacity);
        parent->addChild(node);
        return node;
    }

    inline CCSprite* icon(char const* frame, float size) {
        auto sprite = CCSprite::createWithSpriteFrameName(frame);
        limitNodeSize(sprite, {size, size}, 1.f, .05f);
        return sprite;
    }

    inline ccColor4F fill(ccColor3B c, float a = 1.f) {
        return {c.r / 255.f, c.g / 255.f, c.b / 255.f, a};
    }

    inline void rect(CCDrawNode* node, float x, float y, float w, float h, ccColor4F color) {
        CCPoint points[] {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
        node->drawPolygon(points, 4, color, 0.f, {0, 0, 0, 0});
    }

    inline CCLabelBMFont* label(
        CCNode* parent, std::string const& text, char const* font, CCPoint pos, float scale,
        ccColor3B color, CCPoint anchor = {0.f, .5f}, float maxWidth = 0.f
    ) {
        auto node = CCLabelBMFont::create(text.c_str(), font);
        node->setAnchorPoint(anchor);
        node->setPosition(pos);
        node->setScale(scale);
        if (maxWidth > 0.f) node->limitLabelWidth(maxWidth, scale, .1f);
        node->setColor(color);
        parent->addChild(node, 2);
        return node;
    }

    inline CCMenu* menuIn(CCNode* parent, CCSize size) {
        auto menu = CCMenu::create();
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0.f, 0.f});
        menu->setPosition({0.f, 0.f});
        menu->setContentSize(size);
        parent->addChild(menu, 3);
        return menu;
    }

    // Shared by the mod's bigger windows
    class Window : public Popup {
    protected:
        // Everything in a window is measured from its bottom left
        CCNode* area() {
            auto node = CCNode::create();
            node->setContentSize(m_size);
            m_mainLayer->addChild(node, 2);
            return node;
        }

        CCMenuItemSpriteExtra* button(CCNode* parent, CCNode* face, CCPoint center, geode::Function<void()> callback) {
            auto item = CCMenuItemExt::createSpriteExtra(face, [cb = std::move(callback)](auto) mutable { cb(); });
            item->setPosition(center);
            menuIn(parent, m_size)->addChild(item);
            return item;
        }

        // A button with a stretched background. The caller adds the rest to the node it gets.
        static CCNode* plate(char const* sprite, float w, float h, float scale = .6f) {
            auto face = CCNode::create();
            face->setContentSize({w, h});
            face->setAnchorPoint({.5f, .5f});
            box(face, sprite, {0.f, 0.f, w, h}, WHITE, 255, scale);
            return face;
        }

        // Buttons that replace themselves have to finish their click first
        template <class T, class F>
        static void later(T* self, F action) {
            Loader::get()->queueInMainThread([self = Ref(self), action = std::move(action)]() mutable {
                if (self->getParent()) action(self.data());
            });
        }

        // Closing can delete the window and the button that's being clicked, so this keeps both
        // alive until the end of the frame
        template <class F>
        void closeThen(F action) {
            this->retain();
            this->autorelease();
            this->onClose(nullptr);
            action();
        }

        // A number box. Text that isn't a number yet is left alone.
        TextInput* numberBox(
            CCNode* parent, CCPoint center, float width, float height, std::string const& value, geode::Function<void(float)> changed
        ) {
            float scale = height / 30.f;
            auto input = TextInput::create(width / scale, "0", "bigFont.fnt");
            input->setScale(scale);
            input->setCommonFilter(CommonFilter::Float);
            input->setMaxCharCount(7);
            input->setString(value);
            input->setPosition(center);
            input->setCallback([changed = std::move(changed)](std::string const& text) mutable {
                if (text.empty()) changed(0.f);
                else if (auto number = numFromString<float>(text); number && std::isfinite(number.unwrap())) changed(number.unwrap());
            });
            parent->addChild(input, 3);
            return input;
        }

        // Text between two arrows
        void stepper(CCNode* parent, CCPoint center, float width, std::string const& text, geode::Function<void(int)> step) {
            auto shared = std::make_shared<geode::Function<void(int)>>(std::move(step));
            button(parent, icon("GJ_arrow_03_001.png", 13.f), {center.x - width / 2.f + 6.f, center.y}, [shared] { (*shared)(-1); });
            label(parent, text, "bigFont.fnt", {center.x, center.y + .5f}, .32f, WHITE, {.5f, .5f}, width - 28.f);
            auto next = icon("GJ_arrow_03_001.png", 13.f);
            next->setFlipX(true);
            button(parent, next, {center.x + width / 2.f - 6.f, center.y}, [shared] { (*shared)(1); });
        }

        void checkBox(CCNode* parent, CCPoint at, char const* text, float width, bool on, geode::Function<void()> callback) {
            button(parent, icon(on ? "GJ_checkOn_001.png" : "GJ_checkOff_001.png", 16.f), at, std::move(callback));
            label(parent, text, "bigFont.fnt", {at.x + 11.f, at.y + .5f}, .32f, WHITE, {0.f, .5f}, width);
        }

        CCMenuItemSpriteExtra* textButton(
            CCNode* parent, char const* text, char const* sprite, CCPoint center, float w, float h, geode::Function<void()> callback
        ) {
            auto face = plate(sprite, w, h, .65f);
            label(face, text, "bigFont.fnt", {w / 2.f, h / 2.f + 1.f}, .38f, WHITE, {.5f, .5f}, w - 10.f);
            return button(parent, face, center, std::move(callback));
        }

        void pageArrows(CCNode* parent, float y, int pages, geode::Function<void(int)> turn) {
            if (pages < 2) return;
            auto shared = std::make_shared<geode::Function<void(int)>>(std::move(turn));
            auto next = icon("GJ_arrow_03_001.png", 18.f);
            next->setFlipX(true);
            button(parent, next, {m_size.width - 6.f, y}, [shared] { (*shared)(1); });
            button(parent, icon("GJ_arrow_03_001.png", 18.f), {6.f, y}, [shared] { (*shared)(-1); });
        }
    };

    // 2.50 -> 2.5, 3.00 -> 3
    inline std::string tidyNumber(float value, int decimals = 2) {
        auto text = fmt::format("{:.{}f}", value, decimals);
        if (text.find('.') != std::string::npos) {
            while (text.ends_with('0')) text.pop_back();
            if (text.ends_with('.')) text.pop_back();
        }
        return text == "-0" ? "0" : text;
    }

    inline int percentOf(float x, float length) {
        return length > 0.f ? static_cast<int>(std::round(std::clamp(x / length, 0.f, 1.f) * 100.f)) : 0;
    }

    // A tiny window that asks for a name
    class NamePopup : public Popup {
    protected:
        TextInput* m_input = nullptr;
        geode::Function<void(std::string)> m_done;

        bool init(std::string const& title, std::string const& start, char const* placeholder, geode::Function<void(std::string)> done) {
            if (!Popup::init(260.f, 118.f)) return false;
            m_done = std::move(done);

            label(m_mainLayer, title, "goldFont.fnt", {130.f, 96.f}, .7f, WHITE, {.5f, .5f}, 210.f);

            m_input = TextInput::create(220.f, placeholder, "bigFont.fnt");
            m_input->setCommonFilter(CommonFilter::Any);
            m_input->setMaxCharCount(20);
            m_input->setString(start);
            m_input->setPosition({130.f, 64.f});
            m_mainLayer->addChild(m_input, 3);

            auto spr = ButtonSprite::create("Save", "goldFont.fnt", "GJ_button_01.png", .8f);
            spr->setScale(.7f);
            auto btn = CCMenuItemExt::createSpriteExtra(spr, [this](auto) { this->finish(); });
            btn->setPosition({130.f, 26.f});
            m_buttonMenu->addChild(btn);
            return true;
        }

        void finish() {
            auto name = string::trim(m_input->getString());
            if (name.empty()) {
                Notification::create("Type a name first", NotificationIcon::Warning)->show();
                return;
            }
            auto done = std::move(m_done);
            this->onClose(nullptr);
            done(name);
        }

    public:
        static NamePopup* create(std::string const& title, std::string const& start, char const* placeholder, geode::Function<void(std::string)> done) {
            auto ret = new NamePopup();
            if (ret->init(title, start, placeholder, std::move(done))) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }
    };
}
