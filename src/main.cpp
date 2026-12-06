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

// Работает и с обычным int, и с защищённым значением (у него есть .value())
template <class T>
static int asInt(T const& v) {
    if constexpr (requires { v.value(); }) return static_cast<int>(v.value());
    else return static_cast<int>(v);
}

static std::string statsText(CreatorStats const& s) {
    return fmt::format(
        "Levels: {}{}  Downloads: {}  Likes: {}  Rated: {}  CP: {}",
        s.levels, s.capped ? "+" : "", s.downloads, s.likes, s.rated, s.cp
    );
}

class StatsFetcher : public CCObject, public LevelManagerDelegate {
public:
    int m_userID = 0;
    int m_page = 0;
    bool m_waiting = false;
    CreatorStats m_stats;
    Ref<CCLabelBMFont> m_label;
    LevelManagerDelegate* m_prev = nullptr;
    static constexpr int MAX_PAGES = 10;

    static void begin(int userID, CCLabelBMFont* label) {
        auto f = new StatsFetcher();
        f->autorelease();
        f->retain();
        f->m_userID = userID;
        f->m_label = label;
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

    void handle(CCArray* levels) {
        if (!m_waiting) return;
        m_waiting = false;
        this->restoreDelegate();

        // Профиль закрыли, дальше не грузим
        if (!m_label || !m_label->getParent()) {
            this->release();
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
        m_label->setString(statsText(m_stats).c_str());
        this->release();
    }

    void fail() {
        if (!m_waiting) return;
        m_waiting = false;
        this->restoreDelegate();
        if (m_label && m_label->getParent()) {
            m_label->setString("Creator stats unavailable");
        }
        this->release();
    }

    void loadLevelsFinished(CCArray* levels, char const*) override { this->handle(levels); }
    void loadLevelsFinished(CCArray* levels, char const*, int) override { this->handle(levels); }
    void loadLevelsFailed(char const*) override { this->fail(); }
    void loadLevelsFailed(char const*, int) override { this->fail(); }
};

class $modify(BCProfilePage, ProfilePage) {
    void loadPageFromUserInfo(GJUserScore* score) {
        ProfilePage::loadPageFromUserInfo(score);
        if (!score || !m_mainLayer) return;

        if (auto old = m_mainLayer->getChildByID("better-creators-stats")) {
            old->removeFromParent();
        }

        auto winSize = CCDirector::get()->getWinSize();
        auto label = CCLabelBMFont::create("Loading creator stats...", "chatFont.fnt");
        label->setScale(0.6f);
        label->setPosition({winSize.width / 2.f, winSize.height / 2.f - 118.f});
        label->setID("better-creators-stats");
        m_mainLayer->addChild(label, 10);

        int userID = score->m_userID;
        if (userID <= 0) {
            label->setString("Creator stats unavailable");
            return;
        }

        auto it = s_cache.find(userID);
        if (it != s_cache.end()) {
            label->setString(statsText(it->second).c_str());
            return;
        }

        StatsFetcher::begin(userID, label);
    }
};
