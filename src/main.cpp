#include <Geode/Geode.hpp>
#include <Geode/modify/ProfilePage.hpp>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using namespace geode::prelude;

struct CreatorStats {
    int levels = 0;
    int downloads = 0;
    int likes = 0;
    int stars = 0;
    int rated = 0;
    int featured = 0;
    int epic = 0;
    int legendary = 0;
    int mythic = 0;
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

// Смайлик сложности N/A со звёздочкой снизу. tier: 0 рейт, 1 featured, 2 epic, 3 legendary, 4 mythic
static CCNode* makeRatingIcon(int tier) {
    float faceH = 8.5f;
    float glowH = 15.f;

    auto face = makeIcon("diffIcon_00_btn_001.png", faceH);
    if (!face) return nullptr;

    auto holder = CCNode::create();
    holder->setContentSize(CCSize{tier > 0 ? glowH : faceH + 2.f, glowH});

    char const* glowFrames[] = {
        nullptr,
        "GJ_featuredCoin_001.png",
        "GJ_epicCoin_001.png",
        "GJ_epicCoin2_001.png",
        "GJ_epicCoin3_001.png"
    };
    if (tier > 0 && tier <= 4) {
        if (auto glow = makeIcon(glowFrames[tier], glowH)) {
            glow->setPosition({0.f, 1.f});
            holder->addChild(glow, 0);
        }
    }

    face->setPosition({0.f, 2.5f});
    holder->addChild(face, 1);

    CCNode* star = makeIcon("star_small01_001.png", 4.5f);
    if (!star) star = makeIcon("GJ_starsIcon_001.png", 4.5f);
    if (star) {
        star->setPosition({0.f, -5.5f});
        holder->addChild(star, 2);
    }
    return holder;
}

// Скруглённая подложка. Рисуется крупнее и уменьшается, чтобы углы были мелкими
static CCNode* makeBg(float w, float h, ccColor3B color, GLubyte opacity) {
    float k = 3.f;
    auto bg = CCScale9Sprite::create("square02b_001.png", CCRect{0.f, 0.f, 80.f, 80.f});
    bg->setContentSize(CCSize{w * k, h * k});
    bg->setScale(1.f / k);
    bg->setColor(color);
    bg->setOpacity(opacity);
    return bg;
}

static void fillMessage(CCNode* box, char const* msg) {
    box->removeAllChildren();

    auto label = CCLabelBMFont::create(msg, "bigFont.fnt");
    label->setScale(0.28f);
    label->setColor(ccColor3B{255, 255, 255});
    float w = label->getContentSize().width * label->getScale() + 16.f;

    box->addChild(makeBg(w + 3.f, 17.f, ccColor3B{60, 32, 14}, 230), -2);
    box->addChild(makeBg(w, 14.f, ccColor3B{130, 74, 38}, 235), -1);
    box->addChild(label, 1);
}

struct StatItem {
    char const* icon;
    int tier; // -1 это обычный значок, 0..4 это рейт и оценки
    char const* fallback;
    std::string text;
    ccColor3B color;
};

static void fillStatsBox(CCNode* box, CreatorStats const& s) {
    box->removeAllChildren();

    std::vector<StatItem> items;
    items.push_back({ nullptr, -1, "", fmt::format("{}{} lvls", s.levels, s.capped ? "+" : ""), ccColor3B{255, 255, 255} });
    items.push_back({ "GJ_downloadsIcon_001.png", -1, "DL", shortNum(s.downloads), ccColor3B{150, 225, 255} });
    items.push_back({ "GJ_likesIcon_001.png", -1, "Likes", shortNum(s.likes), ccColor3B{255, 170, 200} });
    items.push_back({ "GJ_starsIcon_001.png", -1, "Stars", shortNum(s.stars), ccColor3B{255, 235, 90} });

    // Оценки показываем только если такие уровни есть
    if (s.rated > 0) items.push_back({ nullptr, 0, "Rate", std::to_string(s.rated), ccColor3B{255, 255, 255} });
    if (s.featured > 0) items.push_back({ nullptr, 1, "Feat", std::to_string(s.featured), ccColor3B{255, 215, 80} });
    if (s.epic > 0) items.push_back({ nullptr, 2, "Epic", std::to_string(s.epic), ccColor3B{255, 160, 60} });
    if (s.legendary > 0) items.push_back({ nullptr, 3, "Leg", std::to_string(s.legendary), ccColor3B{255, 110, 150} });
    if (s.mythic > 0) items.push_back({ nullptr, 4, "Myth", std::to_string(s.mythic), ccColor3B{120, 230, 255} });

    float gap = 10.f;
    float iconH = 10.f;
    bool tall = false;

    struct Built {
        CCNode* icon;
        CCLabelBMFont* label;
    };
    std::vector<Built> built;
    float total = 0.f;

    for (auto& it : items) {
        CCNode* icon = nullptr;
        if (it.tier >= 0) {
            icon = makeRatingIcon(it.tier);
            if (icon) tall = true;
        } else if (it.icon) {
            icon = makeIcon(it.icon, iconH);
        }

        std::string t = it.text;
        if (!icon && it.fallback[0] != '\0') t = std::string(it.fallback) + " " + it.text;

        auto label = CCLabelBMFont::create(t.c_str(), "bigFont.fnt");
        label->setScale(0.28f);
        label->setColor(it.color);

        float lw = label->getContentSize().width * label->getScale();
        float iw = icon ? icon->getContentSize().width * icon->getScale() + 2.f : 0.f;
        built.push_back({ icon, label });
        total += iw + lw;
    }
    total += gap * static_cast<float>(built.size() - 1);

    auto content = CCNode::create();
    float x = -total / 2.f;
    for (auto& b : built) {
        if (b.icon) {
            float iw = b.icon->getContentSize().width * b.icon->getScale();
            b.icon->setPosition({x + iw / 2.f, 0.f});
            content->addChild(b.icon);
            x += iw + 2.f;
        }
        b.label->setAnchorPoint({0.f, 0.5f});
        b.label->setPosition({x, 0.f});
        content->addChild(b.label);
        x += b.label->getContentSize().width * b.label->getScale() + gap;
    }

    // Если не помещается по ширине, уменьшаем
    float maxW = 400.f;
    float fit = (total + 16.f > maxW) ? (maxW - 16.f) / total : 1.f;
    content->setScale(fit);
    float bgW = total * fit + 16.f;
    float barH = tall ? 22.f : 14.f;

    box->addChild(makeBg(bgW + 3.f, barH + 3.f, ccColor3B{60, 32, 14}, 230), -2);
    box->addChild(makeBg(bgW, barH, ccColor3B{130, 74, 38}, 235), -1);
    box->addChild(content, 1);
}

class StatsFetcher : public CCObject, public LevelManagerDelegate {
public:
    int m_userID = 0;
    int m_page = 0;
    int m_total = 0; // точное число уровней из ответа сервера
    bool m_waiting = false;
    CreatorStats m_stats;
    Ref<CCNode> m_box;
    LevelManagerDelegate* m_prev = nullptr;
    static constexpr int MAX_PAGES = 100; // до 1000 уровней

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
                    m_stats.stars += stars;

