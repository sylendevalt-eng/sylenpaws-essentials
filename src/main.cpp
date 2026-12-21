#include "BeatRuler.hpp"
#include "Notes.hpp"
#include "PathTool.hpp"
#include "PortalLines.hpp"
#include "Symmetry.hpp"
#include "ToolsPopup.hpp"
#include "TriggerPreview.hpp"
#include "Ui.hpp"

#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>

using namespace geode::prelude;

class $modify(EssentialsEditorUI, EditorUI) {
    struct Fields {
        Ref<CCMenuItemSpriteExtra> m_toolsButton;
        Ref<CCMenuItemToggler> m_previewButton;
        Ref<CCMenuItemToggler> m_cameraButton;
        bool m_loadingPreview = false;
        bool m_freshCopy = false;
    };

    static void onModify(auto& self) {
        // Run after Node IDs has named the editor's menus
        if (auto res = self.setHookPriorityAfterPost("EditorUI::init", "geode.node-ids"); !res) {
            log::warn("Couldn't set button order: {}", res.unwrapErr());
        }
    }

    bool init(LevelEditorLayer* layer) {
        if (!EditorUI::init(layer)) return false;

        auto face = CCNode::create();
        face->setContentSize({30.f, 30.f});
        face->setAnchorPoint({.5f, .5f});
        if (auto back = CCSprite::create("GJ_button_01.png")) {
            back->setScale(30.f / back->getContentWidth());
            back->setPosition({15.f, 15.f});
            face->addChild(back);
        }
        auto picture = sylen::ui::icon("GJ_hammerIcon_001.png", 22.f);
        picture->setPosition({15.f, 15.5f});
        face->addChild(picture, 2);

        auto button = CCMenuItemExt::createSpriteExtra(face, [this](auto) {
            if (auto popup = sylen::ToolsPopup::create(this)) popup->show();
        });
        button->setID("tools-button"_spr);
        m_fields->m_toolsButton = button;

        auto row = this->getChildByID("undo-menu");
        bool custom = Mod::get()->getSettingValue<std::string>("button-spot") == "Custom";
        if (row && !custom) {
            row->addChild(button);
            row->updateLayout();
        }
        else {
            auto win = CCDirector::get()->getWinSize();
            auto menu = CCMenu::create();
            menu->setID("tools-menu"_spr);
            menu->setPosition({0.f, 0.f});
            button->setPosition({
                win.width * Mod::get()->getSettingValue<int64_t>("button-x") / 100.f,
                win.height * Mod::get()->getSettingValue<int64_t>("button-y") / 100.f
            });
            menu->addChild(button);
            this->addChild(menu, 10);
        }
        if (Mod::get()->getSettingValue<bool>("trigger-preview")) this->addPreviewButtons();

        // The lag map and the bookmarks, drawn on the bar but under its handle
        if (m_positionSlider) {
            if (auto overlay = sylen::BarOverlay::create(this)) {
                if (auto groove = m_positionSlider->m_groove; groove && groove->getParent() == m_positionSlider) {
                    m_positionSlider->insertAfter(overlay, groove);
                }
                else m_positionSlider->addChild(overlay);
            }
        }
        // Under all of the editor's own buttons
        if (auto ruler = sylen::BeatRuler::create(this)) this->addChild(ruler, -101);
        if (auto symmetry = sylen::Symmetry::create(this)) this->addChild(symmetry, -102);
        if (auto lines = sylen::PortalLines::create(this)) this->addChild(lines, -103);
        if (auto layer = sylen::NoteLayer::create(this)) this->addChild(layer, -100);

        this->addShortcut("note-add", [this] { sylen::notes::quickAdd(this); });
        this->addShortcut("bookmark-add", [this] { sylen::bookmarks::quickAdd(this); });
        this->addShortcut("bookmark-next", [this] { sylen::bookmarks::jump(this, true); });
        this->addShortcut("bookmark-previous", [this] { sylen::bookmarks::jump(this, false); });
        return true;
    }

    void addShortcut(char const* setting, auto action) {
        this->addEventListener(
            KeybindSettingPressedEvent(Mod::get(), setting),
            [this, action](Keybind const&, bool down, bool repeat, double) {
                if (down && !repeat && this->canUseShortcuts()) action();
            }
        );
    }

    GameObject* createObject(int objectID, CCPoint position) {
        auto object = EditorUI::createObject(objectID, position);
        if (auto symmetry = sylen::Symmetry::get(); symmetry && object) symmetry->placed(object);
        return object;
    }

