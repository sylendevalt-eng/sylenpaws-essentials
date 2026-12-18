#pragma once

#include <Geode/Geode.hpp>
#include <map>
#include <string>
#include <vector>

namespace sylen {
    // What a trigger does. Used for its colour and name on the timeline.
    enum class Kind { Flash, Shake, Zoom, Pulse, Glitch, Fade, Move, Other };

    cocos2d::ccColor3B kindColor(Kind kind);
    char const* kindIcon(Kind kind); // the game's own trigger icon
    Kind kindForObject(int objectID);

    // One trigger in an effect. Times are in beats from the start of the effect.
    struct Step {
        Kind kind = Kind::Other;
        int objectID = 0;
        float beat = 0.f;
        float length = 0.f;            // how long it lasts, in beats (0 = instant)
        std::map<int, std::string> props;
        bool earlySetup = false;       // placed a few seconds early, off screen
        bool targetsSelection = false; // its target group is the selected objects
    };

    enum class ParamType { Number, Whole, Color, Toggle };

    struct Param {
        std::string id;
        std::string name;
        ParamType type = ParamType::Number;
        float min = 0.f;
        float max = 1.f;
        float def = 0.f;
        cocos2d::ccColor3B defColor = {255, 255, 255};
    };

    struct Values {
        std::map<std::string, float> numbers;
        std::map<std::string, cocos2d::ccColor3B> colors;

        float num(std::string const& id) const;
        bool on(std::string const& id) const { return num(id) > .5f; }
        cocos2d::ccColor3B color(std::string const& id) const;
    };

    using BuildFunc = std::vector<Step> (*)(Values const&);

    struct BuiltIn {
        std::string id;
        std::string name;
        std::string hint;
        Kind kind;
        bool needsSelection;
        std::vector<Param> params;
        BuildFunc build;
    };

    std::vector<BuiltIn> const& builtIns();
    BuiltIn const* findBuiltIn(std::string const& id);

    // A preset made by the user: either saved objects, or a built-in effect
    // with its own settings.
    struct UserPreset {
        struct Obj {
            std::string data;      // the object as the game saves it
            bool trigger = false;
            float beat = 0.f;      // triggers: beats after the first trigger
            float length = 0.f;    // triggers: length in beats, for the timeline
            float dx = 0.f;        // other objects: distance from the start
            float dy = 0.f;
            int objectID = 0;
        };

        std::string name;
        std::string base;          // id of a built-in, or empty for saved objects
        Values values;
        float bpm = 120.f;
        std::vector<int> groups;   // groups that belong to the saved objects
        std::vector<Obj> objects;

        matjson::Value toJson() const;
        static UserPreset fromJson(matjson::Value const& json);
    };

    std::vector<UserPreset> loadUserPresets();
    void saveUserPresets(std::vector<UserPreset> const& presets);

    matjson::Value valuesToJson(Values const& values);
    Values valuesFromJson(matjson::Value const& json);
    Values defaultsFor(std::vector<Param> const& params);

    std::vector<Param> const& userPresetParams();
}