                    // Каждый уровень считается один раз, по высшей оценке
                    if (epic >= 3) m_stats.mythic++;
                    else if (epic == 2) m_stats.legendary++;
                    else if (epic == 1) m_stats.epic++;
                    else if (featured > 0) m_stats.featured++;
                    else m_stats.rated++;
                }
            }
        }

        m_page++;
        bool more = n >= 10 && m_page < MAX_PAGES &&
                    (m_total <= 0 || m_stats.levels < m_total);
        if (more) {
            std::string msg = m_total > 0
                ? fmt::format("Loading creator stats... {}/{}", m_stats.levels, m_total)
                : fmt::format("Loading creator stats... {}", m_stats.levels);
            fillMessage(m_box, msg.c_str());
            this->request();
            return;
        }

        if (m_total > 0) {
            // Точное число уровней берём у сервера
            m_stats.levels = std::max(m_stats.levels, m_total);
            m_stats.capped = false;
        } else {
            m_stats.capped = (n >= 10);
        }

        s_cache[m_userID] = m_stats;
        fillStatsBox(m_box, m_stats);
        this->release();
    }

    void fail() {
        if (!m_waiting) return;
        m_waiting = false;
        this->restoreDelegate();

        if (m_box && m_box->getParent()) {
            if (m_stats.levels > 0) {
                // Следующая страница пустая или сервер отказал: показываем то, что уже собрали
                if (m_total > 0) m_stats.levels = std::max(m_stats.levels, m_total);
                s_cache[m_userID] = m_stats;
                fillStatsBox(m_box, m_stats);
            } else {
                fillMessage(m_box, "No levels found");
            }
        }
        this->release();
    }

    // Сервер присылает строку вида "всего:смещение:размер страницы"
    void setupPageInfo(gd::string info, char const*) override {
        std::string s = std::string(info);
        int total = std::atoi(s.substr(0, s.find(':')).c_str());
        if (total > 0) m_total = total;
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
            fillMessage(box, "No user ID for stats");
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
        StatsFetcher::begin(userID, box);
    }
};
