#include <Geode/Geode.hpp>
#include <Geode/modify/ProfilePage.hpp>
#include <map>
#include <string>
#include <vector>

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
static int asInt(T& v) {
    if constexpr (requires { v.value(); }) return static_cast<int>(v.value());
    else return static_cast<int>(v);
}

static std::string shortNum(int n) {
    if (n >= 1000000) return fmt::format("{:.1f}M", n / 1000000.0);
    if (n >= 10000) return fmt::format("{:.1f}K", n / 1000.0);
    return std::to_string(n);
}

static CCNode* makeIcon(char const* frame, float height) {
    if (!CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName(frame)) return nullptr;
    auto spr = CCSprite::createWithSpriteFrameName(frame);
    if (!spr) return nullptr;
    spr->setScale(height / spr->getContentSize().height);
    return spr;
}

static void fillMessage(CCNode* box, char const* msg) {
    box->removeAllChildren();
    auto label = CCLabelBMFont::create(msg, "bigFont.fnt");
    label->setScale(0.3f);
    label->setOpacity(200);
    box->addChild(label);
}

struct StatItem {
    char const* icon;
    std::string text;
    ccColor3B color;
};

static void fillStatsBox(CCNode* box, CreatorStats const& s) {
    box->removeAllChildren();

    std::vector<StatItem> items = {
        { nullptr, fmt::format("{}{} lvls", s.levels, s.capped ? "+" : ""), ccColor3B{255, 255, 255} },
        { "GJ_downloadsIcon_001.png", shortNum(s.downloads), ccColor3B{90, 200, 255} },
        { "GJ_likesIcon_001.png", shortNum(s.likes), ccColor3B{255, 120, 160} },
        { "GJ_starsIcon_001.png", std::to_string(s.rated), ccColor3B{255, 220, 60} },
        { "GJ_hammerIcon_001.png", std::to_string(s.cp), ccColor3B{255, 170, 40} },
    };

    float gap = 12.f;
    float iconH = 11.f;

    struct Built {
        CCNode* icon;
        CCLabelBMFont* label;
    };
    std::vector<Built> built;
    float total = 0.f;

    for (auto& it : items) {
        auto label = CCLabelBMFont::create(it.text.c_str(), "bigFont.fnt");
        label->setScale(0.3f);
        label->setColor(it.color);
        CCNode* icon = it.icon ? makeIcon(it.icon, iconH) : nullptr;

        float lw = label->getContentSize().width * label->getScale();
        float iw = icon ? icon->getContentSize().width * icon->getScale() + 3.f : 0.f;
        built.push_back({ icon, label });
        total += iw + lw;
    }
    total += gap * static_cast<float>(built.size() - 1);

    auto bg = CCScale9Sprite::create("square02b_001.png", CCRect{0.f, 0.f, 80.f, 80.f});
    bg->setContentSize(CCSize{total + 18.f, 18.f});
    bg->setColor(ccColor3B{0, 0, 0});
    bg->setOpacity(120);
    box->addChild(bg, -1);

    float x = -total / 2.f;
    for (auto& b : built) {
        if (b.icon) {
            float iw = b.icon->getContentSize().width * b.icon->getScale();
            b.icon->setPosition({x + iw / 2.f, 0.f});
            box->addChild(b.icon);
            x += iw + 3.f;
        }
        b.label->setAnchorPoint({0.f, 0.5f});
        b.label->setPosition({x, 0.f});
        box->addChild(b.label);
        x += b.label->getContentSize().width * b.label->getScale() + gap;
    }
}

class StatsFetcher : public CCObject, public LevelManagerDelegate {
public:
    int m_userID = 0;
    int m_page = 0;
    bool m_waiting = false;
    CreatorStats m_stats;
    Ref<CCNode> m_box;
    LevelManagerDelegate* m_prev = nullptr;
    static constexpr int MAX_PAGES = 10;

    static void begin(int userID, CCNode* box) {
        auto f = new StatsFetcher();
        f->autorelease();
        f->retain();
        f->m_userID = userID;
        f->m_box = box;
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
        if (!m_box || !m_box->getParent()) {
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
        fillStatsBox(m_box, m_stats);
        this->release();
    }

    void fail() {
        if (!m_waiting) return;
        m_waiting = false;
        this->restoreDelegate();
        if (m_box && m_box->getParent()) {
            fillMessage(m_box, "Creator stats unavailable");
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
        float offX = static_cast<float>(Mod::get()->getSettingValue<int64_t>("offset-x"));
        float offY = static_cast<float>(Mod::get()->getSettingValue<int64_t>("offset-y"));

        auto box = CCNode::create();
        box->setID("better-creators-stats");
        box->setPosition({winSize.width / 2.f + offX, winSize.height / 2.f + offY});
        m_mainLayer->addChild(box, 10);

        int userID = score->m_userID;
        if (userID <= 0) {
            fillMessage(box, "Creator stats unavailable");
            return;
        }

        auto it = s_cache.find(userID);
        if (it != s_cache.end()) {
            fillStatsBox(box, it->second);
            return;
        }

        fillMessage(box, "Loading creator stats...");
        StatsFetcher::begin(userID, box);
    }
};