    // Pasting and duplicating
    CCArray* pasteObjects(std::string str, bool withColor, bool noUndo) {
        auto made = EditorUI::pasteObjects(str, withColor, noUndo);
        if (auto symmetry = sylen::Symmetry::get(); symmetry && made) {
            for (auto object : CCArrayExt<GameObject*>(made)) symmetry->placed(object);
        }
        return made;
    }

    // Not while playing, paused, or typing in a window
    bool canUseShortcuts() {
        if (m_editorLayer->m_playbackMode != PlaybackMode::Not || m_playbackActive || sylen::PathTool::get()) return false;
        auto hasWindow = [](CCNode* parent) {
            if (!parent) return false;
            for (auto child : parent->getChildrenExt()) {
                if (!child->isVisible()) continue;
                if (typeinfo_cast<FLAlertLayer*>(child) || typeinfo_cast<CCBlockLayer*>(child)) return true;
            }
            return false;
        };
        return !hasWindow(CCScene::get()) && !hasWindow(m_editorLayer) && !hasWindow(this);
    }

    // Green when on, grey when off
    CCMenuItemToggler* previewToggle(char const* icon, char const* saveKey, bool on, char const* onText, char const* offText) {
        auto face = [&](char const* background) {
            auto node = CCNode::create();
            node->setContentSize({24.f, 24.f});
            node->setAnchorPoint({.5f, .5f});
            auto back = CCSprite::create(background);
            back->setScale(24.f / back->getContentWidth());
            back->setPosition({12.f, 12.f});
            node->addChild(back);
            auto picture = CCSprite::createWithSpriteFrameName(icon);
            limitNodeSize(picture, {17.f, 17.f}, 1.f, .1f);
            picture->setPosition({12.f, 12.5f});
            node->addChild(picture, 2);
            return node;
        };
        auto toggle = CCMenuItemExt::createToggler(
            face("GJ_button_01.png"), face("GJ_button_04.png"),
            [this, saveKey, onText, offText](CCMenuItemToggler* item) {
                bool now = !item->isToggled();
                Mod::get()->setSavedValue(saveKey, now);
                Notification::create(now ? onText : offText, NotificationIcon::None, 1.f)->show();
                this->previewSettingChanged();
            }
        );
        toggle->toggle(on);
        return toggle;
    }

    void addPreviewButtons() {
        auto preview = sylen::TriggerPreview::create(m_editorLayer);
        if (!preview) return;

        // Draw right after the level's objects, underneath the editor's buttons
        CCNode* objects = m_editorLayer->m_objectLayer;
        while (objects->getParent() && objects->getParent() != m_editorLayer) objects = objects->getParent();
        if (objects->getParent() == m_editorLayer) m_editorLayer->insertAfter(preview, objects);
        else m_editorLayer->addChild(preview);

        // And the scenery where the editor has its own background, under the grid
        if (auto background = m_editorLayer->m_background; background && background->getParent()) {
            if (auto backdrop = sylen::PreviewBackdrop::create()) background->getParent()->insertAfter(backdrop, background);
        }

        m_fields->m_previewButton = previewToggle(
            "edit_eMoveComBtn_001.png", "trigger-preview", sylen::TriggerPreview::enabled(),
            "Trigger preview on", "Trigger preview off"
        );
        m_fields->m_previewButton->setID("trigger-preview-button"_spr);
        m_fields->m_cameraButton = previewToggle(
            "edit_eZoomBtn_001.png", "trigger-preview-camera", sylen::TriggerPreview::cameraEnabled(),
            "Camera effects on", "Camera effects off"
        );
        m_fields->m_cameraButton->setID("preview-camera-button"_spr);

        if (auto row = this->getChildByID("playback-menu")) {
            row->addChild(m_fields->m_previewButton);
            row->addChild(m_fields->m_cameraButton);
            row->updateLayout();
        }
        else {
            auto win = CCDirector::get()->getWinSize();
            auto menu = CCMenu::create();
            menu->setPosition({0.f, 0.f});
            m_fields->m_previewButton->setPosition({60.f, win.height - 90.f});
            m_fields->m_cameraButton->setPosition({90.f, win.height - 90.f});
            menu->addChild(m_fields->m_previewButton);
            menu->addChild(m_fields->m_cameraButton);
            this->addChild(menu, 10);
        }
        this->updatePreviewButtons();
    }

