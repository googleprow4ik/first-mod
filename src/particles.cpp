#include <Geode/Geode.hpp>
#include <Geode/modify/CreateParticlePopup.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

using namespace geode::prelude;

// ---------- Вспомогательное ----------

static std::string trimText(std::string s) {
    auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
    s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
    return s;
}

static std::string cutText(std::string const& s, size_t n) {
    if (s.size() <= n) return s;
    return s.substr(0, n - 3) + "...";
}

// Защита от мусора: пропускаем только символы, которые бывают в строках партиклов
static bool validParticleString(std::string const& s) {
    if (s.size() < 20 || s.size() > 30000) return false;
    for (unsigned char c : s) {
        bool ok = std::isalnum(c) || c == '.' || c == '-' || c == '+' ||
                  c == '_' || c == '=' || c == '/' || c == ',';
        if (!ok) return false;
    }
    return true;
}

static std::vector<std::string> savedNames() {
    return Mod::get()->getSavedValue<std::vector<std::string>>("particle-preset-names", {});
}

static std::vector<std::string> savedData() {
    return Mod::get()->getSavedValue<std::vector<std::string>>("particle-preset-data", {});
}

static void storePresets(std::vector<std::string> const& names, std::vector<std::string> const& data) {
    Mod::get()->setSavedValue("particle-preset-names", names);
    Mod::get()->setSavedValue("particle-preset-data", data);
}

// Все выбранные партиклы из окна игры
static std::vector<Ref<ParticleGameObject>> collectTargets(CreateParticlePopup* popup) {
    std::vector<Ref<ParticleGameObject>> targets;
    if (!popup) return targets;

    if (popup->m_targetObject) targets.push_back(popup->m_targetObject);
    if (popup->m_targetObjects) {
        for (auto obj : CCArrayExt<CCObject*>(popup->m_targetObjects)) {
            auto p = typeinfo_cast<ParticleGameObject*>(obj);
            if (!p) continue;
            bool dup = false;
            for (auto& e : targets) {
                if (e.data() == p) dup = true;
            }
            if (!dup) targets.push_back(p);
        }
    }
    return targets;
}

// Открывает окно партиклов заново (оно читает значения из объектов)
static void reopenParticlePopup(std::vector<Ref<ParticleGameObject>> const& targets) {
    if (targets.empty()) return;

    Ref<ParticleGameObject> first = targets.front();
    auto arr = CCArray::create();
    for (auto& t : targets) arr->addObject(t);

    if (auto popup = CreateParticlePopup::create(first, arr)) popup->show();
}

// ---------- Окно библиотеки пресетов ----------

class ParticlePresetsPopup : public Popup {
protected:
    Ref<CreateParticlePopup> m_owner;
    std::vector<std::string> m_names;
    std::vector<std::string> m_data;
    std::vector<CCNode*> m_rows;
    TextInput* m_nameInput = nullptr;
    CCLabelBMFont* m_pageLabel = nullptr;
    size_t m_page = 0;
    static constexpr size_t PER_PAGE = 5;

    bool init(CreateParticlePopup* owner) {
        if (!Popup::init(380.f, 270.f)) return false;
        this->setTitle("Particle presets");
        m_owner = owner;

        m_nameInput = TextInput::create(170.f, "Preset name");
        m_nameInput->setMaxCharCount(30);
        m_mainLayer->addChildAtPosition(m_nameInput, Anchor::Center, {-70.f, 82.f});

        auto saveSpr = ButtonSprite::create("Save");
        saveSpr->setScale(0.6f);
        auto save = CCMenuItemSpriteExtra::create(saveSpr, this, menu_selector(ParticlePresetsPopup::onSave));
        m_buttonMenu->addChildAtPosition(save, Anchor::Center, {62.f, 82.f});

        auto impSpr = ButtonSprite::create("Import");
        impSpr->setScale(0.6f);
        auto imp = CCMenuItemSpriteExtra::create(impSpr, this, menu_selector(ParticlePresetsPopup::onImport));
        m_buttonMenu->addChildAtPosition(imp, Anchor::Center, {132.f, 82.f});

        auto prevSpr = ButtonSprite::create("<");
        prevSpr->setScale(0.6f);
        auto prev = CCMenuItemSpriteExtra::create(prevSpr, this, menu_selector(ParticlePresetsPopup::onPrev));
        m_buttonMenu->addChildAtPosition(prev, Anchor::Center, {-60.f, -108.f});

        auto nextSpr = ButtonSprite::create(">");
        nextSpr->setScale(0.6f);
        auto next = CCMenuItemSpriteExtra::create(nextSpr, this, menu_selector(ParticlePresetsPopup::onNext));
        m_buttonMenu->addChildAtPosition(next, Anchor::Center, {60.f, -108.f});

        m_pageLabel = CCLabelBMFont::create("1/1", "bigFont.fnt");
        m_pageLabel->setScale(0.45f);
        m_mainLayer->addChildAtPosition(m_pageLabel, Anchor::Center, {0.f, -108.f});

        this->refresh();
        return true;
    }

