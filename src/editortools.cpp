#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace geode::prelude;

// Определена в editormusic.cpp
void showMusicMenu();

// ---------- Вспомогательное ----------

static CCScale9Sprite* makeRoundBg(float w, float h, ccColor3B color, GLubyte opacity) {
    float k = 3.f;
    auto bg = CCScale9Sprite::create("square02b_001.png", CCRect{0.f, 0.f, 80.f, 80.f});
    bg->setContentSize(CCSize{w * k, h * k});
    bg->setScale(1.f / k);
    bg->setColor(color);
    bg->setOpacity(opacity);
    return bg;
}

// Квадратная кнопка с подписью в одну или две строки
static CCMenuItemSpriteExtra* makeSquareButton(
    char const* line1, char const* line2, ccColor3B fill,
    CCObject* target, SEL_MenuHandler selector, CCScale9Sprite** fillOut
) {
    float size = 24.f;
    auto holder = CCNode::create();
    holder->setContentSize(CCSize{size, size});
    CCPoint mid = ccp(size / 2.f, size / 2.f);

    auto border = makeRoundBg(size + 2.f, size + 2.f, ccColor3B{50, 28, 12}, 240);
    border->setPosition(mid);
    holder->addChild(border, 0);

    auto inner = makeRoundBg(size - 1.f, size - 1.f, fill, 245);
    inner->setPosition(mid);
    holder->addChild(inner, 1);
    if (fillOut) *fillOut = inner;

    bool two = line2 && line2[0] != '\0';

    auto l1 = CCLabelBMFont::create(line1, "bigFont.fnt");
    l1->setScale(0.2f);
    l1->setPosition({mid.x, mid.y + (two ? 4.f : 0.f)});
    holder->addChild(l1, 2);

    if (two) {
        auto l2 = CCLabelBMFont::create(line2, "bigFont.fnt");
        l2->setScale(0.2f);
        l2->setPosition({mid.x, mid.y - 4.f});
        holder->addChild(l2, 2);
    }

    return CCMenuItemSpriteExtra::create(holder, target, selector);
}

static std::string xmlEscape(std::string const& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            default: out += c; break;
        }
    }
    return out;
}

static std::string safeFileName(std::string const& name) {
    std::string out;
    for (unsigned char c : name) {
        if (std::isalnum(c) || c == '-' || c == '_') out += static_cast<char>(c);
        else if (c == ' ') out += '_';
        else if (c >= 0x80) out += '_';
    }
    if (out.empty()) out = "level";
    if (out.size() > 40) out.resize(40);
    return out;
}

static std::string cleanExtension(std::string ext) {
    std::string out;
    for (unsigned char c : ext) {
        if (std::isalnum(c)) out += static_cast<char>(std::tolower(c));
    }
    if (out.empty()) out = "gdlvl";
    if (out.size() > 8) out.resize(8);
    return out;
}

static std::string timestampText() {
    std::time_t t = std::time(nullptr);
    std::tm tmv{};
#ifdef GEODE_IS_WINDOWS
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char buf[32] = {};
    std::strftime(buf, sizeof(buf), "%Y-%m-%d_%H-%M-%S", &tmv);
    return std::string(buf);
}

// Удаляем самые старые копии этого уровня, оставляем последние keep штук
static void pruneOld(std::filesystem::path const& dir, std::string const& prefix, std::string const& ext, size_t keep) {
    std::error_code ec;
    std::vector<std::filesystem::path> files;
    size_t expected = prefix.size() + 19 + 1 + ext.size(); // имя_ГГГГ-ММ-ДД_ЧЧ-ММ-СС.расширение

    for (auto const& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        auto p = entry.path();
        std::string fname = p.filename().string();
        if (fname.size() == expected && fname.rfind(prefix, 0) == 0 &&
            p.extension().string() == "." + ext) {
            files.push_back(p);
        }
    }

    std::sort(files.begin(), files.end());
    while (files.size() > keep) {
        std::filesystem::remove(files.front(), ec);
        files.erase(files.begin());
    }
}

// ---------- Автосейв ----------

class AutoSaver : public CCObject {
public:
    float m_elapsed = 0.f;
    bool m_started = false;
    std::map<std::string, std::string> m_last;

    static AutoSaver* get() {
        static AutoSaver* inst = nullptr;
        if (!inst) {
            inst = new AutoSaver();
            inst->retain();
        }
        return inst;
    }

    static bool enabled() {
        return Mod::get()->getSavedValue<bool>("autosave-on", false);
    }

    static void setEnabled(bool on) {
        Mod::get()->setSavedValue("autosave-on", on);
    }

    static std::filesystem::path folder() {
    return std::filesystem::path(std::string(CCFileUtils::sharedFileUtils()->getWritablePath())) / "BetterCreatorsAutosaves";
    }

