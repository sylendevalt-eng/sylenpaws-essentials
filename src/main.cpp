#include "EffectsPopup.hpp"

#include <Geode/modify/EditorUI.hpp>

using namespace geode::prelude;

class $modify(EssentialsEditorUI, EditorUI) {
    struct Fields {
        Ref<CCMenuItemSpriteExtra> m_effectsButton;
    };

    static void onModify(auto& self) {
        // Run after Node IDs has named the editor's menus
        if (auto res = self.setHookPriorityAfterPost("EditorUI::init", "geode.node-ids"); !res) {
            log::warn("Couldn't set button order: {}", res.unwrapErr());
        }
    }

    bool init(LevelEditorLayer* layer) {
        if (!EditorUI::init(layer)) return false;

        // The icon is an effect on a timeline: three bars starting on different beats
        auto face = CCNode::create();
        face->setContentSize({30.f, 30.f});
        face->setAnchorPoint({.5f, .5f});
        if (auto back = CCSprite::create("GJ_button_04.png")) {
            back->setScale(30.f / back->getContentWidth());
            back->setPosition({15.f, 15.f});
            face->addChild(back);
        }
        auto bar = [&](float x, float y, float w, sylen::Kind kind) {
            auto c = sylen::kindColor(kind);
            auto shape = CCLayerColor::create({c.r, c.g, c.b, 255}, w, 4.f);
            shape->setPosition({x, y});
            face->addChild(shape, 2);
        };
        bar(6.f, 19.f, 12.f, sylen::Kind::Shake);
        bar(10.f, 13.f, 14.f, sylen::Kind::Zoom);
        bar(6.f, 7.f, 8.f, sylen::Kind::Pulse);

        auto button = CCMenuItemExt::createSpriteExtra(face, [this](auto) {
            if (auto popup = sylen::EffectsPopup::create(this)) popup->show();
        });
        button->setID("effects-button"_spr);
        m_fields->m_effectsButton = button;

        auto row = this->getChildByID("undo-menu");
        bool custom = Mod::get()->getSettingValue<std::string>("button-spot") == "Custom";
        if (row && !custom) {
            row->addChild(button);
            row->updateLayout();
        }
        else {
            auto win = CCDirector::get()->getWinSize();
            auto menu = CCMenu::create();
            menu->setID("effects-menu"_spr);
            menu->setPosition({0.f, 0.f});
            button->setPosition({
                win.width * Mod::get()->getSettingValue<int64_t>("button-x") / 100.f,
                win.height * Mod::get()->getSettingValue<int64_t>("button-y") / 100.f
            });
            menu->addChild(button);
            this->addChild(menu, 10);
        }
        return true;
    }

    void showUI(bool show) {
        EditorUI::showUI(show);
        if (auto button = m_fields->m_effectsButton) button->setVisible(show);
    }
};
