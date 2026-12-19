#pragma once

#include <Geode/Geode.hpp>

#include <map>
#include <string>
#include <vector>

// Adding objects to the level the way the game does it. Shared by every tool that places something.
namespace sylen::place {
    using namespace geode::prelude;

    // An object's saved text as number -> value
    using Props = std::map<int, std::string>;

    inline constexpr float NORMAL_SPEED = 311.5801f; // units per second at 1x

    inline std::string f(float v) {
        return fmt::format("{:.4f}", v);
    }

    inline Props parse(std::string const& data) {
        Props props;
        auto parts = string::split(data, ",");
        for (size_t i = 0; i + 1 < parts.size(); i += 2) {
            if (auto key = numFromString<int>(parts[i])) {
                props[key.unwrap()] = parts[i + 1];
            }
        }
        return props;
    }

    inline std::string write(Props const& props) {
        std::string out;
        // The game expects the object ID first
        if (auto id = props.find(1); id != props.end()) out += "1," + id->second;
        for (auto const& [key, value] : props) {
            if (key != 1) out += fmt::format(",{},{}", key, value);
        }
        return out + ";";
    }

    inline float getNum(Props const& props, int key) {
        auto it = props.find(key);
        if (it == props.end()) return 0.f;
        return numFromString<float>(it->second).unwrapOr(0.f);
    }

    // Turns times into positions, following speed portals like the music line does.
    struct Timeline {
        LevelEditorLayer* layer;
        bool exact;

        Timeline(LevelEditorLayer* layer, CCPoint around) : layer(layer) {
            // Platformer levels have no fixed scroll speed. Also check that the
            // game's own maths agrees with itself before trusting it.
            exact = !layer->m_levelSettings->m_platformerMode;
            if (exact) {
                float back = xAt(timeAt(around.x, around.y));
                exact = std::isfinite(back) && std::abs(back - around.x) < 30.f;
            }
        }

        float timeAt(float x, float y) const {
            if (!exact) return x / NORMAL_SPEED;
            return layer->timeForPos({x, y}, 0, 0, false, 0);
        }

        float xAt(float time) const {
            if (!exact) return time * NORMAL_SPEED;
            return layer->posForTime(time).x;
        }
    };

    inline CCPoint viewCenter(EditorUI* ui) {
        auto win = CCDirector::get()->getWinSize();
        CCPoint screen {win.width / 2.f, (win.height + ui->m_toolbarHeight) / 2.f};
        return ui->m_editorLayer->m_objectLayer->convertToNodeSpace(screen);
    }

    struct Pending {
        Props props;
        CCPoint pos;
        float turn = 0.f; // clockwise, on top of how it's already turned
    };

    // Creates everything as one undo step, then selects it.
    inline Result<CCArray*> createAll(EditorUI* ui, std::vector<Pending> const& pending) {
        auto layer = ui->m_editorLayer;
        auto created = CCArray::create();

        for (auto item : pending) {
            item.props[2] = f(item.pos.x);
            item.props[3] = f(item.pos.y - 90.f); // saved heights start at the ground
            auto made = layer->createObjectsFromString(write(item.props), true, true);
            if (!made) continue;
            for (auto obj : CCArrayExt<GameObject*>(made)) {
                // Make sure it's exactly where we wanted it
                auto diff = item.pos - obj->getPosition();
                if (std::abs(diff.x) > .01f || std::abs(diff.y) > .01f) {
                    ui->moveObject(obj, diff);
                }
                if (item.turn != 0.f) {
                    obj->setRotationX(obj->getRotationX() + item.turn);
                    obj->setRotationY(obj->getRotationY() + item.turn);
                    obj->updateStartPos();
                }
                LevelEditorLayer::updateObjectLabel(obj);
                created->addObject(obj);
            }
        }

        if (created->count() == 0) {
            return Err("The game didn't add any objects");
        }

        layer->addToUndoList(UndoObject::createWithArray(created, UndoCommand::Paste), false);
        layer->dirtifyTriggers();

        if (Mod::get()->getSettingValue<bool>("select-placed")) {
            ui->deselectAll();
            ui->selectObjects(created, true);
        }
        ui->updateButtons();
        ui->updateObjectInfoLabel();
        return Ok(created);
    }
}
