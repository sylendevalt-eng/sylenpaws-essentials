#include "EffectsPopup.hpp"

#include <Geode/ui/ColorPickPopup.hpp>
#include <Geode/ui/SliderNode.hpp>
#include <Geode/ui/TextInput.hpp>

using namespace geode::prelude;

namespace sylen {
    namespace {
        // Everything is measured from the bottom left of the window
        constexpr float W = 440.f, H = 286.f, EDGE = 14.f;

        constexpr float LINE_X = 40.f, LINE_Y = 180.f, LINE_W = 382.f, LINE_H = 66.f;
        constexpr float PARAM_TOP = 151.f, PARAM_ROW = 20.f, PARAM_X = 22.f, PARAM_COLUMN = 204.f;
        constexpr float PAD_Y = 52.f, PAD_SIZE = 36.f, PAD_STEP = 39.5f;
        constexpr int PER_PAGE = 8;

        constexpr ccColor3B WHITE {255, 255, 255};
        constexpr ccColor3B PICKED {90, 255, 255};
        constexpr ccColor3B BROWN {130, 64, 33}; // the darker brown the game uses inside its windows

        // A stretched game texture. Small boxes are drawn smaller so the corners stay neat.
        NineSlice* box(CCNode* parent, char const* sprite, CCRect area, ccColor3B color, GLubyte opacity, float scale = 1.f) {
            auto node = NineSlice::create(sprite);
            node->setScale(scale);
            node->setContentSize(area.size / scale);
            node->setPosition({area.getMidX(), area.getMidY()});
            node->setColor(color);
            node->setOpacity(opacity);
            parent->addChild(node);
            return node;
        }

        CCSprite* icon(char const* frame, float size) {
            auto sprite = CCSprite::createWithSpriteFrameName(frame);
            limitNodeSize(sprite, {size, size}, 1.f, .05f);
            return sprite;
        }

        ccColor4F fill(ccColor3B c, float a = 1.f) {
            return {c.r / 255.f, c.g / 255.f, c.b / 255.f, a};
        }

        void rect(CCDrawNode* node, float x, float y, float w, float h, ccColor4F color) {
            CCPoint points[] {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
            node->drawPolygon(points, 4, color, 0.f, {0, 0, 0, 0});
        }

        CCLabelBMFont* label(
            CCNode* parent, std::string const& text, char const* font, CCPoint pos, float scale,
            ccColor3B color, CCPoint anchor = {0.f, .5f}, float maxWidth = 0.f
        ) {
            auto node = CCLabelBMFont::create(text.c_str(), font);
            node->setAnchorPoint(anchor);
            node->setPosition(pos);
            node->setScale(scale);
            if (maxWidth > 0.f) node->limitLabelWidth(maxWidth, scale, .1f);
            node->setColor(color);
            parent->addChild(node, 2);
            return node;
        }

        CCMenu* menuIn(CCNode* parent) {
            auto menu = CCMenu::create();
            menu->ignoreAnchorPointForPosition(false);
            menu->setAnchorPoint({0.f, 0.f});
            menu->setPosition({0.f, 0.f});
            menu->setContentSize({W, H});
            parent->addChild(menu, 3);
            return menu;
        }

        CCNode* area(CCNode* parent) {
            auto node = CCNode::create();
            node->setContentSize({W, H});
            parent->addChild(node, 2);
            return node;
        }
    }

    // A tiny window that asks for a name
    class NamePopup : public Popup {
    protected:
        TextInput* m_input = nullptr;
        geode::Function<void(std::string)> m_done;

