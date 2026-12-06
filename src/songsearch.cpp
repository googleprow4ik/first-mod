#include <Geode/Geode.hpp>
#include <Geode/modify/GJSongBrowser.hpp>
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

using namespace geode::prelude;

static std::string lowerText(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

static std::string trimText(std::string s) {
    auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
    s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
    return s;
}

// Полный список песен запоминаем при первом поиске
struct SongFilterState {
    std::vector<Ref<CCObject>> all;
    bool filtered = false;
};

static SongFilterState s_state;
static std::string s_lastQuery;

static bool songMatches(SongInfoObject* song, std::string const& query) {
    std::string hay = lowerText(
        std::string(song->m_songName) + " " + std::string(song->m_artistName) + " " +
        std::to_string(song->m_songID)
    );
    return hay.find(query) != std::string::npos;
}

// Возвращает число найденных песен или -1, если поиск здесь невозможен
static int applySongFilter(GJSongBrowser* browser, std::string const& query) {
    if (!browser || !browser->m_downloadedSongs) return -1;

    // Защита: если игра отдаёт общий массив менеджера, его менять нельзя
    if (browser->m_downloadedSongs == MusicDownloadManager::sharedState()->getDownloadedSongs()) {
        return -1;
    }

    std::string q = lowerText(trimText(query));

    if (!s_state.filtered) {
        s_state.all.clear();
        for (auto obj : CCArrayExt<CCObject*>(browser->m_downloadedSongs)) {
            s_state.all.push_back(obj);
        }
    }
    if (q.empty() && !s_state.filtered) return static_cast<int>(s_state.all.size());

    browser->m_downloadedSongs->removeAllObjects();
    int count = 0;
    for (auto const& o : s_state.all) {
        auto song = typeinfo_cast<SongInfoObject*>(o.data());
        if (!song) continue;
        if (q.empty() || songMatches(song, q)) {
            browser->m_downloadedSongs->addObject(song);
            count++;
        }
    }

    s_state.filtered = !q.empty();
    if (!s_state.filtered) s_state.all.clear();

    browser->loadPage(0);
    return count;
}

// ---------- Окно поиска ----------

class SongSearchPopup : public Popup {
protected:
    Ref<GJSongBrowser> m_browser;
    CCLabelBMFont* m_info = nullptr;
    TextInput* m_input = nullptr;

    bool init(GJSongBrowser* browser) {
        if (!Popup::init(300.f, 140.f)) return false;
        this->setTitle("Search downloaded songs");
        m_browser = browser;

        m_input = TextInput::create(240.f, "Name, artist or ID...");
        m_input->setCallback([this](std::string const& text) {
            this->onTyped(text);
        });
        m_input->setString(s_lastQuery);
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, {0.f, 15.f});

        m_info = CCLabelBMFont::create("", "bigFont.fnt");
        m_info->setScale(0.4f);
        m_mainLayer->addChildAtPosition(m_info, Anchor::Center, {0.f, -18.f});

        auto clearSpr = ButtonSprite::create("Clear");
        clearSpr->setScale(0.6f);
        auto clear = CCMenuItemSpriteExtra::create(clearSpr, this, menu_selector(SongSearchPopup::onClear));
        m_buttonMenu->addChildAtPosition(clear, Anchor::Center, {-45.f, -50.f});

        auto doneSpr = ButtonSprite::create("Done");
        doneSpr->setScale(0.6f);
        auto done = CCMenuItemSpriteExtra::create(doneSpr, this, menu_selector(SongSearchPopup::onDone));
        m_buttonMenu->addChildAtPosition(done, Anchor::Center, {45.f, -50.f});

        return true;
    }

    void onTyped(std::string const& text) {
        s_lastQuery = text;
        int found = applySongFilter(m_browser, text);
        if (!m_info) return;
        if (found < 0) m_info->setString("Search is not available here");
        else m_info->setString(fmt::format("{} songs found", found).c_str());
    }

    void onClear(CCObject*) {
        if (m_input) m_input->setString(std::string());
        this->onTyped(std::string());
    }

    void onDone(CCObject*) {
        this->onClose(nullptr);
    }

public:
    static SongSearchPopup* create(GJSongBrowser* browser) {
        auto ret = new SongSearchPopup();
        if (ret->init(browser)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// ---------- Кнопка на экране Downloaded Songs ----------

class $modify(SearchSongBrowser, GJSongBrowser) {
    bool init() {
        if (!GJSongBrowser::init()) return false;

        s_state.all.clear();
        s_state.filtered = false;
        s_lastQuery.clear();

        if (m_buttonMenu) {
            auto winSize = CCDirector::get()->getWinSize();
            float offX = static_cast<float>(Mod::get()->getSettingValue<int64_t>("songs-search-x"));
            float offY = static_cast<float>(Mod::get()->getSettingValue<int64_t>("songs-search-y"));

            auto spr = ButtonSprite::create("Search");
            spr->setScale(0.6f);
            auto btn = CCMenuItemSpriteExtra::create(
                spr, this, menu_selector(SearchSongBrowser::onSearch)
            );

            // Меню этого экрана может быть смещено относительно левого нижнего угла
            CCPoint menuPos = m_buttonMenu->getPosition();
            btn->setPosition({
                winSize.width / 2.f + offX - menuPos.x,
                winSize.height / 2.f + offY - menuPos.y
            });
            m_buttonMenu->addChild(btn);
        }
        return true;
    }

    void onSearch(CCObject*) {
        if (auto popup = SongSearchPopup::create(this)) popup->show();
    }
};