    size_t count() const {
        return std::min(m_names.size(), m_data.size());
    }

    void refresh() {
        for (auto node : m_rows) node->removeFromParent();
        m_rows.clear();

        m_names = savedNames();
        m_data = savedData();

        size_t total = this->count();
        size_t pages = std::max<size_t>(1, (total + PER_PAGE - 1) / PER_PAGE);
        if (m_page >= pages) m_page = pages - 1;

        size_t start = m_page * PER_PAGE;
        for (size_t i = 0; i < PER_PAGE && start + i < total; i++) {
            size_t idx = start + i;
            float y = 42.f - static_cast<float>(i) * 30.f;

            auto spr = ButtonSprite::create(cutText(m_names[idx], 30).c_str());
            float w = spr->getContentSize().width;
            spr->setScale(std::min(0.6f, 190.f / std::max(w, 1.f)));
            auto load = CCMenuItemSpriteExtra::create(spr, this, menu_selector(ParticlePresetsPopup::onLoad));
            load->setTag(static_cast<int>(idx));
            m_buttonMenu->addChildAtPosition(load, Anchor::Center, {-40.f, y});
            m_rows.push_back(load);

            auto copySpr = ButtonSprite::create("Copy");
            copySpr->setScale(0.45f);
            auto copy = CCMenuItemSpriteExtra::create(copySpr, this, menu_selector(ParticlePresetsPopup::onCopy));
            copy->setTag(static_cast<int>(idx));
            m_buttonMenu->addChildAtPosition(copy, Anchor::Center, {108.f, y});
            m_rows.push_back(copy);

            auto delSpr = ButtonSprite::create("X");
            delSpr->setScale(0.45f);
            auto del = CCMenuItemSpriteExtra::create(delSpr, this, menu_selector(ParticlePresetsPopup::onDelete));
            del->setTag(static_cast<int>(idx));
            m_buttonMenu->addChildAtPosition(del, Anchor::Center, {155.f, y});
            m_rows.push_back(del);
        }

        if (total == 0) {
            auto label = CCLabelBMFont::create(
                "No presets yet. Save the current particle\nor import one from the clipboard.",
                "bigFont.fnt"
            );
            label->setScale(0.35f);
            m_mainLayer->addChildAtPosition(label, Anchor::Center, {0.f, 10.f});
            m_rows.push_back(label);
        }

        if (m_pageLabel) {
            m_pageLabel->setString(fmt::format("{}/{}", m_page + 1, pages).c_str());
        }
    }

