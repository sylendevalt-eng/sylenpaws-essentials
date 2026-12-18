// Fixes for small drawing mistakes in the game itself. Nothing here touches gameplay.
#include <Geode/Geode.hpp>
#include <Geode/modify/CCCircleWave.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>

using namespace geode::prelude;

namespace {
    bool s_enabled = true;

    $on_mod(Loaded) {
        s_enabled = Mod::get()->getSettingValue<bool>("fix-colors");
        listenForSettingChanges<bool>("fix-colors", [](bool on) { s_enabled = on; });
    }

    bool isOrbOrPad(GameObject* object) {
        switch (object->m_objectType) {
            case GameObjectType::YellowJumpPad:
            case GameObjectType::PinkJumpPad:
            case GameObjectType::GravityPad:
            case GameObjectType::RedJumpPad:
            case GameObjectType::SpiderPad:
            case GameObjectType::YellowJumpRing:
            case GameObjectType::PinkJumpRing:
            case GameObjectType::GravityRing:
            case GameObjectType::GreenRing:
            case GameObjectType::DropRing:
            case GameObjectType::RedJumpRing:
            case GameObjectType::CustomRing:
            case GameObjectType::DashRing:
            case GameObjectType::GravityDashRing:
            case GameObjectType::SpiderOrb:
            case GameObjectType::TeleportOrb:
                return true;
            default:
                return false;
        }
    }

    // The picture of an orb is already yellow, pink and so on. The game multiplies it by the
    // object's color, which is plain white unless the creator recolored it. Doing the same to the
    // effects makes them match, and leaves normal orbs exactly as they were.
    ccColor3B tinted(ccColor3B color, ccColor3B by) {
        return {
            static_cast<GLubyte>(color.r * by.r / 255),
            static_cast<GLubyte>(color.g * by.g / 255),
            static_cast<GLubyte>(color.b * by.b / 255),
        };
    }

    ccColor4F tinted(ccColor4F color, ccColor3B by) {
        return { color.r * by.r / 255.f, color.g * by.g / 255.f, color.b * by.b / 255.f, color.a };
    }

    // Collects the rings made while one orb or pad is being used, then recolors the ones it owns.
    class RingTint {
        static inline RingTint* s_current = nullptr;
        RingTint* m_before;
        GameObject* m_object;
        std::vector<CCCircleWave*> m_waves;

    public:
        explicit RingTint(GameObject* object) : m_before(s_current), m_object(object) {
            s_current = this;
        }

        ~RingTint() {
            s_current = m_before;
            if (!s_enabled || !m_object || !isOrbOrPad(m_object)) return;
            auto main = m_object->getColor();
            auto detail = m_object->m_colorSprite ? m_object->m_colorSprite->getColor() : main;
            for (auto wave : m_waves) {
                if (wave->m_target != m_object) continue;
                // Custom orbs already use their own color.
                if (wave->m_color == main || wave->m_color == detail) continue;
                wave->m_color = tinted(wave->m_color, main);
            }
        }

        static void add(CCCircleWave* wave) {
            if (s_current) s_current->m_waves.push_back(wave);
        }
    };

    // Remembers how a borrowed particle effect looked, since the game shares them between objects.
    class ParticleColors : public CCObject {
    public:
        GameObject* m_owner = nullptr;
        ccColor3B m_shown = ccWHITE;
        ccColor4F m_start;
        ccColor4F m_end;

        static ParticleColors* of(CCNode* particle) {
            return typeinfo_cast<ParticleColors*>(particle->getUserObject("colors"_spr));
        }

        static ParticleColors* create(CCParticleSystem* particle) {
            auto ret = new ParticleColors();
            ret->m_start = particle->getStartColor();
            ret->m_end = particle->getEndColor();
            ret->autorelease();
            return ret;
        }

        void show(CCParticleSystem* particle, ccColor3B color) {
            if (color == m_shown) return;
            m_shown = color;
            particle->setStartColor(tinted(m_start, color));
            particle->setEndColor(tinted(m_end, color));
        }
    };

    ccColor3B wantedColor(GameObject* object) {
        // Selected objects are green in the editor. That's not their real color.
        if (!s_enabled || object->m_isSelected) return ccWHITE;
        return object->getColor();
    }

    void refreshParticles(GJBaseGameLayer* layer) {
        if (!layer->m_temporaryParticles) return;
        for (auto particle : CCArrayExt<CCParticleSystem*>(layer->m_temporaryParticles)) {
            auto colors = ParticleColors::of(particle);
            if (colors && colors->m_owner) colors->show(particle, wantedColor(colors->m_owner));
        }
    }
}

class $modify(FixRings, CCCircleWave) {
    bool init(float startRadius, float endRadius, float duration, bool fadeIn, bool easeOut) {
        if (!CCCircleWave::init(startRadius, endRadius, duration, fadeIn, easeOut)) return false;
        RingTint::add(this);
        return true;
    }
};

class $modify(FixOrbHit, PlayerObject) {
    void ringJump(RingObject* object, bool skipCheck) {
        RingTint tint(object);
        PlayerObject::ringJump(object, skipCheck);
    }
};

class $modify(FixPadHit, GJBaseGameLayer) {
    void bumpPlayer(PlayerObject* player, EffectGameObject* object) {
        RingTint tint(object);
        GJBaseGameLayer::bumpPlayer(player, object);
    }
};

class $modify(FixObjectColors, GameObject) {
    void claimParticle() {
        GameObject::claimParticle();
        if (!m_particle || m_particleUseObjectColor || !isOrbOrPad(this)) return;
        auto colors = ParticleColors::of(m_particle);
        if (!colors) {
            colors = ParticleColors::create(m_particle);
            m_particle->setUserObject("colors"_spr, colors);
        }
        colors->m_owner = this;
        colors->show(m_particle, wantedColor(this));
    }

    void unclaimParticle() {
        if (m_particle) {
            if (auto colors = ParticleColors::of(m_particle)) {
                colors->show(m_particle, ccWHITE);
                colors->m_owner = nullptr;
            }
        }
        GameObject::unclaimParticle();
    }

    // Objects with the same key share one color. The game glues the HSV numbers together without
    // anything in between, so "1, 1, 0.51" and "11, 0.5, 1" give the same key. The editor saves
    // the result in the level, so this has to run there too.
    std::string getColorKey(bool isMainColor, bool colorGroups) {
        std::string exact = GameObject::getColorKey(isMainColor, colorGroups);
        if (!s_enabled) return exact;

        auto add = [&exact](GJSpriteColor* color) {
            if (!color || !color->m_usesHSV) return;
            auto& hsv = color->m_hsv;
            exact += fmt::format(
                "|{},{},{},{},{}", hsv.h, hsv.s, hsv.v, hsv.absoluteSaturation, hsv.absoluteBrightness
            );
        };
        add(m_baseColor);
        if (!isMainColor) add(m_detailColor);
        return exact;
    }
};

class $modify(FixPlayColors, PlayLayer) {
    void updateVisibility(float dt) {
        PlayLayer::updateVisibility(dt);
        refreshParticles(this);
    }
};

class $modify(FixEditorColors, LevelEditorLayer) {
    void updateVisibility(float dt) {
        LevelEditorLayer::updateVisibility(dt);
        refreshParticles(this);
    }
};
