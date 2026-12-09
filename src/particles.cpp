#include <Geode/Geode.hpp>
#include <Geode/modify/CreateParticlePopup.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <typeinfo>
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

// ---------- Описание раскладки окна ----------

static CCPoint worldPosOf(CCNode* n) {
    auto p = n->getParent();
    return p ? p->convertToWorldSpace(n->getPosition()) : n->getPosition();
}

static std::string classNameOf(CCObject* o) {
    return o ? std::string(typeid(*o).name()) : std::string("null");
}

static void dumpNode(std::string& out, CCNode* n, int depth) {
    CCPoint p = worldPosOf(n);
    std::string extra;
    if (auto label = typeinfo_cast<CCLabelBMFont*>(n)) {
        extra = fmt::format(" text=\"{}\"", label->getString());
    }
    out += fmt::format(
        "{}{} pos=({:.0f},{:.0f}) scale={:.2f} vis={} size=({:.0f}x{:.0f}) kids={}{}\n",
        std::string(static_cast<size_t>(depth) * 2, ' '), classNameOf(n), p.x, p.y, n->getScale(),
        n->isVisible() ? 1 : 0, n->getContentSize().width, n->getContentSize().height,
        n->getChildrenCount(), extra
    );
}

static void dumpChildren(std::string& out, CCNode* n, size_t maxItems, int depth) {
    auto kids = n->getChildren();
    if (!kids) return;
    size_t i = 0;
    for (auto child : CCArrayExt<CCNode*>(kids)) {
        if (!child) continue;
        if (i++ >= maxItems) {
            out += std::string(static_cast<size_t>(depth) * 2, ' ') + "...\n";
            break;
        }
        dumpNode(out, child, depth);
    }
}

static void dumpArray(std::string& out, char const* title, CCArray* arr, size_t maxItems) {
    out += fmt::format("{}: count={}\n", title, arr ? arr->count() : 0);
    if (!arr) return;
    size_t i = 0;
    for (auto obj : CCArrayExt<CCObject*>(arr)) {
        if (i++ >= maxItems) {
            out += "  ...\n";
            break;
        }
        if (auto n = typeinfo_cast<CCNode*>(obj)) dumpNode(out, n, 1);
        else out += fmt::format("  (not a node) {}\n", classNameOf(obj));
    }
}

static CCNode* nodeAt(CCArray* arr, int index) {
    if (!arr || index < 0 || index >= static_cast<int>(arr->count())) return nullptr;
    return typeinfo_cast<CCNode*>(arr->objectAtIndex(static_cast<unsigned int>(index)));
}