    void updatePreviewButtons() {
        auto shown = !m_fields->m_toolsButton || m_fields->m_toolsButton->isVisible();
        if (auto button = m_fields->m_previewButton) button->setVisible(shown);
        if (auto button = m_fields->m_cameraButton) button->setVisible(shown && sylen::TriggerPreview::enabled());
    }

    void previewSettingChanged() {
        this->updatePreviewButtons();
        auto preview = sylen::TriggerPreview::get();
        if (!preview) return;
        if (!sylen::TriggerPreview::enabled()) {
            preview->stop();
            preview->tryAgain(); // off and on again is a new chance after a problem
        }
        else if (preview->isRunning()) preview->start(); // apply the camera switch right away
        else if (m_playbackActive && !m_fields->m_loadingPreview && !m_editorLayer->m_levelSettings->m_platformerMode) {
            // Turned on while the music is already playing
            this->loadPreview(false);
        }
    }

    void onPlayback(CCObject* sender) {
        auto preview = sylen::TriggerPreview::get();
        if (m_fields->m_loadingPreview) return;
        if (!preview || m_playbackActive || !sylen::TriggerPreview::enabled() || preview->hasFailed()) {
            // Stopping the music, or playing it without a preview
            if (preview) preview->stop();
            if (preview && !m_playbackActive && sylen::TriggerPreview::enabled() && preview->hasFailed()) {
                Notification::create("No trigger preview: turn it off and on to try again", NotificationIcon::Warning)->show();
            }
            EditorUI::onPlayback(sender);
            return;
        }
        if (m_editorLayer->m_levelSettings->m_platformerMode) {
            Notification::create("Trigger preview doesn't work in platformer levels", NotificationIcon::Info)->show();
            EditorUI::onPlayback(sender);
            return;
        }
        // Right after loading it's never outdated, so it can't load over and over
        if (std::exchange(m_fields->m_freshCopy, false) || !preview->needsLoading()) {
            EditorUI::onPlayback(sender);
            if (m_playbackActive) preview->start();
            return;
        }

        this->loadPreview(true);
    }

    // Shows the message first, then loads, then starts
    void loadPreview(bool startMusic) {
        m_fields->m_loadingPreview = true;
        Notification::create("Loading trigger preview", NotificationIcon::Loading, .5f)->show();
        this->runAction(CCSequence::create(
            CCDelayTime::create(.15f),
            CallFuncExt::create([this, startMusic] {
                m_fields->m_loadingPreview = false;
                auto preview = sylen::TriggerPreview::get();
                // A playtest could have started in the meantime, or the music stopped
                if (!preview || m_playbackActive == startMusic || m_editorLayer->m_playbackMode != PlaybackMode::Not) return;
                bool loaded = (!startMusic && !preview->needsLoading()) || preview->load();
                if (!loaded) {
                    Notification::create("Trigger preview couldn't load this level", NotificationIcon::Error)->show();
                }
                if (startMusic) {
                    // Comes back through onPlayback, which starts the preview too
                    m_fields->m_freshCopy = loaded;
                    EditorUI::onPlayback(nullptr);
                    m_fields->m_freshCopy = false;
                }
                if (loaded && m_playbackActive && !preview->isRunning()) preview->start();
            }),
            nullptr
        ));
    }

    void onPlaytest(CCObject* sender) {
        if (auto preview = sylen::TriggerPreview::get()) preview->stop();
        EditorUI::onPlaytest(sender);
    }

    void showUI(bool show) {
        EditorUI::showUI(show);
        if (auto button = m_fields->m_toolsButton) button->setVisible(show);
        this->updatePreviewButtons();
    }
};

// Keeps the two sides of symmetry mode the same, also after undo
class $modify(EssentialsEditorLayer, LevelEditorLayer) {
    void addSpecial(GameObject* object) {
        LevelEditorLayer::addSpecial(object);
        if (auto symmetry = sylen::Symmetry::get()) symmetry->cameIn(object);
    }

    void removeSpecial(GameObject* object) {
        if (auto symmetry = sylen::Symmetry::get()) symmetry->wentAway(object);
        LevelEditorLayer::removeSpecial(object);
    }

    void undoLastAction() {
        auto symmetry = sylen::Symmetry::get();
        if (symmetry) symmetry->beforeUndo();
        LevelEditorLayer::undoLastAction();
        if (symmetry) symmetry->afterUndo();
    }

    void redoLastAction() {
        auto symmetry = sylen::Symmetry::get();
        if (symmetry) symmetry->beforeUndo();
        LevelEditorLayer::redoLastAction();
        if (symmetry) symmetry->afterUndo();
    }
};
