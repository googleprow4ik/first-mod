#include <Geode/Geode.hpp>
#include <Geode/modify/ColorSelectPopup.hpp>
#include <cstdio>
#include <vector>
#include <string>

using namespace geode::prelude;

static std::vector<std::string> const PRESETS = {
    "ff0000", "ff7f00", "ffff00", "7fff00", "00ff00",
    "00ff7f", "00ffff", "007fff", "0000ff", "7f00ff",
    "ff00ff", "ff007f", "ffffff", "d9d9d9", "a6a6a6",
    "7f7f7f", "595959", "333333", "1a1a1a", "000000"
};

static ccColor3B hexToColor(std::string const& hex) {
    unsigned int r = 255, g = 255, b = 255;
    std::sscanf(hex.c_str(), "%02x%02x%02x", &r, &g, &b);
    return ccColor3B{ static_cast<GLubyte>(r), static_cast<GLubyte>(g), static_cast<GLubyte>(b) };
}

static std::string colorToHex(ccColor3B c) {
    return fmt::format("{:02x}{:02x}{:02x}", c.r, c.g, c.b);
}

class $modify(GlitterColorPopup, ColorSelectPopup) {
    struct Fields {
        std::vector<CCNode*> savedBtns;
        float cx = 0.f;
        float cy = 0.f;
    };

    bool init(EffectGameObject* obj, CCArray* objs, ColorAction* action) {
        if (!ColorSelectPopup::init(obj, objs, action)) return false;
        if (!m_buttonMenu) return true;

        auto winSize = CCDirector::get()->getWinSize();
        m_fields->cx = winSize.width / 2.f;
        m_fields->cy = winSize.height / 2.f;
        float cx = m_fields->cx;
        float cy = m_fields->cy;

        // Готовые цвета справа от окна
        for (size_t i = 0; i < PRESETS.size(); i++) {
            float col = static_cast<float>(i % 2);
            float row = static_cast<float>(i / 2);
            this->addSwatch(PRESETS[i], ccp(cx + 232.f + col * 26.f, cy + 120.f - row * 26.f), false);
        }

        // Кнопка "+" и "Clear" слева от окна
        auto plus = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("+"), this, menu_selector(GlitterColorPopup::onSaveColor)
        );
        plus->setScale(0.5f);
        plus->setPosition(m_buttonMenu->convertToNodeSpace(ccp(cx - 245.f, cy + 130.f)));
        m_buttonMenu->addChild(plus);

        auto clear = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Clear"), this, menu_selector(GlitterColorPopup::onClearColors)
        );
        clear->setScale(0.4f);
        clear->setPosition(m_buttonMenu->convertToNodeSpace(ccp(cx - 245.f, cy - 100.f)));
        m_buttonMenu->addChild(clear);

        this->rebuildSaved();
        return true;
    }

    void addSwatch(std::string const& hex, CCPoint worldPos, bool saved) {
        auto spr = CCSprite::createWithSpriteFrameName("square02_001.png");
        spr->setColor(hexToColor(hex));
        spr->setScale(22.f / spr->getContentSize().width);

        auto btn = CCMenuItemSpriteExtra::create(
            spr, this, menu_selector(GlitterColorPopup::onSwatch)
        );
        btn->setUserObject("glitter-hex", CCString::create(hex));
        btn->setPosition(m_buttonMenu->convertToNodeSpace(worldPos));
        m_buttonMenu->addChild(btn);

        if (saved) m_fields->savedBtns.push_back(btn);
    }

    void rebuildSaved() {
        for (auto node : m_fields->savedBtns) node->removeFromParent();
        m_fields->savedBtns.clear();

        auto saved = Mod::get()->getSavedValue<std::vector<std::string>>("saved-colors", {});
        float cx = m_fields->cx;
        float cy = m_fields->cy;
        for (size_t i = 0; i < saved.size() && i < 12; i++) {
            float col = static_cast<float>(i % 2);
            float row = static_cast<float>(i / 2);
            this->addSwatch(saved[i], ccp(cx - 245.f + col * 26.f, cy + 100.f - row * 26.f), true);
        }
    }

    void onSwatch(CCObject* sender) {
        auto node = static_cast<CCNode*>(sender);
        auto str = static_cast<CCString*>(node->getUserObject("glitter-hex"));
        if (!str) return;
        auto color = hexToColor(str->getCString());
        m_colorPicker->setColorValue(color);
        this->colorValueChanged(color);
    }

    void onSaveColor(CCObject*) {
        auto hex = colorToHex(m_colorPicker->getColorValue());
        auto saved = Mod::get()->getSavedValue<std::vector<std::string>>("saved-colors", {});
        std::erase(saved, hex);
        saved.insert(saved.begin(), hex);
        if (saved.size() > 12) saved.resize(12);
        Mod::get()->setSavedValue("saved-colors", saved);
        this->rebuildSaved();
    }

    void onClearColors(CCObject*) {
        Mod::get()->setSavedValue("saved-colors", std::vector<std::string>{});
        this->rebuildSaved();
    }
};