static std::string buildLayoutDump(CreateParticlePopup* popup) {
    std::string out;
    auto winSize = CCDirector::get()->getWinSize();
    out += fmt::format("winSize={:.0f}x{:.0f}\n", winSize.width, winSize.height);

    out += "mainLayer children:\n";
    if (popup->m_mainLayer) dumpChildren(out, popup->m_mainLayer, 40, 1);

    for (int p = 0; p < 4; p++) {
        out += fmt::format("\n=== page {} ===\n", p);

        if (auto n = nodeAt(popup->m_pageNodes, p)) {
            out += "pageNode: ";
            dumpNode(out, n, 0);
            dumpChildren(out, n, 6, 1);
        } else {
            out += "pageNode: none\n";
        }

        if (auto n = nodeAt(popup->m_pageMenus, p)) {
            out += "pageMenu: ";
            dumpNode(out, n, 0);
            dumpChildren(out, n, 10, 1);
        } else {
            out += "pageMenu: none\n";
        }

        CCArray* objs = nullptr;
        if (popup->m_pageObjectArrays && p < static_cast<int>(popup->m_pageObjectArrays->count())) {
            objs = typeinfo_cast<CCArray*>(popup->m_pageObjectArrays->objectAtIndex(static_cast<unsigned int>(p)));
        }
        dumpArray(out, "pageObjects", objs, 20);

        if (auto n = nodeAt(popup->m_pageButtons, p)) {
            out += "tabButton: ";
            dumpNode(out, n, 0);
        }
    }
    return out;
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

// ---------- Компактный режим: 4 вкладки превращаются в 2 ----------

static constexpr float BLOCK_REF_X = 196.f;   // левый верхний угол области со строками
static constexpr float BLOCK_REF_Y = 258.f;
static constexpr float BLOCK_SCALE = 0.5f;    // строки и сетка текстур уменьшаются вдвое

static bool inBlockRegion(CCPoint p) {
    return p.x >= 190.f && p.x <= 520.f && p.y >= 10.f && p.y <= 266.f;
}

static CCPoint mapBlock(CCPoint w, float originX, float originY) {
    return ccp(
        originX + (w.x - BLOCK_REF_X) * BLOCK_SCALE,
        originY + (w.y - BLOCK_REF_Y) * BLOCK_SCALE
    );
}

// Вкладка Behavior это страницы 0 и 2, вкладка Appearance это страницы 1 и 3
static int groupOfPage(int page) {
    return (page == 0 || page == 2) ? 0 : 1;
}

static std::string lowerLabelText(CCLabelBMFont* label) {
    std::string s = label ? std::string(label->getString()) : std::string();
    for (auto& c : s) {
        if (c == '\n') c = ' ';
        else c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

// Опции, которые относятся к внешнему виду. Всё остальное считается поведением.
static bool isAppearanceOption(std::string const& text) {
    static char const* keys[] = { "additive", "start size", "start spin", "obj color", "rgb" };
    for (auto k : keys) {
        if (text.find(k) != std::string::npos) return true;
    }
    return false;
}

struct TogglePair {
    CCNode* toggle = nullptr;
    CCLabelBMFont* label = nullptr;
    int page = 0;
    std::string text;
};

// Находим пары "переключатель + подпись справа от него"
static void collectPairs(CCArray* arr, int page, std::vector<TogglePair>& out) {
    if (!arr) return;

    std::vector<CCNode*> toggles;
    std::vector<CCLabelBMFont*> labels;
    for (auto obj : CCArrayExt<CCObject*>(arr)) {
        if (auto t = typeinfo_cast<CCMenuItemToggler*>(obj)) toggles.push_back(t);
        else if (auto l = typeinfo_cast<CCLabelBMFont*>(obj)) labels.push_back(l);
    }

    for (auto t : toggles) {
        CCPoint pt = worldPosOf(t);
        CCLabelBMFont* best = nullptr;
        float bestDx = 1e9f;
        for (auto l : labels) {
            CCPoint pl = worldPosOf(l);
            float dx = pl.x - pt.x;
            if (std::fabs(pl.y - pt.y) < 2.5f && dx > 5.f && dx < 40.f && dx < bestDx) {
                best = l;
                bestDx = dx;
            }
        }
        TogglePair tp;
        tp.toggle = t;
        tp.label = best;
        tp.page = page;
        tp.text = lowerLabelText(best);
        out.push_back(tp);
    }
}

// Запись об изменении, чтобы всё можно было вернуть назад
struct LayoutAction {
    int kind = 0;            // 0: перенос и масштаб, 1: смена родителя
    Ref<CCNode> node;
    CCPoint pos = {0.f, 0.f};
    float scale = 1.f;
    Ref<CCNode> parent;
    int z = 0;
};

// ---------- Кнопки и компактный режим в окне партиклов ----------

class $modify(PresetParticlePopup, CreateParticlePopup) {
    struct Fields {
        bool compact = false;
        std::vector<LayoutAction> actions;
        std::map<CCNode*, int> groupOverride; // 0 = Behavior, 1 = Appearance
        std::set<CCNode*> icons;
        bool tabWasVisible[4] = {true, true, true, true};
        ButtonSprite* modeSpr = nullptr;
    };

    bool init(ParticleGameObject* object, CCArray* objects, std::string str) {
        if (!CreateParticlePopup::init(object, objects, str)) return false;

        if (m_buttonMenu) {
            auto winSize = CCDirector::get()->getWinSize();
            float offX = static_cast<float>(Mod::get()->getSettingValue<int64_t>("particle-button-x"));
            float offY = static_cast<float>(Mod::get()->getSettingValue<int64_t>("particle-button-y"));
            float baseX = winSize.width / 2.f + offX - 8.f;
            float baseY = winSize.height / 2.f + offY;

            // Presets
            auto spr = ButtonSprite::create("Presets");
            spr->setScale(0.35f);
            auto btn = CCMenuItemSpriteExtra::create(
                spr, this, menu_selector(PresetParticlePopup::onPresets)
            );
            btn->setPosition(m_buttonMenu->convertToNodeSpace(ccp(baseX, baseY)));
            m_buttonMenu->addChild(btn);

            // Info
            auto infoSpr = ButtonSprite::create("Info");
            infoSpr->setScale(0.35f);
            auto infoBtn = CCMenuItemSpriteExtra::create(
                infoSpr, this, menu_selector(PresetParticlePopup::onLayoutInfo)
            );
            infoBtn->setPosition(m_buttonMenu->convertToNodeSpace(ccp(baseX + 42.f, baseY)));
            m_buttonMenu->addChild(infoBtn);

            // 2 TABS / CLASSIC
            auto modeSpr = ButtonSprite::create("2 TABS");
            modeSpr->setScale(0.35f);
            m_fields->modeSpr = modeSpr;
            auto modeBtn = CCMenuItemSpriteExtra::create(
                modeSpr, this, menu_selector(PresetParticlePopup::onToggleCompact)
            );
            modeBtn->setPosition(m_buttonMenu->convertToNodeSpace(ccp(baseX + 82.f, baseY)));
            m_buttonMenu->addChild(modeBtn);
        }

        if (Mod::get()->getSavedValue<bool>("particle-compact", true)) {
            this->enableCompact();
        }
        return true;
    }

    // Переключение вкладок: после обычной логики игры показываем вторую страницу пары
    void onPage(CCObject* sender) {
        CreateParticlePopup::onPage(sender);
        if (m_fields->compact) this->applyCompactVisibility();
    }

    CCNode* pageNodeOf(int p) {
        return nodeAt(m_pageNodes, p);
    }

    CCArray* pageObjectsOf(int p) {
        if (!m_pageObjectArrays || p < 0 || p >= static_cast<int>(m_pageObjectArrays->count())) return nullptr;
        return typeinfo_cast<CCArray*>(m_pageObjectArrays->objectAtIndex(static_cast<unsigned int>(p)));
    }

    // Переносит элемент в нужную точку экрана и меняет масштаб, запоминая прежнее состояние
    void relocate(CCNode* n, CCPoint worldTarget, float factor) {
        if (!n || !n->getParent()) return;
        LayoutAction a;
        a.kind = 0;
        a.node = n;
        a.pos = n->getPosition();
        a.scale = n->getScale();
        m_fields->actions.push_back(a);

        n->setPosition(n->getParent()->convertToNodeSpace(worldTarget));
        n->setScale(n->getScale() * factor);
    }

    // Переносит подпись в другой узел, не меняя её положения на экране
    void reparent(CCNode* n, CCNode* newParent) {
        auto oldParent = n ? n->getParent() : nullptr;
        if (!n || !newParent || !oldParent || oldParent == newParent) return;

        CCPoint w = worldPosOf(n);
        LayoutAction a;
        a.kind = 1;
        a.node = n;
        a.parent = oldParent;
        a.z = n->getZOrder();
        m_fields->actions.push_back(a);

        Ref<CCNode> keep = n;
        n->removeFromParent();
        newParent->addChild(n, a.z);
        n->setPosition(newParent->convertToNodeSpace(w));
    }

    void placePair(
        TogglePair const& tp, CCPoint target, float factor,
        std::set<CCNode*>& done, int group, CCNode* adoptInto
    ) {
        CCPoint tw = worldPosOf(tp.toggle);
        CCPoint lw = tp.label ? worldPosOf(tp.label) : tw;

        m_fields->groupOverride[tp.toggle] = group;
        if (done.insert(tp.toggle).second) this->relocate(tp.toggle, target, factor);

        if (tp.label) {
            m_fields->groupOverride[tp.label] = group;
            if (adoptInto) this->reparent(tp.label, adoptInto);
            if (done.insert(tp.label).second) {
                this->relocate(tp.label, ccp(
                    target.x + (lw.x - tw.x) * factor,
                    target.y + (lw.y - tw.y) * factor
                ), factor);
            }
        }
    }

    void applyCompactLayout() {
auto& f = *m_fields.operator->();
        f.actions.clear();
        f.groupOverride.clear();
        f.icons.clear();
        for (auto b : m_particleButtons) f.icons.insert(b);

        std::set<CCNode*> done;

        // 1. Переключатели с подписями
        std::vector<TogglePair> pairs;
        for (int p = 0; p < 4; p++) collectPairs(this->pageObjectsOf(p), p, pairs);

        std::vector<TogglePair> stripA, stripB, optBehavior, optAppearance;
        for (auto& tp : pairs) {
            CCPoint w = worldPosOf(tp.toggle);
            if (w.x < 190.f) {
                if (tp.page == 0 || tp.page == 2) stripA.push_back(tp);
                else if (tp.page == 3) stripB.push_back(tp);
                continue;
            }
            if (tp.page == 2) {
                if (isAppearanceOption(tp.text)) optAppearance.push_back(tp);
                else optBehavior.push_back(tp);
            }
        }

        auto order = [](TogglePair const& a, TogglePair const& b) {
            if (a.page != b.page) return a.page < b.page;
            return worldPosOf(a.toggle).y > worldPosOf(b.toggle).y;
        };
        std::sort(stripA.begin(), stripA.end(), order);
        std::sort(stripB.begin(), stripB.end(), order);

        CCNode* page1 = this->pageNodeOf(1);

        // Ряд переключателей внизу: Gravity, Radius, Free, Relative, Grouped (Behavior)
        for (size_t i = 0; i < stripA.size(); i++) {
            this->placePair(stripA[i], ccp(204.f + 62.f * static_cast<float>(i), 124.f), 0.75f, done, 0, nullptr);
        }
        // Perf Log (Appearance)
        for (size_t i = 0; i < stripB.size(); i++) {
            this->placePair(stripB[i], ccp(204.f + 62.f * static_cast<float>(i), 124.f), 0.75f, done, 1, nullptr);
        }

        // Сетки опций, по 4 в столбце
        for (size_t i = 0; i < optBehavior.size(); i++) {
            size_t col = i / 4, row = i % 4;
            this->placePair(
                optBehavior[i],
                ccp(204.f + 112.f * static_cast<float>(col), 104.f - 18.f * static_cast<float>(row)),
                0.75f, done, 0, nullptr
            );
        }
        for (size_t i = 0; i < optAppearance.size(); i++) {
            size_t col = i / 4, row = i % 4;
            this->placePair(
                optAppearance[i],
                ccp(204.f + 112.f * static_cast<float>(col), 104.f - 18.f * static_cast<float>(row)),
                0.75f, done, 1, page1
            );
        }

        // Кнопка Info рядом с Perf Log (страница Texture)
        if (auto arr3 = this->pageObjectsOf(3)) {
            for (auto obj : CCArrayExt<CCObject*>(arr3)) {
                auto n = typeinfo_cast<CCNode*>(obj);
                if (!n || done.count(n) || f.icons.count(n)) continue;
                if (worldPosOf(n).x < 190.f) {
                    done.insert(n);
                    this->relocate(n, ccp(204.f + 62.f * static_cast<float>(stripB.size()), 124.f), 0.75f);
                }
            }
        }

        // 2. Строки с ползунками и сетка текстур: уменьшаем вдвое и ставим в две колонки
        auto handleBlock = [&](CCNode* n, float ox, float oy) {
            if (!n || done.count(n)) return;
            if (typeinfo_cast<CCMenu*>(n)) return;
            CCPoint w = worldPosOf(n);
            if (!inBlockRegion(w)) return;
            done.insert(n);
            this->relocate(n, mapBlock(w, ox, oy), BLOCK_SCALE);
        };

        float colX[4] = {196.f, 196.f, 353.f, 353.f}; // страницы 0 и 1 слева, 2 и 3 справа
        for (int p = 0; p < 4; p++) {
            if (auto pn = this->pageNodeOf(p)) {
                if (auto kids = pn->getChildren()) {
                    for (auto child : CCArrayExt<CCNode*>(kids)) handleBlock(child, colX[p], BLOCK_REF_Y);
                }
            }
            if (auto arr = this->pageObjectsOf(p)) {
                for (auto obj : CCArrayExt<CCObject*>(arr)) {
                    handleBlock(typeinfo_cast<CCNode*>(obj), colX[p], BLOCK_REF_Y);
                }
            }
        }

        // 3. Вкладки: остаются две, с понятными названиями
        for (int i = 0; i < 4; i++) {
            auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(nodeAt(m_pageButtons, i));
            if (!btn) continue;
            f.tabWasVisible[i] = btn->isVisible();
            if (i < 2) {
                this->relocate(btn, ccp(i == 0 ? 250.f : 314.f, 275.f), 1.f);
                if (auto spr = typeinfo_cast<ButtonSprite*>(btn->getNormalImage())) {
                    spr->setString(i == 0 ? "Behavior" : "Appearance");
                }
            } else {
                btn->setVisible(false);
            }
        }
    }

    void revertCompactLayout() {
auto& f = *m_fields.operator->();
        for (auto it = f.actions.rbegin(); it != f.actions.rend(); ++it) {
            if (it->kind == 0) {
                it->node->setPosition(it->pos);
                it->node->setScale(it->scale);
            } else if (it->parent) {
                CCPoint w = worldPosOf(it->node);
                Ref<CCNode> keep = it->node;
                it->node->removeFromParent();
                it->parent->addChild(it->node, it->z);
                it->node->setPosition(it->parent->convertToNodeSpace(w));
            }
        }
        f.actions.clear();
        f.groupOverride.clear();

        static char const* names[4] = {"Motion", "Visual", "Extra", "Texture"};
        for (int i = 0; i < 4; i++) {
            auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(nodeAt(m_pageButtons, i));
            if (!btn) continue;
            btn->setVisible(f.tabWasVisible[i]);
            if (auto spr = typeinfo_cast<ButtonSprite*>(btn->getNormalImage())) {
                spr->setString(names[i]);
            }
        }
    }

    // Показываем обе страницы активной вкладки
    void applyCompactVisibility() {
        int active = groupOfPage(m_page);
        for (int q = 0; q < 4; q++) {
            if (auto pn = this->pageNodeOf(q)) pn->setVisible(groupOfPage(q) == active);

            auto arr = this->pageObjectsOf(q);
            if (!arr) continue;
            for (auto obj : CCArrayExt<CCObject*>(arr)) {
                auto n = typeinfo_cast<CCNode*>(obj);
                if (!n || m_fields->icons.count(n)) continue;

                int g = groupOfPage(q);
                auto it = m_fields->groupOverride.find(n);
                if (it != m_fields->groupOverride.end()) g = it->second;
                n->setVisible(g == active);
            }
        }
        this->refreshTextureIcons(active == 1);
    }

    void refreshTextureIcons(bool show) {
        if (!show) {
            for (auto n : m_fields->icons) n->setVisible(false);
            return;
        }

        this->applyTexturePage();

        size_t visible = 0;
        for (auto n : m_fields->icons) {
            if (n->isVisible()) visible++;
        }
        // Запасной вариант, если игра не показала значки сама: 11 столбцов на 8 рядов
        if (visible == 0 && !m_particleButtons.empty()) {
            size_t per = 88;
            size_t start = static_cast<size_t>(std::max(0, m_texturePage)) * per;
            for (size_t i = 0; i < m_particleButtons.size(); i++) {
                m_particleButtons[i]->setVisible(i >= start && i < start + per);
            }
        }
    }

    void enableCompact() {
        if (m_fields->compact) return;

        // Страницы Extra и Texture входят в две новые вкладки
        if (m_page == 2 || m_page == 3) {
            if (auto btn = nodeAt(m_pageButtons, m_page == 2 ? 0 : 1)) this->onPage(btn);
        }

        this->applyCompactLayout();
        m_fields->compact = true;
        this->applyCompactVisibility();

        if (m_fields->modeSpr) m_fields->modeSpr->setString("CLASSIC");
    }

    void disableCompact() {
        if (!m_fields->compact) return;
        m_fields->compact = false;
        this->revertCompactLayout();

        // Обычная видимость: показана только текущая страница
        for (int q = 0; q < 4; q++) {
            if (auto pn = this->pageNodeOf(q)) pn->setVisible(q == m_page);

            auto arr = this->pageObjectsOf(q);
            if (!arr) continue;
            for (auto obj : CCArrayExt<CCObject*>(arr)) {
                auto n = typeinfo_cast<CCNode*>(obj);
                if (!n || m_fields->icons.count(n)) continue;
                n->setVisible(q == m_page);
            }
        }
        this->refreshTextureIcons(m_page == 3);

        if (m_fields->modeSpr) m_fields->modeSpr->setString("2 TABS");
    }

    void onToggleCompact(CCObject*) {
        if (m_fields->compact) this->disableCompact();
        else this->enableCompact();
        Mod::get()->setSavedValue("particle-compact", m_fields->compact);
    }

    void onPresets(CCObject*) {
        if (auto popup = ParticlePresetsPopup::create(this)) popup->show();
    }

    void onLayoutInfo(CCObject*) {
        std::string dump = buildLayoutDump(this);
        log::info("{}", dump);
        utils::clipboard::write(dump);
        Notification::create(
            "Layout info copied. Paste it into the chat (Cmd+V)", NotificationIcon::Success
        )->show();
    }
};

// END OF FILE - nothing below this line
