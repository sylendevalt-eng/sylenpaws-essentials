#include "PortalLines.hpp"

using namespace geode::prelude;

namespace sylen {
    PortalLines* PortalLines::create(EditorUI* editor) {
        auto ret = new PortalLines();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool PortalLines::init(EditorUI* editor) {
        if (!CCNode::init()) return false;
        m_editor = editor;
        this->setID("portal-lines"_spr);
        return true;
    }

    void PortalLines::draw() {
        if (!Mod::get()->getSettingValue<bool>("portal-lines-on-top")) return;
        auto layer = m_editor->m_editorLayer;
        // The game leaves them out while playtesting
        if (!layer || layer->m_playbackMode == PlaybackMode::Playing) return;
        auto grid = layer->m_drawGridLayer;
        if (!grid || !grid->isVisible() || !grid->m_guideObjects || !grid->m_guideObjects->count()) return;

        auto gm = GameManager::get();
        // Editor options that hide these lines unless the portal is selected
        bool skipHidden = gm->getGameVariable("0121"), skipDetail = gm->getGameVariable("0209");
        auto objects = layer->m_objectLayer;
        auto screen = CCDirector::get()->getWinSize();
        auto toLevel = [&](CCPoint at) { return objects->convertToNodeSpace(at); };
        auto toHere = [&](float x, float y) { return this->convertToNodeSpace(objects->convertToWorldSpace({x, y})); };
        float left = std::min(toLevel({0.f, 0.f}).x, toLevel({screen.width, 0.f}).x);
        float right = std::max(toLevel({0.f, 0.f}).x, toLevel({screen.width, 0.f}).x);
        float low = std::min(toLevel({0.f, 0.f}).y, toLevel({0.f, screen.height}).y);
        float high = std::max(toLevel({0.f, 0.f}).y, toLevel({0.f, screen.height}).y);

        ccDrawColor4B(0, 255, 255, 255);
        glLineWidth(2.f);
        for (auto object : CCArrayExt<GameObject*>(grid->m_guideObjects)) {
            if (!object) continue;
            bool hidden = (skipHidden && object->m_isHide) || (skipDetail && object->m_isHighDetail);
            if (hidden && !object->m_isSelected) continue;
            auto type = object->getType();
            float height = type == GameObjectType::BallPortal ? 240.f : type == GameObjectType::SpiderPortal ? 270.f : 300.f;
            auto [bottom, top] = portals::limits(object->getPositionY(), height);
            for (float y : {bottom, top}) {
                if (y < low || y > high) continue;
                ccDrawLine(toHere(left, y), toHere(right, y));
            }
        }
        glLineWidth(1.f);
    }
}