        bool init(std::string const& title, std::string const& start, geode::Function<void(std::string)> done) {
            if (!Popup::init(260.f, 118.f)) return false;
            m_done = std::move(done);

            label(m_mainLayer, title, "goldFont.fnt", {130.f, 96.f}, .7f, WHITE, {.5f, .5f}, 210.f);

            m_input = TextInput::create(220.f, "Preset name", "bigFont.fnt");
            m_input->setCommonFilter(CommonFilter::Any);
            m_input->setMaxCharCount(20);
            m_input->setString(start);
            m_input->setPosition({130.f, 64.f});
            m_mainLayer->addChild(m_input, 3);

            auto spr = ButtonSprite::create("Save", "goldFont.fnt", "GJ_button_01.png", .8f);
            spr->setScale(.7f);
            auto btn = CCMenuItemExt::createSpriteExtra(spr, [this](auto) { this->finish(); });
            btn->setPosition({130.f, 26.f});
            m_buttonMenu->addChild(btn);
            return true;
        }

        void finish() {
            auto name = string::trim(m_input->getString());
            if (name.empty()) {
                Notification::create("Type a name first", NotificationIcon::Warning)->show();
                return;
            }
            auto done = std::move(m_done);
            this->onClose(nullptr);
            done(name);
        }

    public:
        static NamePopup* create(std::string const& title, std::string const& start, geode::Function<void(std::string)> done) {
            auto ret = new NamePopup();
            if (ret->init(title, start, std::move(done))) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }
    };

