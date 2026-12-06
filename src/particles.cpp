#include <Geode/Geode.hpp>
#include <Geode/modify/CreateParticlePopup.hpp>
#include <algorithm>
#include <cctype>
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
        this->refresh();
        Notification::create(
            fmt::format("Particle preset \"{}\" saved", name), NotificationIcon::Success
        )->show();
    }

    void onSave(CCObject*) {
        if (!m_owner || !m_owner->m_targetObject) {
            Notification::create("No particle object found", NotificationIcon::Error)->show();
            return;
        }
        std::string data = m_owner->m_targetObject->m_particleData;
        if (data.empty()) {
            Notification::create("The particle has no data yet", NotificationIcon::Error)->show();
            return;
        }
        this->addPreset(m_nameInput ? m_nameInput->getString() : std::string(), data);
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
    }

    void onLoad(CCObject* sender) {
        size_t idx = static_cast<size_t>(static_cast<CCNode*>(sender)->getTag());
        if (idx >= m_data.size() || !m_owner) return;
        std::string data = m_data[idx];

        // Собираем все выбранные партиклы
        std::vector<Ref<ParticleGameObject>> targets;
        if (m_owner->m_targetObject) targets.push_back(m_owner->m_targetObject);
        if (m_owner->m_targetObjects) {
            for (auto obj : CCArrayExt<CCObject*>(m_owner->m_targetObjects)) {
                auto p = typeinfo_cast<ParticleGameObject*>(obj);
                if (!p) continue;
                bool dup = false;
                for (auto& e : targets) {
                    if (e.data() == p) dup = true;
                }
                if (!dup) targets.push_back(p);
            }
        }
        if (targets.empty()) {
            Notification::create("No particle object found", NotificationIcon::Error)->show();
            return;
        }

        Ref<ParticleGameObject> first = targets.front();

        // Закрываем окно игры (оно запишет свои значения), потом применяем пресет
        // и открываем окно заново, чтобы ползунки показали новые значения
        m_owner->onClose(nullptr);
        m_owner = nullptr;

        for (auto& t : targets) t->setParticleString(data);

        auto arr = CCArray::create();
        for (auto& t : targets) arr->addObject(t);
        if (auto popup = CreateParticlePopup::create(first, arr)) popup->show();

        Notification::create(
            fmt::format("Preset \"{}\" applied", m_names[idx]), NotificationIcon::Success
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

// ---------- Кнопка и масштаб в окне партиклов ----------

class $modify(PresetParticlePopup, CreateParticlePopup) {
    bool init(ParticleGameObject* object, CCArray* objects, std::string str) {
        if (!CreateParticlePopup::init(object, objects, str)) return false;

        // Компактнее: уменьшаем всё окно
        float scale = static_cast<float>(Mod::get()->getSettingValue<int64_t>("particle-popup-scale")) / 100.f;
        if (m_mainLayer && scale < 0.99f) {
            m_mainLayer->setScale(scale);
        }

        // Кнопка библиотеки пресетов
        if (m_buttonMenu) {
            auto winSize = CCDirector::get()->getWinSize();
            float offX = static_cast<float>(Mod::get()->getSettingValue<int64_t>("particle-button-x"));
            float offY = static_cast<float>(Mod::get()->getSettingValue<int64_t>("particle-button-y"));

            auto spr = ButtonSprite::create("Presets");
            spr->setScale(0.5f);
            auto btn = CCMenuItemSpriteExtra::create(
                spr, this, menu_selector(PresetParticlePopup::onPresets)
            );
            CCPoint world = ccp(winSize.width / 2.f + offX, winSize.height / 2.f + offY);
            btn->setPosition(m_buttonMenu->convertToNodeSpace(world));
            m_buttonMenu->addChild(btn);
        }

        return true;
    }

    void onPresets(CCObject*) {
        if (auto popup = ParticlePresetsPopup::create(this)) popup->show();
    }
};
