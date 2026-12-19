#include "Presets.hpp"

using namespace geode::prelude;

namespace sylen {
    namespace {
        // Trigger object IDs
        constexpr int MOVE = 901, PULSE = 1006, ALPHA = 1007, SHAKE = 1520, ZOOM = 1913;
        constexpr int GLITCH = 2909, EDIT_COLOR = 2923;

        // Easing numbers the game uses
        constexpr int EASE_IN_OUT = 1, EASE_IN = 2, EASE_OUT = 3;

        std::string f(float v) {
            return fmt::format("{:.4f}", v);
        }

        Step ease(Step step, int type, float rate = 2.f) {
            step.props[30] = std::to_string(type);
            step.props[85] = f(rate);
            return step;
        }

        // Screen colour. c = how much of the picture stays (1 = all of it),
        // and the colour is added on top.
        Step screenColor(Kind kind, float beat, float length, float c, ccColor3B color, float amount) {
            return {
                .kind = kind, .objectID = EDIT_COLOR, .beat = beat, .length = length,
                .props = {
                    {176, f(c)}, {191, f(c)}, {175, f(c)},
                    {179, f(color.r / 255.f * amount)},
                    {180, f(color.g / 255.f * amount)},
                    {189, f(color.b / 255.f * amount)},
                }
            };
        }

        Step zoom(float beat, float length, float amount) {
            return {
                .kind = Kind::Zoom, .objectID = ZOOM, .beat = beat, .length = length,
                .props = {{371, f(amount)}}
            };
        }

        Step shake(float beat, float length, float strength) {
            return {
                .kind = Kind::Shake, .objectID = SHAKE, .beat = beat, .length = length,
                .props = {{75, f(strength)}, {84, "0"}}
            };
        }

        Step glitch(float beat, float length, float strength, float slice, float offset) {
            return {
                .kind = Kind::Glitch, .objectID = GLITCH, .beat = beat, .length = length,
                .props = {
                    {176, f(strength)}, {175, f(1.f)}, {179, f(slice)},
                    {191, f(offset)}, {181, f(offset / 2.f)}, {182, f(offset / 2.f)},
                }
            };
        }

        Step alpha(float beat, float length, float opacity) {
            return {
                .kind = Kind::Fade, .objectID = ALPHA, .beat = beat, .length = length,
                .props = {{35, f(opacity)}}, .targetsSelection = true
            };
        }

        // Distances are in blocks. The move trigger shows 10 per block, but saves 30.
        Step move(float beat, float length, float x, float y) {
            return {
                .kind = Kind::Move, .objectID = MOVE, .beat = beat, .length = length,
                .props = {{28, f(x * 30.f)}, {29, f(y * 30.f)}}, .targetsSelection = true
            };
        }

        // Small gap so "jump to" and "fade back" never land on the same spot.
        constexpr float GAP = 1.f / 16.f;

        std::vector<Step> buildDropHit(Values const& v) {
            std::vector<Step> out;
            float length = v.num("length");
            if (v.num("flash") > 0.f) {
                out.push_back(screenColor(Kind::Flash, 0.f, 0.f, 1.f, v.color("color"), v.num("flash")));
                out.push_back(ease(screenColor(Kind::Flash, GAP, length, 1.f, {0, 0, 0}, 0.f), EASE_OUT));
            }
            if (v.num("shake") > 0.f) {
                out.push_back(shake(0.f, length, v.num("shake")));
            }
            if (v.num("zoom") > 0.f) {
                out.push_back(zoom(0.f, 0.f, 1.f + v.num("zoom")));
                out.push_back(ease(zoom(GAP, length, 1.f), EASE_OUT));
            }
            return out;
        }

        std::vector<Step> buildBeatPulse(Values const& v) {
            std::vector<Step> out;
            auto color = v.color("color");
            int count = std::max(1, static_cast<int>(std::round(v.num("count"))));
            float every = v.num("every");
            float length = v.num("length");
            for (int i = 0; i < count; i++) {
                out.push_back({
                    .kind = Kind::Pulse, .objectID = PULSE, .beat = i * every, .length = length,
                    .props = {
                        {7, std::to_string(color.r)}, {8, std::to_string(color.g)}, {9, std::to_string(color.b)},
                        {48, "0"}, {52, "0"},
                        {51, std::to_string(static_cast<int>(std::round(v.num("channel"))))},
                    }
                });
            }
            return out;
        }