    // Добавляет пресет. Если имя уже есть, перезаписывает его.
    void addPreset(std::string name, std::string const& data) {
        auto names = savedNames();
        auto all = savedData();
        size_t total = std::min(names.size(), all.size());
        names.resize(total);
        all.resize(total);

        name = trimText(name);
        if (name.empty()) name = fmt::format("Preset {}", total + 1);

        bool replaced = false;
        for (size_t i = 0; i < total; i++) {
            if (names[i] == name) {
                all[i] = data;
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            names.push_back(name);
            all.push_back(data);
        }
        storePresets(names, all);
        Notification::create(
            fmt::format("Particle preset \"{}\" saved", name), NotificationIcon::Success
        )->show();
    }

    void onSave(CCObject*) {
        if (!m_owner) return;

        auto targets = collectTargets(m_owner);
        if (targets.empty()) {
            Notification::create("No particle object found", NotificationIcon::Error)->show();
            return;
        }
        std::string name = m_nameInput ? m_nameInput->getString() : std::string();

        // Закрываем окно игры: при закрытии оно записывает текущие значения ползунков в объект
        m_owner->onClose(nullptr);
        m_owner = nullptr;

        std::string data = targets.front()->m_particleData;
        if (data.empty()) {
            Notification::create("The particle has no data yet", NotificationIcon::Error)->show();
        } else {
            this->addPreset(name, data);
        }

        reopenParticlePopup(targets);
        this->onClose(nullptr);
    }

    void onImport(CCObject*) {
        std::string text = trimText(utils::clipboard::read());
        if (!validParticleString(text)) {
            Notification::create(
                "Clipboard does not contain a particle string", NotificationIcon::Error
            )->show();
            return;
        }
        this->addPreset(m_nameInput ? m_nameInput->getString() : std::string(), text);
        this->refresh();
    }

    void onLoad(CCObject* sender) {
        size_t idx = static_cast<size_t>(static_cast<CCNode*>(sender)->getTag());
        if (idx >= m_data.size() || !m_owner) return;
        std::string data = m_data[idx];
        std::string name = m_names[idx];

        auto targets = collectTargets(m_owner);
        if (targets.empty()) {
            Notification::create("No particle object found", NotificationIcon::Error)->show();
            return;
        }

        // Закрываем окно игры (оно запишет свои значения), потом применяем пресет
        // и открываем окно заново, чтобы ползунки показали новые значения
        m_owner->onClose(nullptr);
        m_owner = nullptr;

        for (auto& t : targets) t->setParticleString(data);
        reopenParticlePopup(targets);

        Notification::create(
            fmt::format("Preset \"{}\" applied", name), NotificationIcon::Success
        )->show();
        this->onClose(nullptr);
    }

    void onCopy(CCObject* sender) {
        size_t idx = static_cast<size_t>(static_cast<CCNode*>(sender)->getTag());
        if (idx >= m_data.size()) return;
        utils::clipboard::write(m_data[idx]);
        Notification::create("Preset copied to clipboard", NotificationIcon::Success)->show();
    }

    void onDelete(CCObject* sender) {
        size_t idx = static_cast<size_t>(static_cast<CCNode*>(sender)->getTag());
        auto names = savedNames();
        auto all = savedData();
        if (idx >= names.size() || idx >= all.size()) return;
        names.erase(names.begin() + static_cast<long>(idx));
        all.erase(all.begin() + static_cast<long>(idx));
        storePresets(names, all);
        this->refresh();
    }

    void onPrev(CCObject*) {
        if (m_page > 0) {
            m_page--;
            this->refresh();
        }
    }

    void onNext(CCObject*) {
        size_t pages = std::max<size_t>(1, (this->count() + PER_PAGE - 1) / PER_PAGE);
        if (m_page + 1 < pages) {
            m_page++;
            this->refresh();
        }
    }

public:
    static ParticlePresetsPopup* create(CreateParticlePopup* owner) {
        auto ret = new ParticlePresetsPopup();
        if (ret->init(owner)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// ---------- Простой режим: прячем колонки "+-" ----------

struct HiddenNode {
    Ref<CCNode> node;
    float scale;
};

static CCPoint worldPosOf(CCNode* n) {
    auto p = n->getParent();
    return p ? p->convertToWorldSpace(n->getPosition()) : n->getPosition();
}

// Ищем подписи "+-" и элементы управления (ползунки, поля, фоны полей).
// Меню (кнопки и переключатели) не трогаем.
static void gatherNodes(CCNode* node, std::vector<CCLabelBMFont*>& signs, std::vector<CCNode*>& controls) {
    auto kids = node->getChildren();
    if (!kids) return;
    for (auto obj : CCArrayExt<CCNode*>(kids)) {
        if (!obj) continue;
        if (typeinfo_cast<CCMenu*>(obj)) continue;

        if (auto label = typeinfo_cast<CCLabelBMFont*>(obj)) {
            std::string s = label->getString();
            if (s == "+-") signs.push_back(label);
            continue;
        }
        if (typeinfo_cast<Slider*>(obj) || typeinfo_cast<CCTextInputNode*>(obj) ||
            typeinfo_cast<CCScale9Sprite*>(obj)) {
            controls.push_back(obj);
            continue;
        }
        gatherNodes(obj, signs, controls);
    }
}

// ---------- Кнопки и компактность в окне партиклов ----------

class $modify(PresetParticlePopup, CreateParticlePopup) {
    struct Fields {
        std::vector<HiddenNode> hidden;
        bool simple = false;
        ButtonSprite* modeSpr = nullptr;
    };

    bool init(ParticleGameObject* object, CCArray* objects, std::string str) {
        if (!CreateParticlePopup::init(object, objects, str)) return false;
        if (!m_mainLayer) return true;

        auto winSize = CCDirector::get()->getWinSize();

        // Находим правые колонки "+-" (делаем до любых изменений размера)
        this->collectVarianceNodes();

        // Кнопки: Presets и Simple/Full на чёрном превью
        if (m_buttonMenu) {
            float offX = static_cast<float>(Mod::get()->getSettingValue<int64_t>("particle-button-x"));
            float offY = static_cast<float>(Mod::get()->getSettingValue<int64_t>("particle-button-y"));

            auto spr = ButtonSprite::create("Presets");
            spr->setScale(0.4f);
            auto btn = CCMenuItemSpriteExtra::create(
                spr, this, menu_selector(PresetParticlePopup::onPresets)
            );
            CCPoint world = ccp(winSize.width / 2.f + offX, winSize.height / 2.f + offY);
            btn->setPosition(m_buttonMenu->convertToNodeSpace(world));
            m_buttonMenu->addChild(btn);

            if (!m_fields->hidden.empty()) {
                auto modeSpr = ButtonSprite::create("Full");
                modeSpr->setScale(0.4f);
                m_fields->modeSpr = modeSpr;
                auto modeBtn = CCMenuItemSpriteExtra::create(
                    modeSpr, this, menu_selector(PresetParticlePopup::onToggleMode)
                );
                CCPoint world2 = ccp(winSize.width / 2.f + offX + 52.f, winSize.height / 2.f + offY);
                modeBtn->setPosition(m_buttonMenu->convertToNodeSpace(world2));
                m_buttonMenu->addChild(modeBtn);
            }
        }

        bool startSimple = Mod::get()->getSettingValue<bool>("particle-simple-default");
        this->applySimple(startSimple && !m_fields->hidden.empty());

        // Компактнее: уменьшаем окно вокруг центра экрана.
        // Масштабируем каждый элемент отдельно, чтобы анимация появления окна не сбросила размер.
        float scale = static_cast<float>(Mod::get()->getSettingValue<int64_t>("particle-popup-scale")) / 100.f;
        if (scale < 0.99f) {
            CCPoint center = ccp(winSize.width / 2.f, winSize.height / 2.f);
            auto kids = m_mainLayer->getChildren();
            if (kids) {
                for (auto child : CCArrayExt<CCNode*>(kids)) {
                    if (!child) continue;
                    child->setScale(child->getScale() * scale);
                    CCPoint p = child->getPosition();
                    child->setPosition({
                        center.x + (p.x - center.x) * scale,
                        center.y + (p.y - center.y) * scale
                    });
                }
            }
        }

        return true;
    }

    void collectVarianceNodes() {
        std::vector<CCLabelBMFont*> signs;
        std::vector<CCNode*> controls;
        gatherNodes(m_mainLayer, signs, controls);
        if (signs.empty()) return;

        float centerX = CCDirector::get()->getWinSize().width / 2.f;

        std::vector<float> rows;
        for (auto s : signs) rows.push_back(worldPosOf(s).y);

        auto consider = [&](CCNode* n) {
            CCPoint pos = worldPosOf(n);
            if (pos.x - centerX < 75.f) return; // только правая колонка
            for (float y : rows) {
                if (std::fabs(pos.y - y) < 3.5f) {
                    m_fields->hidden.push_back({ n, n->getScale() });
                    return;
                }
            }
        };

        for (auto s : signs) consider(s);
        for (auto c : controls) consider(c);
    }

    void applySimple(bool on) {
        m_fields->simple = on;
        for (auto& h : m_fields->hidden) {
            // Почти ноль вместо нуля, чтобы не ломать расчёт касаний
            h.node->setScale(on ? 0.0001f : h.scale);
        }
        if (m_fields->modeSpr) {
            m_fields->modeSpr->setString(on ? "Full" : "Simple");
        }
    }

    void onToggleMode(CCObject*) {
        this->applySimple(!m_fields->simple);
    }

    void onPresets(CCObject*) {
        if (auto popup = ParticlePresetsPopup::create(this)) popup->show();
    }
};

// END OF FILE - nothing below this line