    static void tell(std::string const& msg, bool ok) {
        if (!Mod::get()->getSettingValue<bool>("autosave-notices")) return;
        Notification::create(msg, ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
    }

    void ensureStarted() {
        if (m_started) return;
        m_started = true;
        CCDirector::get()->getScheduler()->scheduleSelector(
            schedule_selector(AutoSaver::tick), this, 1.f, false
        );
    }

    void resetTimer() {
        m_elapsed = 0.f;
    }

    // Сохраняет уровень игрой и пишет копию в файл. Возвращает текст для уведомления.
    bool saveNow(LevelEditorLayer* editor, std::string& message) {
        if (!editor || !editor->m_level) {
            message = "Autosave: no level found";
            return false;
        }

        // Игра переносит текущее состояние редактора в уровень (то же, что кнопка Save)
        editor->saveLevel();

        auto level = editor->m_level;
        std::string data = level->m_levelString;
        if (data.empty()) {
            message = "Autosave: the level is empty";
            return false;
        }

        std::string name = level->m_levelName;
        std::string desc = level->m_levelDesc;
        std::string creator = level->m_creatorName;

        // Если с прошлого сохранения ничего не менялось, новый файл не нужен
        auto it = m_last.find(name);
        if (it != m_last.end() && it->second == data) {
            message = "Autosave: no changes since the last save";
            return true;
        }

        std::string ext = cleanExtension(Mod::get()->getSettingValue<std::string>("autosave-extension"));
        std::string prefix = safeFileName(name) + "_";
        std::string fileName = prefix + timestampText() + "." + ext;

        std::error_code ec;
        auto dir = folder();
        std::filesystem::create_directories(dir, ec);

        std::string xml;
        xml += "<?xml version=\"1.0\"?><plist version=\"1.0\" gjver=\"2.0\"><dict>";
        xml += "<k>kCEK</k><i>4</i>";
        xml += "<k>k2</k><s>" + xmlEscape(name) + "</s>";
        xml += "<k>k3</k><s>" + xmlEscape(desc) + "</s>";
        xml += "<k>k4</k><s>" + xmlEscape(data) + "</s>";
        xml += "<k>k5</k><s>" + xmlEscape(creator) + "</s>";
        xml += "<k>k13</k><t />";
        xml += "<k>k21</k><i>2</i>";
        xml += "<k>k50</k><i>35</i>";
        xml += "</dict></plist>";

        std::ofstream out(dir / fileName, std::ios::binary);
        if (!out) {
            message = "Autosave: cannot write the file";
            return false;
        }
        out << xml;
        out.close();

        m_last[name] = data;

        size_t keep = static_cast<size_t>(std::max<int64_t>(1, Mod::get()->getSettingValue<int64_t>("autosave-keep")));
        pruneOld(dir, prefix, ext, keep);

        message = "Autosaved: " + fileName;
        return true;
    }

    void tick(float dt) {
        auto scene = CCDirector::get()->getRunningScene();
        LevelEditorLayer* editor = scene ? scene->getChildByType<LevelEditorLayer>(0) : nullptr;

        if (!editor || !enabled()) {
            m_elapsed = 0.f;
            return;
        }

        float interval = static_cast<float>(std::max<int64_t>(1, Mod::get()->getSettingValue<int64_t>("autosave-minutes"))) * 60.f;
        m_elapsed += dt;
        if (m_elapsed < interval) return;

        // Во время теста уровня не сохраняем, попробуем на следующей секунде
        if (static_cast<int>(editor->m_playbackMode) == 1) return;

        m_elapsed = 0.f;
        std::string message;
        bool ok = this->saveNow(editor, message);
        tell(message, ok);
    }
};

// ---------- Кнопки в редакторе ----------

class $modify(ToolsEditorUI, EditorUI) {
    struct Fields {
        CCScale9Sprite* autoFill = nullptr;
    };

    bool init(LevelEditorLayer* layer) {
        if (!EditorUI::init(layer)) return false;

        AutoSaver::get()->ensureStarted();
        AutoSaver::get()->resetTimer();

        float x = static_cast<float>(Mod::get()->getSettingValue<int64_t>("tools-x"));
        float y = static_cast<float>(Mod::get()->getSettingValue<int64_t>("tools-y"));
        float step = 28.f;

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});

        auto music = makeSquareButton(
            "MUSIC", "", ccColor3B{150, 95, 50},
            this, menu_selector(ToolsEditorUI::onMusic), nullptr
        );
        music->setPosition({x, y});
        menu->addChild(music);

        auto autoBtn = makeSquareButton(
            "AUTO", "SAVE", ccColor3B{115, 115, 115},
            this, menu_selector(ToolsEditorUI::onAuto), &m_fields->autoFill
        );
        autoBtn->setPosition({x + step, y});
        menu->addChild(autoBtn);

        auto folderBtn = makeSquareButton(
            "FOLDER", "", ccColor3B{90, 130, 190},
            this, menu_selector(ToolsEditorUI::onFolder), nullptr
        );
        folderBtn->setPosition({x + step * 2.f, y});
        menu->addChild(folderBtn);

        this->addChild(menu, 100);
        this->updateAutoLook();
        return true;
    }

    void updateAutoLook() {
        if (!m_fields->autoFill) return;
        bool on = AutoSaver::enabled();
        m_fields->autoFill->setColor(on ? ccColor3B{70, 190, 80} : ccColor3B{115, 115, 115});
    }

    void onMusic(CCObject*) {
        showMusicMenu();
    }

    void onAuto(CCObject*) {
        bool on = !AutoSaver::enabled();
        AutoSaver::setEnabled(on);
        AutoSaver::get()->resetTimer();
        this->updateAutoLook();

        int64_t minutes = std::max<int64_t>(1, Mod::get()->getSettingValue<int64_t>("autosave-minutes"));
        Notification::create(
            on ? fmt::format("Auto save ON (every {} min)", minutes) : std::string("Auto save OFF"),
            on ? NotificationIcon::Success : NotificationIcon::Info
        )->show();
    }

    void onFolder(CCObject*) {
        std::error_code ec;
        auto dir = AutoSaver::folder();
        std::filesystem::create_directories(dir, ec);

        // Открываем папку системной командой
#ifdef GEODE_IS_WINDOWS
        std::string cmd = "explorer \"" + dir.string() + "\"";
#else
        std::string cmd = "open \"" + dir.string() + "\"";
#endif
        std::system(cmd.c_str());
    }
};

// END OF FILE - nothing below this line


// END OF FILE - nothing below this line