        std::vector<Step> buildFadeOut(Values const& v) {
            float out = v.num("out"), hold = v.num("hold"), in = v.num("in");
            std::vector<Step> steps {
                ease(screenColor(Kind::Flash, 0.f, out, 0.f, v.color("color"), 1.f), EASE_IN_OUT),
            };
            if (v.on("back")) {
                steps.push_back(ease(
                    screenColor(Kind::Flash, out + std::max(hold, GAP), in, 1.f, {0, 0, 0}, 0.f), EASE_IN_OUT
                ));
            }
            return steps;
        }

        std::vector<Step> buildGlitch(Values const& v) {
            float length = v.num("length");
            std::vector<Step> out {
                glitch(0.f, 0.f, v.num("strength"), v.num("slice"), v.num("offset")),
                glitch(length, 0.f, 0.f, v.num("slice"), v.num("offset")),
            };
            // Draw the first one as long as the effect really lasts
            out[0].props[10] = "0";
            out[0].length = length;
            if (v.num("shake") > 0.f) {
                out.push_back(shake(0.f, length, v.num("shake")));
            }
            return out;
        }

        std::vector<Step> buildAppear(Values const& v) {
            float x = v.num("x"), y = v.num("y"), length = v.num("length");
            std::vector<Step> out;
            auto hide = alpha(0.f, 0.f, 0.f);
            hide.earlySetup = true;
            out.push_back(hide);
            if (x != 0.f || y != 0.f) {
                auto setup = move(0.f, 0.f, x, y);
                setup.earlySetup = true;
                out.push_back(setup);
                out.push_back(ease(move(0.f, length, -x, -y), EASE_OUT));
            }
            out.push_back(alpha(0.f, length, 1.f));
            return out;
        }

        std::vector<Step> buildDisappear(Values const& v) {
            float x = v.num("x"), y = v.num("y"), length = v.num("length");
            std::vector<Step> out;
            if (x != 0.f || y != 0.f) {
                out.push_back(ease(move(0.f, length, x, y), EASE_IN));
            }
            out.push_back(alpha(0.f, length, 0.f));
            return out;
        }

        std::vector<Step> buildSlowZoom(Values const& v) {
            float length = v.num("length");
            std::vector<Step> out {
                ease(zoom(0.f, length, v.num("zoom")), EASE_IN),
            };
            if (v.on("back")) {
                out.push_back(ease(zoom(length + GAP, v.num("backlength"), 1.f), EASE_OUT));
            }
            return out;
        }

        Param number(std::string id, std::string name, float min, float max, float def) {
            return {.id = id, .name = name, .type = ParamType::Number, .min = min, .max = max, .def = def};
        }
        Param whole(std::string id, std::string name, float min, float max, float def) {
            return {.id = id, .name = name, .type = ParamType::Whole, .min = min, .max = max, .def = def};
        }
        Param color(std::string id, std::string name, ccColor3B def) {
            return {.id = id, .name = name, .type = ParamType::Color, .defColor = def};
        }
        Param toggle(std::string id, std::string name, bool def) {
            return {.id = id, .name = name, .type = ParamType::Toggle, .def = def ? 1.f : 0.f};
        }
    }

    // Same colours as the trigger icons, where they have one
    ccColor3B kindColor(Kind kind) {
        switch (kind) {
            case Kind::Flash:  return {235, 235, 235};
            case Kind::Shake:  return {255, 140, 60};
            case Kind::Zoom:   return {128, 128, 255};
            case Kind::Pulse:  return {255, 255, 0};
            case Kind::Glitch: return {170, 170, 170};
            case Kind::Fade:   return {0, 255, 255};
            case Kind::Move:   return {255, 0, 255};
            default:           return {36, 208, 130};
        }
    }

    char const* kindIcon(Kind kind) {
        switch (kind) {
            case Kind::Flash:  return "edit_eSh_EditColorBtn_001.png";
            case Kind::Shake:  return "edit_eShakeBtn_001.png";
            case Kind::Zoom:   return "edit_eZoomBtn_001.png";
            case Kind::Pulse:  return "edit_ePulseBtn_001.png";
            case Kind::Glitch: return "edit_eSh_GlitchBtn_001.png";
            case Kind::Fade:   return "edit_eAlphaBtn_001.png";
            case Kind::Move:   return "edit_eMoveComBtn_001.png";
            default:           return "edit_eSpawnBtn_001.png";
        }
    }

