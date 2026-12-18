#pragma once

#include "Presets.hpp"

namespace sylen {
    struct Timing {
        float bpm = 120.f;
        float firstBeat = 0.f; // seconds into the song
        bool snap = true;
    };

    // Adds the effect where the editor is looking. Returns how many objects were added.
    geode::Result<int> placeSteps(EditorUI* ui, std::vector<Step> const& steps, Timing const& timing);
    geode::Result<int> placeUserPreset(EditorUI* ui, UserPreset const& preset, Values const& values, Timing const& timing);

    // Makes a preset out of the selected objects.
    geode::Result<UserPreset> captureSelection(EditorUI* ui, std::string name, float bpm);

    cocos2d::CCArray* selectedObjects(EditorUI* ui);
}
