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

static std::string cutText(std::string const& s, size_t n) {
    if (s.size() <= n) return s;
    return s.substr(0, n - 3) + "...";
}

struct SongRow {
    int id = 0;
    std::string name;
    std::string artist;
    std::string lower; // для поиска
};

static std::vector<SongRow> loadSongRows() {
    std::vector<SongRow> out;
    auto arr = MusicDownloadManager::sharedState()->getDownloadedSongs();
    if (!arr) return out;

    for (auto obj : CCArrayExt<SongInfoObject*>(arr)) {
        if (!obj) continue;
        SongRow row;
        row.id = obj->m_songID;
        row.name = std::string(obj->m_songName);
        row.artist = std::string(obj->m_artistName);
        row.lower = lowerText(row.name + " " + row.artist + " " + std::to_string(row.id));
        out.push_back(std::move(row));
    }

    std::sort(out.begin(), out.end(), [](SongRow const& a, SongRow const& b) {
        return lowerText(a.name) < lowerText(b.name);
    });
    return out;
}

// ---------- Окно поиска ----------

class SongSearchPopup : public Popup {
protected:
    std::vector<SongRow> m_all;
    std::vector<SongRow> m_found;
    std::vector<CCNode*> m_rows;
    CCLabelBMFont* m_info = nullptr;
    CCLabelBMFont* m_pageLabel = nullptr;
    TextInput* m_input = nullptr;
    std::string m_query;
    size_t m_page = 0;
    static constexpr size_t PER_PAGE = 5;

    bool init() {
        if (!Popup::init(380.f, 280.f)) return false;
        this->setTitle("Search downloaded songs");

        m_all = loadSongRows();

        m_input = TextInput::create(300.f, "Name, artist or ID...");
        m_input->setCallback([this](std::string const& text) {
            m_query = lowerText(trimText(text));
            m_page = 0;
            this->refresh();
        });
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, {0.f, 98.f});

        m_info = CCLabelBMFont::create("", "bigFont.fnt");
        m_info->setScale(0.35f);
        m_mainLayer->addChildAtPosition(m_info, Anchor::Center, {0.f, 72.f});

        auto hint = CCLabelBMFont::create("Tap a song to copy its ID", "bigFont.fnt");
        hint->setScale(0.3f);
        hint->setOpacity(170);
        m_mainLayer->addChildAtPosition(hint, Anchor::Center, {0.f, -96.f});

        auto prevSpr = ButtonSprite::create("<");
        prevSpr->setScale(0.6f);
        auto prev = CCMenuItemSpriteExtra::create(prevSpr, this, menu_selector(SongSearchPopup::onPrev));
        m_buttonMenu->addChildAtPosition(prev, Anchor::Center, {-60.f, -118.f});

        auto nextSpr = ButtonSprite::create(">");
        nextSpr->setScale(0.6f);
        auto next = CCMenuItemSpriteExtra::create(nextSpr, this, menu_selector(SongSearchPopup::onNext));
        m_buttonMenu->addChildAtPosition(next, Anchor::Center, {60.f, -118.f});

        m_pageLabel = CCLabelBMFont::create("1/1", "bigFont.fnt");
        m_pageLabel->setScale(0.45f);
        m_mainLayer->addChildAtPosition(m_pageLabel, Anchor::Center, {0.f, -118.f});

        this->refresh();
        return true;
    }

    void refresh() {
        for (auto row : m_rows) row->removeFromParent();
        m_rows.clear();

        m_found.clear();
        for (auto const& s : m_all) {
            if (m_query.empty() || s.lower.find(m_query) != std::string::npos) {
                m_found.push_back(s);
            }
        }

        size_t pages = std::max<size_t>(1, (m_found.size() + PER_PAGE - 1) / PER_PAGE);
        if (m_page >= pages) m_page = pages - 1;

        size_t start = m_page * PER_PAGE;
        for (size_t i = 0; i < PER_PAGE && start + i < m_found.size(); i++) {
            auto const& s = m_found[start + i];
            std::string text = cutText(fmt::format("{} - {} [{}]", s.name, s.artist, s.id), 46);

            auto spr = ButtonSprite::create(text.c_str());
            float w = spr->getContentSize().width;
            spr->setScale(std::min(0.6f, 330.f / std::max(w, 1.f)));

            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(SongSearchPopup::onPickSong));
            btn->setTag(s.id);
            m_buttonMenu->addChildAtPosition(btn, Anchor::Center, {0.f, 42.f - static_cast<float>(i) * 30.f});
            m_rows.push_back(btn);
        }

        if (m_found.empty()) {
            auto label = CCLabelBMFont::create(
                m_all.empty() ? "No downloaded songs yet" : "Nothing found",
                "bigFont.fnt"
            );
            label->setScale(0.45f);
            m_mainLayer->addChildAtPosition(label, Anchor::Center, {0.f, 10.f});
            m_rows.push_back(label);
        }

        if (m_info) {
            m_info->setString(fmt::format("{} songs", m_found.size()).c_str());
        }
        if (m_pageLabel) {
            m_pageLabel->setString(fmt::format("{}/{}", m_page + 1, pages).c_str());
        }
    }

    void onPrev(CCObject*) {
        if (m_page > 0) {
            m_page--;
            this->refresh();
        }
    }

    void onNext(CCObject*) {
        size_t pages = std::max<size_t>(1, (m_found.size() + PER_PAGE - 1) / PER_PAGE);
        if (m_page + 1 < pages) {
            m_page++;
            this->refresh();
        }
    }

    void onPickSong(CCObject* sender) {
        int id = static_cast<CCNode*>(sender)->getTag();
        utils::clipboard::write(std::to_string(id));
        Notification::create(
            fmt::format("Song ID {} copied", id), NotificationIcon::Success
        )->show();
    }

public:
    static SongSearchPopup* create() {
        auto ret = new SongSearchPopup();
        if (ret->init()) {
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
        if (auto popup = SongSearchPopup::create()) popup->show();
    }
};

// END OF FILE - nothing below this line