    Kind kindForObject(int id) {
        switch (id) {
            case EDIT_COLOR: return Kind::Flash;
            case SHAKE: return Kind::Shake;
            case ZOOM: return Kind::Zoom;
            case PULSE: case 899: return Kind::Pulse;
            case GLITCH: case 2910: case 2911: return Kind::Glitch;
            case ALPHA: case 1049: return Kind::Fade;
            case MOVE: case 1346: case 2067: return Kind::Move;
            default: return Kind::Other;
        }
    }

    float Values::num(std::string const& id) const {
        auto it = numbers.find(id);
        return it == numbers.end() ? 0.f : it->second;
    }

    ccColor3B Values::color(std::string const& id) const {
        auto it = colors.find(id);
        return it == colors.end() ? ccColor3B{255, 255, 255} : it->second;
    }

    std::vector<BuiltIn> const& builtIns() {
        static std::vector<BuiltIn> const list {
            {
                "drop-hit", "Drop hit", "Flash, shake and zoom punch on one beat.", Kind::Shake, false,
                {
                    number("length", "Length (beats)", .25f, 8.f, 1.f),
                    number("flash", "Flash", 0.f, 1.f, .8f),
                    number("shake", "Shake", 0.f, 20.f, 4.f),
                    number("zoom", "Zoom punch", 0.f, 1.f, .15f),
                    color("color", "Flash color", {255, 255, 255}),
                }, buildDropHit
            },
            {
                "beat-pulse", "Beat pulse", "Pulses a color channel on the beat. 1000 is the background.", Kind::Pulse, false,
                {
                    whole("count", "How many", 1.f, 64.f, 8.f),
                    number("every", "Every (beats)", .25f, 8.f, 1.f),
                    number("length", "Fade (beats)", .1f, 4.f, .75f),
                    whole("channel", "Color channel", 1.f, 1100.f, 1000.f),
                    color("color", "Pulse color", {255, 255, 255}),
                }, buildBeatPulse
            },
            {
                "fade-black", "Fade to black", "Fades the whole screen out, then back in.", Kind::Flash, false,
                {
                    number("out", "Fade out (beats)", .25f, 16.f, 2.f),
                    number("hold", "Stay (beats)", 0.f, 16.f, 1.f),
                    number("in", "Fade in (beats)", .25f, 16.f, 2.f),
                    toggle("back", "Fade back in", true),
                    color("color", "Fade color", {0, 0, 0}),
                }, buildFadeOut
            },
            {
                "glitch-burst", "Glitch burst", "A short screen glitch with some shake.", Kind::Glitch, false,
                {
                    number("length", "Length (beats)", .1f, 8.f, .5f),
                    number("strength", "Strength", 0.f, 5.f, 1.f),
                    number("slice", "Slice height", 0.f, 20.f, 3.f),
                    number("offset", "Offset", 0.f, 50.f, 10.f),
                    number("shake", "Shake", 0.f, 20.f, 2.f),
                }, buildGlitch
            },
            {
                "appear", "Appear", "Selected objects fade and slide in.", Kind::Fade, true,
                {
                    number("length", "Length (beats)", .1f, 16.f, 1.f),
                    number("x", "Slide from: right", -20.f, 20.f, 0.f),
                    number("y", "Slide from: above", -20.f, 20.f, -3.f),
                }, buildAppear
            },
            {
                "disappear", "Disappear", "Selected objects fade and slide out.", Kind::Move, true,
                {
                    number("length", "Length (beats)", .1f, 16.f, 1.f),
                    number("x", "Slide to: right", -20.f, 20.f, 0.f),
                    number("y", "Slide to: above", -20.f, 20.f, 3.f),
                }, buildDisappear
            },
            {
                "slow-zoom", "Slow zoom", "Builds up before a drop, then snaps back.", Kind::Zoom, false,
                {
                    number("length", "Build-up (beats)", .5f, 64.f, 8.f),
                    number("zoom", "Zoom to", .4f, 3.f, 1.4f),
                    toggle("back", "Snap back", true),
                    number("backlength", "Snap (beats)", .1f, 4.f, .5f),
                }, buildSlowZoom
            },
        };
        return list;
    }

    BuiltIn const* findBuiltIn(std::string const& id) {
        for (auto const& preset : builtIns()) {
            if (preset.id == id) return &preset;
        }
        return nullptr;
    }

