#pragma once

#include <Geode/Geode.hpp>

namespace sylen {
    // The floor and ceiling lines of ship, ball, UFO, wave, spider and swing portals, drawn again
    // above the level so objects can't hide them. Same color, size and rules as the game's own.
    class PortalLines : public cocos2d::CCNode {
    protected:
        EditorUI* m_editor = nullptr;
        bool init(EditorUI* editor);

    public:
        static PortalLines* create(EditorUI* editor);
        void draw() override;
    };

    namespace portals {
        // Where the floor and ceiling of a portal at this height are, like the game works it out
        inline std::pair<float, float> limits(float y, float height) {
            float bottom = std::max(90.f, std::floor((y - height * .5f) / 30.f) * 30.f);
            return {bottom, bottom + height};
        }
    }
}