    EffectsPopup* EffectsPopup::create(EditorUI* editor) {
        auto ret = new EffectsPopup();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool EffectsPopup::init(EditorUI* editor) {
        if (!Popup::init(W, H)) return false;
        this->setID("effects-popup"_spr);
        m_editor = editor;

        box(m_mainLayer, "square02b_small.png", {EDGE, LINE_Y, W - EDGE * 2, LINE_H}, {0, 0, 0}, 120, .5f);
        box(m_mainLayer, "square02b_001.png", {EDGE, 80.f, W - EDGE * 2, 82.f}, BROWN, 255);

        m_mine = loadUserPresets();

        // Timing is remembered for each level, by name
        auto mod = Mod::get();
        std::string level = editor->m_editorLayer->m_level->m_levelName;
        auto saved = mod->getSavedValue<matjson::Value>("timing", matjson::Value::object());
        auto mineTiming = saved[level];
        m_timing.bpm = static_cast<float>(mineTiming["bpm"].asDouble().unwrapOr(mod->getSavedValue<double>("last-bpm", 120.0)));
        m_timing.firstBeat = static_cast<float>(mineTiming["first"].asDouble().unwrapOr(0.0));
        m_timing.snap = mod->getSavedValue<bool>("snap", true);

        // Top: what's selected on the left, the song's timing on the right
        m_name = label(m_mainLayer, "", "goldFont.fnt", {28.f, H - 20.f}, .6f, WHITE);
        m_hint = label(m_mainLayer, "", "chatFont.fnt", {W / 2.f, 171.f}, .65f, WHITE, {.5f, .5f});

        auto timingInput = [&](char const* text, float right, float width, float value, int decimals, auto changed) {
            auto input = TextInput::create(width / .6f, "0", "bigFont.fnt");
            input->setScale(.6f);
            input->setCommonFilter(CommonFilter::Float);
            input->setMaxCharCount(8);
            input->setString(fmt::format("{:.{}f}", value, value == std::round(value) ? 0 : decimals));
            input->setPosition({right - width / 2.f, H - 20.f});
            input->setCallback([this, changed](std::string const& str) {
                if (auto num = numFromString<float>(str)) {
                    changed(num.unwrap());
                    this->saveTiming();
                    this->redrawTimeline();
                }
            });
            m_mainLayer->addChild(input, 3);
            label(m_mainLayer, text, "bigFont.fnt", {right - width - 4.f, H - 20.f}, .35f, WHITE, {1.f, .5f}, 92.f);
        };
        timingInput("BPM", 275.f, 46.f, m_timing.bpm, 2, [this](float v) { m_timing.bpm = std::clamp(v, 0.f, 999.f); });
        timingInput("1st beat (sec)", W - EDGE, 46.f, m_timing.firstBeat, 3, [this](float v) { m_timing.firstBeat = v; });

        m_timeline = CCDrawNode::create();
        m_mainLayer->addChild(m_timeline, 1);
        m_timelineText = area(m_mainLayer);

        m_paramArea = area(m_mainLayer);
        m_padArea = area(m_mainLayer);

        // Bottom right: the big button, with the snap switch above it
        auto menu = menuIn(m_mainLayer);
        auto snap = CCMenuItemExt::createTogglerWithStandardSprites(.5f, [this](CCMenuItemToggler* toggle) {
            m_timing.snap = !toggle->isToggled();
            Mod::get()->setSavedValue("snap", m_timing.snap);
        });
        snap->toggle(m_timing.snap);
        snap->setPosition({350.f, 65.f});
        menu->addChild(snap);
        label(m_mainLayer, "Snap to beat", "bigFont.fnt", {361.f, 65.f}, .33f, WHITE, {0.f, .5f}, 64.f);

        auto placeFace = ButtonSprite::create("Place", 70, true, "goldFont.fnt", "GJ_button_01.png", 36.f, 1.f);
        limitNodeSize(placeFace, {84.f, 38.f}, 1.f, .1f);
        addButton(m_mainLayer, placeFace, {384.f, 35.f}, [this] { this->place(); });

        int last = mod->getSavedValue<int>("last-preset", 0);
        this->select(last >= 0 && last < padCount() ? last : 0);
        return true;
    }

    CCMenuItemSpriteExtra* EffectsPopup::addButton(
        CCNode* parent, CCNode* face, CCPoint center, geode::Function<void()> callback
    ) {
        auto item = CCMenuItemExt::createSpriteExtra(face, [cb = std::move(callback)](auto) mutable { cb(); });
        item->setPosition(center);
        menuIn(parent)->addChild(item);
        return item;
    }

    CCMenuItemSpriteExtra* EffectsPopup::textButton(
        CCNode* parent, char const* text, CCRect area, char const* sprite, geode::Function<void()> callback
    ) {
        auto face = CCNode::create();
        face->setContentSize(area.size);
        face->setAnchorPoint({.5f, .5f});
        box(face, sprite, {0.f, 0.f, area.size.width, area.size.height}, WHITE, 255, .5f);
        label(
            face, text, "bigFont.fnt", {area.size.width / 2.f, area.size.height / 2.f + 1.f},
            .35f, WHITE, {.5f, .5f}, area.size.width - 9.f
        );
        return addButton(parent, face, {area.getMidX(), area.getMidY()}, std::move(callback));
    }

    int EffectsPopup::padCount() const {
        return static_cast<int>(builtIns().size() + m_mine.size());
    }

    bool EffectsPopup::isMine(int index) const {
        return index >= static_cast<int>(builtIns().size());
    }

    BuiltIn const* EffectsPopup::builtIn() const {
        if (!isMine(m_selected)) return &builtIns()[m_selected];
        return findBuiltIn(m_mine[m_selected - builtIns().size()].base);
    }

    std::vector<Param> const& EffectsPopup::params() const {
        auto base = builtIn();
        return base ? base->params : userPresetParams();
    }

    void EffectsPopup::select(int index) {
        m_selected = std::clamp(index, 0, padCount() - 1);
        m_page = m_selected / PER_PAGE;
        Mod::get()->setSavedValue("last-preset", m_selected);

        m_values = defaultsFor(params());
        Values saved;
        std::string name, hint;
        if (isMine(m_selected)) {
            auto const& preset = m_mine[m_selected - builtIns().size()];
            saved = preset.values;
            name = preset.name;
            hint = preset.base.empty()
                ? fmt::format("Your preset: {} objects.", preset.objects.size())
                : fmt::format("Your version of {}.", builtIn() ? builtIn()->name : "a removed effect");
        }
        else {
            auto const& preset = builtIns()[m_selected];
            saved = valuesFromJson(Mod::get()->getSavedValue<matjson::Value>("values-" + preset.id, matjson::Value::object()));
            name = preset.name;
            hint = preset.hint;
            if (preset.needsSelection) {
                auto count = selectedObjects(m_editor)->count();
                hint += count ? fmt::format(" {} selected.", count) : " Nothing is selected yet.";
            }
        }
        for (auto& [id, value] : m_values.numbers) {
            if (auto it = saved.numbers.find(id); it != saved.numbers.end()) value = it->second;
        }
        for (auto& [id, value] : m_values.colors) {
            if (auto it = saved.colors.find(id); it != saved.colors.end()) value = it->second;
        }

        m_name->setString(name.c_str());
        m_name->limitLabelWidth(150.f, .6f, .1f);
        m_hint->setString(hint.c_str());
        m_hint->limitLabelWidth(W - EDGE * 2, .65f, .1f);

        rebuildPads();
        rebuildParams();
        redrawTimeline();
    }

    void EffectsPopup::rebuildPads() {
        m_padArea->removeAllChildren();

        // The last pad is always the empty one that saves a new preset
        int total = padCount() + 1;
        int pages = (total + PER_PAGE - 1) / PER_PAGE;
        m_page = std::clamp(m_page, 0, pages - 1);

        // Laid out like the editor's own object buttons, with the name underneath
        auto pad = [this](int slot, std::string name, char const* sprite, CCSprite* picture, ccColor3B ink, geode::Function<void()> callback) {
            float x = EDGE + PAD_SIZE / 2.f + slot * PAD_STEP;
            auto face = CCNode::create();
            face->setContentSize({PAD_SIZE, PAD_SIZE});
            face->setAnchorPoint({.5f, .5f});
            box(face, sprite, {0.f, 0.f, PAD_SIZE, PAD_SIZE}, WHITE, 255, .9f);
            picture->setPosition({PAD_SIZE / 2.f, PAD_SIZE / 2.f + .5f});
            face->addChild(picture, 2);
            addButton(m_padArea, face, {x, PAD_Y}, std::move(callback));

            // Two words go on two lines, so they stay readable
            auto space = name.find(' ');
            float top = PAD_Y - PAD_SIZE / 2.f - 6.f;
            if (space == std::string::npos) {
                label(m_padArea, name, "bigFont.fnt", {x, top - 3.f}, .3f, ink, {.5f, .5f}, PAD_STEP - 2.f);
            }
            else {
                label(m_padArea, name.substr(0, space), "bigFont.fnt", {x, top}, .3f, ink, {.5f, .5f}, PAD_STEP - 2.f);
                label(m_padArea, name.substr(space + 1), "bigFont.fnt", {x, top - 9.f}, .3f, ink, {.5f, .5f}, PAD_STEP - 2.f);
            }
        };

        for (int slot = 0; slot < PER_PAGE; slot++) {
            int index = m_page * PER_PAGE + slot;
            if (index >= total) break;

            if (index == total - 1) {
                pad(slot, "Save new", "GJ_button_05.png", icon("GJ_plus3Btn_001.png", 14.f), WHITE, [this] { this->saveSelection(); });
                continue;
            }

            Kind kind;
            std::string name;
            if (isMine(index)) {
                auto const& preset = m_mine[index - builtIns().size()];
                auto base = findBuiltIn(preset.base);
                kind = base ? base->kind : Kind::Other;
                if (!base) {
                    for (auto const& obj : preset.objects) {
                        if (!obj.trigger) continue;
                        kind = kindForObject(obj.objectID);
                        break;
                    }
                }
                name = preset.name;
            }
            else {
                kind = builtIns()[index].kind;
                name = builtIns()[index].name;
            }
            bool active = index == m_selected;
            pad(
                slot, name, active ? "GJ_button_02.png" : "GJ_button_04.png", icon(kindIcon(kind), 25.f),
                active ? PICKED : WHITE,
                [this, index] {
                    // Wait a moment: this button is about to be replaced
                    Loader::get()->queueInMainThread([self = Ref(this), index] {
                        if (self->getParent()) self->select(index);
                    });
                }
            );
        }

        if (pages > 1) {
            auto turn = [this, pages](int by) {
                Loader::get()->queueInMainThread([self = Ref(this), pages, by] {
                    if (!self->getParent()) return;
                    self->m_page = (self->m_page + by + pages) % pages;
                    self->rebuildPads();
                });
            };
            float x = EDGE + PER_PAGE * PAD_STEP + 5.f;
            auto next = icon("GJ_arrow_03_001.png", 15.f);
            next->setFlipX(true);
            addButton(m_padArea, next, {x, PAD_Y + 9.f}, [turn] { turn(1); });
            addButton(m_padArea, icon("GJ_arrow_03_001.png", 15.f), {x, PAD_Y - 9.f}, [turn] { turn(-1); });
        }
    }

    void EffectsPopup::rebuildParams() {
        m_paramArea->removeAllChildren();
        auto menu = menuIn(m_paramArea);
        auto const& list = params();

        // Two columns, three rows
        for (size_t i = 0; i < list.size(); i++) {
            auto const& param = list[i];
            float x = PARAM_X + (i % 2) * PARAM_COLUMN;
            float y = PARAM_TOP - (i / 2) * PARAM_ROW;
            std::string id = param.id;
            label(m_paramArea, param.name, "bigFont.fnt", {x, y}, .33f, WHITE, {0.f, .5f}, 76.f);

            if (param.type == ParamType::Number || param.type == ParamType::Whole) {
                bool isWhole = param.type == ParamType::Whole;
                auto input = TextInput::create(36.f / .5f, "0", "bigFont.fnt");
                input->setScale(.5f);
                input->setMaxCharCount(7);
                input->setPosition({x + 178.f, y});
                m_paramArea->addChild(input, 3);

                auto slider = SliderNode::create([](SliderNode*, float) {});
                slider->setContentSize({76.f, 8.f});
                slider->setAnchorPoint({0.f, .5f});
                slider->setPosition({x + 80.f, y});
                slider->setMin(param.min);
                slider->setMax(param.max);
                slider->setSnapStep(isWhole ? 1.f : .05f);
                slider->linkTextInput(input, isWhole ? 0 : 2);
                slider->setValue(m_values.numbers[id]);
                slider->addSlideCallback("value"_spr, [this, id](float value) {
                    m_values.numbers[id] = value;
                    this->rememberValues();
                    this->redrawTimeline();
                });
                m_paramArea->addChild(slider, 3);
            }
            else if (param.type == ParamType::Toggle) {
                auto toggle = CCMenuItemExt::createTogglerWithStandardSprites(.5f, [this, id](CCMenuItemToggler* t) {
                    m_values.numbers[id] = t->isToggled() ? 0.f : 1.f;
                    this->rememberValues();
                    this->redrawTimeline();
                });
                toggle->toggle(m_values.on(id));
                toggle->setPosition({x + 88.f, y});
                menu->addChild(toggle);
            }
            else {
                auto current = m_values.color(id);
                auto swatch = CCSprite::createWithSpriteFrameName("GJ_colorBtn_001.png");
                swatch->setScale(.5f);
                swatch->setColor(current);
                auto button = CCMenuItemExt::createSpriteExtra(swatch, [this, id, swatch](auto) {
                    auto popup = ColorPickPopup::create(m_values.color(id));
                    popup->setCallback([self = Ref(this), id, target = Ref(swatch)](ccColor4B const& c) {
                        self->m_values.colors[id] = {c.r, c.g, c.b};
                        target->setColor({c.r, c.g, c.b});
                        self->rememberValues();
                        self->redrawTimeline();
                    });
                    popup->show();
                });
                button->setPosition({x + 88.f, y});
                menu->addChild(button);
            }
        }

        // Small actions under the settings
        if (isMine(m_selected)) {
            textButton(m_paramArea, "Rename", {PARAM_X, 84.f, 62.f, 16.f}, "GJ_button_04.png", [this] { this->renameMine(); });
            textButton(m_paramArea, "Delete", {PARAM_X + 66.f, 84.f, 62.f, 16.f}, "GJ_button_06.png", [this] { this->deleteMine(); });
        }
        else {
            textButton(m_paramArea, "Save as my preset", {PARAM_X, 84.f, 104.f, 16.f}, "GJ_button_04.png", [this] { this->saveTweaked(); });
            textButton(m_paramArea, "Reset", {PARAM_X + 108.f, 84.f, 50.f, 16.f}, "GJ_button_04.png", [this] {
                Loader::get()->queueInMainThread([self = Ref(this)] {
                    if (!self->getParent()) return;
                    self->m_values = defaultsFor(self->params());
                    self->rememberValues();
                    self->rebuildParams();
                    self->redrawTimeline();
                });
            });
        }
    }

    void EffectsPopup::redrawTimeline() {
        m_timeline->clear();
        m_timelineText->removeAllChildren();

        struct Block { Kind kind; float beat; float length; ccColor3B color; bool early; };
        std::vector<Block> blocks;
        if (auto base = builtIn()) {
            for (auto const& step : base->build(m_values)) {
                blocks.push_back({step.kind, step.beat, step.length, kindColor(step.kind), step.earlySetup});
            }
        }
        else if (isMine(m_selected)) {
            auto const& preset = m_mine[m_selected - builtIns().size()];
            float stretch = m_values.num("stretch");
            int repeat = std::clamp(static_cast<int>(std::round(m_values.num("repeat"))), 1, 32);
            for (int i = 0; i < repeat; i++) {
                for (auto const& obj : preset.objects) {
                    if (!obj.trigger || blocks.size() > 400) continue;
                    auto kind = kindForObject(obj.objectID);
                    blocks.push_back({
                        kind, i * m_values.num("gap") + obj.beat * stretch, obj.length * stretch, kindColor(kind), false
                    });
                }
            }
        }

        // Show at least a bar, and round up to whole bars
        float end = 4.f;
        for (auto const& block : blocks) end = std::max(end, block.beat + block.length);
        int beats = static_cast<int>(std::ceil(end / 4.f - .001f)) * 4;
        float perBeat = LINE_W / beats;

        int every = beats <= 16 ? 1 : beats <= 64 ? 4 : 16;
        for (int i = 0; i < beats; i += every) {
            float x = LINE_X + i * perBeat;
            bool bar = i % 4 == 0;
            rect(m_timeline, x, LINE_Y + 2.f, bar ? 1.f : .5f, LINE_H - 4.f, fill(WHITE, bar ? .45f : .18f));
            label(m_timelineText, std::to_string(i + 1), "bigFont.fnt", {x + 3.f, LINE_Y + LINE_H - 7.f}, .25f, WHITE);
        }

        std::vector<Kind> rows;
        for (auto const& block : blocks) {
            if (std::ranges::find(rows, block.kind) == rows.end()) rows.push_back(block.kind);
        }
        float rowH = std::min(17.f, (LINE_H - 15.f) / std::max<size_t>(rows.size(), 1));
        for (auto const& block : blocks) {
            if (block.early) continue;
            auto row = std::ranges::find(rows, block.kind) - rows.begin();
            float x = LINE_X + block.beat * perBeat;
            float w = std::clamp(block.length * perBeat, 2.f, std::max(2.f, LINE_X + LINE_W - x));
            float y = LINE_Y + LINE_H - 13.f - (row + 1) * rowH;
            // Bright where it hits, dimmer while it fades
            rect(m_timeline, x, y + 1.5f, w, rowH - 3.f, fill(block.color, .5f));
            rect(m_timeline, x, y + 1.5f, 2.f, rowH - 3.f, fill(block.color));
        }
        for (size_t i = 0; i < rows.size(); i++) {
            auto picture = icon(kindIcon(rows[i]), rowH - 1.f);
            picture->setPosition({27.f, LINE_Y + LINE_H - 13.f - (i + .5f) * rowH});
            m_timelineText->addChild(picture);
        }
    }

    void EffectsPopup::rememberValues() {
        if (isMine(m_selected)) {
            m_mine[m_selected - builtIns().size()].values = m_values;
            // Written to disk when the window closes or something is placed
            auto json = matjson::Value::array();
            for (auto const& preset : m_mine) json.push(preset.toJson());
            Mod::get()->setSavedValue("user-presets", json);
        }
        else {
            Mod::get()->setSavedValue("values-" + builtIns()[m_selected].id, valuesToJson(m_values));
        }
    }

    void EffectsPopup::saveTiming() {
        auto mod = Mod::get();
        auto all = mod->getSavedValue<matjson::Value>("timing", matjson::Value::object());
        auto mine = matjson::Value::object();
        mine["bpm"] = m_timing.bpm;
        mine["first"] = m_timing.firstBeat;
        all[std::string(m_editor->m_editorLayer->m_level->m_levelName)] = mine;
        mod->setSavedValue("timing", all);
        mod->setSavedValue<double>("last-bpm", m_timing.bpm);
    }

    void EffectsPopup::place() {
        auto base = builtIn();
        if (!base && isMine(m_selected) && !m_mine[m_selected - builtIns().size()].base.empty()) {
            Notification::create("This effect no longer exists", NotificationIcon::Error)->show();
            return;
        }
        auto result = base
            ? placeSteps(m_editor, base->build(m_values), m_timing)
            : placeUserPreset(m_editor, m_mine[m_selected - builtIns().size()], m_values, m_timing);

        if (!result) {
            Notification::create(result.unwrapErr(), NotificationIcon::Warning)->show();
            return;
        }
        int count = result.unwrap();
        Notification::create(
            fmt::format("Placed {} {}", count, count == 1 ? "object" : "objects"), NotificationIcon::Success
        )->show();
        this->onClose(nullptr);
    }

    void EffectsPopup::askName(std::string title, std::string start, geode::Function<void(std::string)> done) {
        if (auto popup = NamePopup::create(title, start, std::move(done))) popup->show();
    }

    void EffectsPopup::saveSelection() {
        auto captured = captureSelection(m_editor, "", m_timing.bpm);
        if (!captured) {
            Notification::create(captured.unwrapErr(), NotificationIcon::Warning)->show();
            return;
        }
        askName("Name your preset", "", [self = Ref(this), preset = captured.unwrap()](std::string name) mutable {
            preset.name = name;
            preset.values = defaultsFor(userPresetParams());
            self->m_mine.push_back(std::move(preset));
            saveUserPresets(self->m_mine);
            self->select(self->padCount() - 1);
        });
    }

    void EffectsPopup::saveTweaked() {
        auto base = builtIn();
        if (!base) return;
        askName("Name your preset", base->name, [self = Ref(this), id = base->id, values = m_values](std::string name) {
            UserPreset preset;
            preset.name = name;
            preset.base = id;
            preset.values = values;
            self->m_mine.push_back(std::move(preset));
            saveUserPresets(self->m_mine);
            self->select(self->padCount() - 1);
        });
    }

    void EffectsPopup::renameMine() {
        if (!isMine(m_selected)) return;
        size_t index = m_selected - builtIns().size();
        askName("Rename preset", m_mine[index].name, [self = Ref(this), index](std::string name) {
            if (index >= self->m_mine.size()) return;
            self->m_mine[index].name = name;
            saveUserPresets(self->m_mine);
            self->select(static_cast<int>(builtIns().size() + index));
        });
    }

    void EffectsPopup::deleteMine() {
        if (!isMine(m_selected)) return;
        size_t index = m_selected - builtIns().size();
        createQuickPopup(
            "Delete preset", fmt::format("Delete <cy>{}</c>? This can't be undone.", m_mine[index].name), "Cancel", "Delete",
            [self = Ref(this), index](auto, bool confirmed) {
                if (!confirmed || index >= self->m_mine.size()) return;
                self->m_mine.erase(self->m_mine.begin() + index);
                saveUserPresets(self->m_mine);
                self->select(static_cast<int>(builtIns().size() + index) - 1);
            }
        );
    }
}
