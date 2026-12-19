#pragma once

#include "Motion.hpp"
#include "Song.hpp"

namespace sylen {
    // Objects that move as one. The mod remembers the settings; the level itself only gets normal
    // triggers, so it works for everyone.
    struct Structure {
        std::string name;
        int group = 0;  // every object of the structure
        int center = 0; // the invisible object in its middle, to turn and grow around
        int tag = 0;    // everything the mod placed for it, so it can be replaced
        int loopA = 0;  // only for movements that go on forever
        int loopB = 0;
        uint32_t seed = 1;
        motion::Settings settings;
    };

    namespace structures {
        std::vector<Structure> load(GJGameLevel* level);
        void save(GJGameLevel* level, std::vector<Structure> const& list);

        matjson::Value toJson(motion::Settings const& settings);
        motion::Settings fromJson(matjson::Value const& json);

        // Makes a structure of the selected objects. It doesn't move until it's applied.
        geode::Result<Structure> make(EditorUI* editor, std::vector<Structure> const& others);

        std::vector<GameObject*> members(LevelEditorLayer* layer, Structure const& structure);
        bool isPlaced(LevelEditorLayer* layer, Structure const& structure);
        cocos2d::CCRect boundsOf(std::vector<GameObject*> const& objects);

        double secondsPer(motion::Unit unit, Tempo const& tempo);

        // Places the triggers, or replaces the ones from last time. Returns a warning, or nothing.
        geode::Result<std::string> apply(EditorUI* editor, Structure& structure, Tempo const& tempo);

        // Takes its triggers and groups away. The objects stay.
        void remove(EditorUI* editor, Structure const& structure);

        struct Preset {
            std::string name;
            motion::Settings settings;
            bool mine = false;
        };
        std::vector<Preset> presets();
        void savePreset(std::string const& name, motion::Settings const& settings);
        void deletePreset(std::string const& name);
    }

    // Shows how structures will move, as outlines. The real objects stay where they are.
    class MotionPreview : public cocos2d::CCNode {
    protected:
        struct Ghost {
            std::vector<std::array<cocos2d::CCPoint, 4>> shapes;
            cocos2d::CCPoint middle;
            motion::Plan plan;
            motion::Settings settings;
            motion::Rolled rolled;
            double wait = 0.0;
        };

        std::vector<Ghost> m_ghosts;
        cocos2d::CCDrawNode* m_draw = nullptr;
        geode::Function<void()> m_done;
        double m_time = -.4;
        double m_end = 0.0;

        void update(float dt) override;

    public:
        static bool play(
            EditorUI* editor, std::vector<Structure> const& list, Tempo const& tempo, float stagger,
            geode::Function<void()> done
        );
    };
}