    std::vector<Param> const& userPresetParams() {
        static std::vector<Param> const params {
            number("stretch", "Stretch", .25f, 4.f, 1.f),
            whole("repeat", "Repeat", 1.f, 32.f, 1.f),
            number("gap", "Repeat every (beats)", .25f, 32.f, 4.f),
        };
        return params;
    }

    Values defaultsFor(std::vector<Param> const& params) {
        Values values;
        for (auto const& p : params) {
            if (p.type == ParamType::Color) values.colors[p.id] = p.defColor;
            else values.numbers[p.id] = p.def;
        }
        return values;
    }

    matjson::Value valuesToJson(Values const& values) {
        auto json = matjson::Value::object();
        auto numbers = matjson::Value::object();
        for (auto const& [id, value] : values.numbers) numbers[id] = value;
        auto colors = matjson::Value::object();
        for (auto const& [id, c] : values.colors) colors[id] = (c.r << 16) | (c.g << 8) | c.b;
        json["numbers"] = numbers;
        json["colors"] = colors;
        return json;
    }

    Values valuesFromJson(matjson::Value const& json) {
        Values values;
        for (auto const& [id, value] : json["numbers"]) {
            values.numbers[id] = static_cast<float>(value.asDouble().unwrapOr(0.0));
        }
        for (auto const& [id, value] : json["colors"]) {
            int c = static_cast<int>(value.asInt().unwrapOr(0xFFFFFF));
            values.colors[id] = {
                static_cast<GLubyte>((c >> 16) & 255), static_cast<GLubyte>((c >> 8) & 255), static_cast<GLubyte>(c & 255)
            };
        }
        return values;
    }

    matjson::Value UserPreset::toJson() const {
        auto json = matjson::Value::object();
        json["name"] = name;
        json["base"] = base;
        json["bpm"] = bpm;
        json["values"] = valuesToJson(values);
        auto groupList = matjson::Value::array();
        for (int group : groups) groupList.push(group);
        json["groups"] = groupList;
        auto list = matjson::Value::array();
        for (auto const& obj : objects) {
            auto o = matjson::Value::object();
            o["data"] = obj.data;
            o["trigger"] = obj.trigger;
            o["beat"] = obj.beat;
            o["length"] = obj.length;
            o["dx"] = obj.dx;
            o["dy"] = obj.dy;
            o["id"] = obj.objectID;
            list.push(o);
        }
        json["objects"] = list;
        return json;
    }

    UserPreset UserPreset::fromJson(matjson::Value const& json) {
        auto num = [](matjson::Value const& v, float def) {
            return static_cast<float>(v.asDouble().unwrapOr(def));
        };
        UserPreset preset;
        preset.name = json["name"].asString().unwrapOr("My preset");
        preset.base = json["base"].asString().unwrapOr("");
        preset.bpm = num(json["bpm"], 120.f);
        preset.values = valuesFromJson(json["values"]);
        for (auto const& group : json["groups"]) {
            preset.groups.push_back(static_cast<int>(group.asInt().unwrapOr(0)));
        }
        for (auto const& o : json["objects"]) {
            Obj obj;
            obj.data = o["data"].asString().unwrapOr("");
            obj.trigger = o["trigger"].asBool().unwrapOr(false);
            obj.beat = num(o["beat"], 0.f);
            obj.length = num(o["length"], 0.f);
            obj.dx = num(o["dx"], 0.f);
            obj.dy = num(o["dy"], 0.f);
            obj.objectID = static_cast<int>(o["id"].asInt().unwrapOr(0));
            if (!obj.data.empty()) preset.objects.push_back(std::move(obj));
        }
        return preset;
    }

    std::vector<UserPreset> loadUserPresets() {
        std::vector<UserPreset> out;
        auto json = Mod::get()->getSavedValue<matjson::Value>("user-presets", matjson::Value::array());
        for (auto const& item : json) out.push_back(UserPreset::fromJson(item));
        return out;
    }

    void saveUserPresets(std::vector<UserPreset> const& presets) {
        auto json = matjson::Value::array();
        for (auto const& preset : presets) json.push(preset.toJson());
        Mod::get()->setSavedValue("user-presets", json);
        // Write to disk now, so a crash later can't lose them
        if (auto res = Mod::get()->saveData(); !res) {
            log::error("Couldn't save presets: {}", res.unwrapErr());
        }
    }
}
