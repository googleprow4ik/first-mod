#include <Geode/Geode.hpp>
#include <Geode/modify/ProfilePage.hpp>
#include <map>
#include <string>

using namespace geode::prelude;

struct CreatorStats {
    int levels = 0;
    int downloads = 0;
    int likes = 0;
    int rated = 0;
    int cp = 0;
    bool capped = false;
};

static std::map<int, CreatorStats> s_cache;
static std::map<int, bool> s_loading;

// Работает и с обычным int, и с защищённым значением (у него есть .value())
template <class T>
static int asInt(T& v) {
    if constexpr (requires { v.value(); }) return static_cast<int>(v.value());
    else return static_cast<int>(v);
}

static std::string shortNum(int n) {
    if (n >= 1000000) return fmt::format("{:.1f}M", n / 1000000.0);
    if (n >= 10000) return fmt::format("{:.1f}K", n / 1000.0);
    return std::to_string(n);
}

static void showStats(std::string const& name, CreatorStats const& s) {
    std::string body = fmt::format(
        "<cy>Levels:</c> {}{}\n"
        "<cl>Downloads:</c> {}\n"
        "<cr>Likes:</c> {}\n"
        "<co>Rated levels:</c> {}\n"
        "<cg>Creator points:</c> {}",
        s.levels, s.capped ? "+" : "",
        shortNum(s.downloads), shortNum(s.likes), s.rated, s.cp
    );
    if (s.capped) body += "\n\n<cb>Only the first 100 levels are counted.</c>";

    std::string title = fmt::format("{} - creator stats", name);
    FLAlertLayer::create(title.c_str(), body, "OK")->show();
}

class StatsFetcher : public CCObject, public LevelManagerDelegate {
public:
    int m_userID = 0;
    int m_page = 0;
    bool m_waiting = false;
    CreatorStats m_stats;
    Ref<CCNode> m_owner;
    LevelManagerDelegate* m_prev = nullptr;
    static constexpr int MAX_PAGES = 10;

    static void begin(int userID, CCNode* owner) {
        if (s_loading[userID]) return;
        s_loading[userID] = true;

        auto f = new StatsFetcher();
        f->autorelease();
        f->retain();
        f->m_userID = userID;
        f->m_owner = owner;
        f->request();
    }

    void request() {
        auto glm = GameLevelManager::get();
        m_prev = glm->m_levelManagerDelegate;
        glm->m_levelManagerDelegate = this;
        m_waiting = true;

        auto obj = GJSearchObject::create(SearchType::UsersLevels, std::to_string(m_userID));
        obj->m_page = m_page;
        glm->getOnlineLevels(obj);
    }

    void restoreDelegate() {
        GameLevelManager::get()->m_levelManagerDelegate = m_prev;
    }

    void stop() {
        s_loading[m_userID] = false;
        this->release();
    }

    void handle(CCArray* levels) {
        if (!m_waiting) return;
        m_waiting = false;
        this->restoreDelegate();

        // Профиль закрыли, дальше не грузим
        if (!m_owner || !m_owner->getParent()) {
            this->stop();
            return;
        }

        int n = levels ? levels->count() : 0;
        if (levels) {
            for (auto lvl : CCArrayExt<GJGameLevel*>(levels)) {
                m_stats.levels++;
                m_stats.downloads += lvl->m_downloads;
                m_stats.likes += lvl->m_likes;

                int stars = asInt(lvl->m_stars);
                int featured = asInt(lvl->m_featured);
                int epic = asInt(lvl->m_isEpic);
                if (stars > 0 || featured > 0 || epic > 0) {
                    m_stats.rated++;
                    m_stats.cp += 1 + (featured > 0 ? 1 : 0) + epic;
                }
            }
        }

        m_page++;
        if (n >= 10 && m_page < MAX_PAGES) {
            this->request();
            return;
        }

        m_stats.capped = (n >= 10);
        s_cache[m_userID] = m_stats;
        this->stop();
    }

    void fail() {
        if (!m_waiting) return;
        m_waiting = false;
        this->restoreDelegate();
        this->stop();
    }

    void loadLevelsFinished(CCArray* levels, char const*) override { this->handle(levels); }
    void loadLevelsFinished(CCArray* levels, char const*, int) override { this->handle(levels); }
    void loadLevelsFailed(char const*) override { this->fail(); }
    void loadLevelsFailed(char const*, int) override { this->fail(); }
};

class $modify(BCProfilePage, ProfilePage) {
    struct Fields {
        int userID = 0;
        std::string name;
    };

    void loadPageFromUserInfo(GJUserScore* score) {
        ProfilePage::loadPageFromUserInfo(score);
        if (!score || !m_mainLayer) return;

        int userID = score->m_userID;
        if (userID <= 0) return;

        m_fields->userID = userID;
        m_fields->name = std::string(score->m_userName);

        this->addStatsButton();

        if (s_cache.find(userID) == s_cache.end()) {
            StatsFetcher::begin(userID, this);
        }
    }

    void addStatsButton() {
        if (m_mainLayer->getChildByIDRecursive("better-creators-btn")) return;

        CCNode* spr = nullptr;
        if (CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName("GJ_statsBtn_001.png")) {
            auto img = CCSprite::createWithSpriteFrameName("GJ_statsBtn_001.png");
            img->setScale(34.f / img->getContentSize().height);
            spr = img;
        } else {
            spr = ButtonSprite::create("Stats");
        }

        auto btn = CCMenuItemSpriteExtra::create(
            spr, this, menu_selector(BCProfilePage::onStats)
        );
        btn->setID("better-creators-btn");

        // Кладём кнопку в левую колонку профиля: игра сама расставит её без перекрытия
        auto leftMenu = typeinfo_cast<CCMenu*>(m_mainLayer->getChildByIDRecursive("left-menu"));
        if (leftMenu) {
            leftMenu->addChild(btn);
            leftMenu->updateLayout();
            return;
        }

        // Запасной вариант: отдельное меню левее окна профиля
        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        btn->setPosition({winSize.width / 2.f - 250.f, winSize.height / 2.f + 40.f});
        menu->addChild(btn);
        m_mainLayer->addChild(menu, 10);
    }

    void onStats(CCObject*) {
        auto it = s_cache.find(m_fields->userID);
        if (it == s_cache.end()) {
            Notification::create(
                "Loading creator stats... try again in a moment",
                NotificationIcon::Loading
            )->show();
            if (m_fields->userID > 0) StatsFetcher::begin(m_fields->userID, this);
            return;
        }
        showStats(m_fields->name, it->second);
    }
};
        StatsFetcher::begin(userID, label);
    }
};
