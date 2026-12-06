#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/fmod/fmod.hpp>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <typeinfo>
#include <vector>

using namespace geode::prelude;

// ---------- Вспомогательное ----------

static std::string lowerStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

static std::string clip(std::string const& s, size_t n) {
    if (s.size() <= n) return s;
    return s.substr(0, n - 3) + "...";
}

struct SongEntry {
    int id = 0;
    std::string name;
    std::string artist;
    std::string lower; // для поиска
};

static std::vector<SongEntry> loadDownloadedSongs() {
    std::vector<SongEntry> out;
    auto arr = MusicDownloadManager::sharedState()->getDownloadedSongs();
    if (!arr) return out;

    for (auto obj : CCArrayExt<SongInfoObject*>(arr)) {
        if (!obj) continue;
        SongEntry e;
        e.id = obj->m_songID;
        e.name = std::string(obj->m_songName);
        e.artist = std::string(obj->m_artistName);
        e.lower = lowerStr(e.name + " " + e.artist + " " + std::to_string(e.id));
        out.push_back(std::move(e));
    }

    std::sort(out.begin(), out.end(), [](SongEntry const& a, SongEntry const& b) {
        return lowerStr(a.name) < lowerStr(b.name);
    });
    return out;
}

static std::string slotLabel(int id, std::vector<SongEntry> const& songs) {
    if (id <= 0) return "empty";
    for (auto const& s : songs) {
        if (s.id == id) return clip(s.name, 24);
    }
    std::string path = std::string(MusicDownloadManager::sharedState()->pathForSong(id));
    if (std::filesystem::exists(path)) return fmt::format("song {}", id);
    return "not downloaded";
}

// ---------- Фоновое воспроизведение ----------

// Окна, пока открыты которые фоновая музыка ставится на паузу (подбор по названиям классов)
static char const* BLOCKERS[] = {
    "SFXBrowser", "MusicBrowser", "CustomSongLayer", "SongSelectNode",
    "SetupSongTriggerPopup", "SetupSFXPopup", "SongOptionsLayer"
};

class EditorMusic : public CCObject {
public:
    FMOD::Sound* m_sound = nullptr;
    FMOD::Channel* m_channel = nullptr;
    size_t m_index = 0;
    bool m_started = false;
    unsigned int m_lastMs = 0;
    float m_clock = 0.f;
    float m_levelMusicUntil = 0.f;
    int m_currentId = 0;
    std::string m_lastNote;

    static EditorMusic* get() {
        static EditorMusic* inst = nullptr;
        if (!inst) {
            inst = new EditorMusic();
            inst->retain();
        }
        return inst;
    }

    void ensureStarted() {
        if (m_started) return;
        m_started = true;
        // Интервал 0: проверка каждый кадр, пауза включается мгновенно
        CCDirector::get()->getScheduler()->scheduleSelector(
            schedule_selector(EditorMusic::tick), this, 0.f, false
        );
    }

    // Показываем уведомление только когда состояние поменялось
    void note(std::string const& msg) {
        if (msg == m_lastNote) return;
        m_lastNote = msg;
        log::info("{}", msg);
        if (!Mod::get()->getSettingValue<bool>("music-notices")) return;
        Notification::create(msg, NotificationIcon::Info)->show();
    }

    std::vector<int> playlist() {
        std::vector<int> ids;
        for (int i = 1; i <= 5; i++) {
            auto key = fmt::format("track-{}", i);
            int64_t id = Mod::get()->getSettingValue<int64_t>(key);
            if (id > 0) ids.push_back(static_cast<int>(id));
        }
        return ids;
    }

    void stopAll() {
        if (m_channel) {
            m_channel->stop();
            m_channel = nullptr;
        }
        if (m_sound) {
            m_sound->release();
            m_sound = nullptr;
        }
        m_currentId = 0;
    }

    // Переключить на следующий трек: останавливаем текущий, а следующий запустится сам
    void skip() {
        this->stopAll();
    }

    // Играет ли музыка уровня или превью трека: проверяем, бежит ли её время.
    // Пауза включается сразу, а возвращаемся к своим трекам только после 0.3 с тишины.
    bool levelMusicActive() {
        auto audio = FMODAudioEngine::get();
        if (!audio) return false;
        unsigned int ms = audio->getMusicTimeMS(0);
        if (ms != m_lastMs) {
            m_lastMs = ms;
            m_levelMusicUntil = m_clock + 0.3f;
        }
        return m_clock < m_levelMusicUntil;
    }

    std::string pauseReason(CCScene* scene, LevelEditorLayer* editor) {
        // Тест уровня
        if (static_cast<int>(editor->m_playbackMode) == 1) return "level test";

        // Музыка уровня или превью другого трека
        if (this->levelMusicActive()) return "level music or preview";

        // Открыт выбор треков или SFX
        auto children = scene->getChildren();
        if (children) {
            for (auto node : CCArrayExt<CCNode*>(children)) {
                if (!node) continue;
                char const* name = typeid(*node).name();
                for (auto part : BLOCKERS) {
                    if (std::strstr(name, part)) return "song or SFX menu";
                }
            }
        }
        return "";
    }

    void playNext(std::vector<int> const& ids) {
        auto audio = FMODAudioEngine::get();
        if (!audio || !audio->m_system || ids.empty()) return;

        float vol = static_cast<float>(Mod::get()->getSettingValue<int64_t>("music-volume")) / 100.f;

        for (size_t tries = 0; tries < ids.size(); tries++) {
            size_t pos = m_index % ids.size();
            int id = ids[pos];
            m_index = (m_index + 1) % ids.size();

            std::string path = std::string(MusicDownloadManager::sharedState()->pathForSong(id));
            if (!std::filesystem::exists(path)) {
                this->note(fmt::format("Editor music: song {} is not downloaded", id));
                continue;
            }

            this->stopAll();
            // Явно без повтора: следующий трек должен включиться по окончании этого
            if (audio->m_system->createStream(path.c_str(), FMOD_LOOP_OFF | FMOD_2D, nullptr, &m_sound) != FMOD_OK) {
                m_sound = nullptr;
                this->note(fmt::format("Editor music: cannot open song {}", id));
                continue;
            }
            if (audio->m_system->playSound(m_sound, nullptr, false, &m_channel) != FMOD_OK) {
                this->stopAll();
                this->note(fmt::format("Editor music: cannot play song {}", id));
                continue;
            }
            m_channel->setVolume(vol);
            m_currentId = id;

            auto songs = loadDownloadedSongs();
            this->note(fmt::format(
                "Editor music: playing {}/{}: {}", pos + 1, ids.size(), slotLabel(id, songs)
            ));
            return;
        }
    }

    void tick(float dt) {
        m_clock += dt;

        auto scene = CCDirector::get()->getRunningScene();
        LevelEditorLayer* editor = scene ? scene->getChildByType<LevelEditorLayer>(0) : nullptr;

        if (!editor) {
            this->stopAll();
            m_lastNote.clear();
            return;
        }

        if (!Mod::get()->getSettingValue<bool>("music-enabled")) {
            this->stopAll();
            return;
        }

        auto ids = this->playlist();
        if (ids.empty()) {
            this->stopAll();
            this->note("Editor music: no tracks set (open the Music menu in the editor)");
            return;
        }

        std::string reason = this->pauseReason(scene, editor);

        bool playing = false;
        if (m_channel) {
            if (m_channel->isPlaying(&playing) != FMOD_OK) {
                playing = false;
                m_channel = nullptr;
            }
        }

        // Второй способ заметить конец трека: позиция дошла до длины
        if (playing && m_sound) {
            unsigned int pos = 0, len = 0;
            if (m_channel->getPosition(&pos, FMOD_TIMEUNIT_MS) == FMOD_OK &&
                m_sound->getLength(&len, FMOD_TIMEUNIT_MS) == FMOD_OK &&
                len > 0 && pos + 150 >= len) {
                this->stopAll();
                playing = false;
            }
        }

        if (!playing) {
            if (reason.empty()) this->playNext(ids); // следующий трек по очереди
            return;
        }

        float vol = static_cast<float>(Mod::get()->getSettingValue<int64_t>("music-volume")) / 100.f;
        m_channel->setVolume(vol);

        bool wasPaused = false;
        m_channel->getPaused(&wasPaused);
        bool shouldPause = !reason.empty();
        m_channel->setPaused(shouldPause);

        if (shouldPause && !wasPaused) {
            this->note(fmt::format("Editor music: paused ({})", reason));
        } else if (!shouldPause && wasPaused) {
            this->note(fmt::format("Editor music: resumed song {}", m_currentId));
        }
    }
};

// ---------- Окно выбора песни с поиском ----------

class SongPickPopup : public Popup {
protected:
    std::vector<SongEntry> m_all;
    std::vector<SongEntry> m_filtered;
    std::vector<CCNode*> m_rows;
    CCLabelBMFont* m_pageLabel = nullptr;
    std::string m_query;
    size_t m_page = 0;
    std::function<void(int)> m_onPick;
    static constexpr size_t PER_PAGE = 5;

    bool init(std::function<void(int)> onPick) {
        if (!Popup::init(380.f, 270.f)) return false;
        this->setTitle("Pick a downloaded song");

        m_onPick = std::move(onPick);
        m_all = loadDownloadedSongs();

        auto input = TextInput::create(280.f, "Search by name or artist...");
        input->setCallback([this](std::string const& text) {
            m_query = lowerStr(text);
            m_page = 0;
            this->refresh();
        });
        m_mainLayer->addChildAtPosition(input, Anchor::Center, {0.f, 82.f});

        auto prevSpr = ButtonSprite::create("<");
        prevSpr->setScale(0.6f);
        auto prev = CCMenuItemSpriteExtra::create(prevSpr, this, menu_selector(SongPickPopup::onPrev));
        m_buttonMenu->addChildAtPosition(prev, Anchor::Center, {-60.f, -108.f});

        auto nextSpr = ButtonSprite::create(">");
        nextSpr->setScale(0.6f);
        auto next = CCMenuItemSpriteExtra::create(nextSpr, this, menu_selector(SongPickPopup::onNext));
        m_buttonMenu->addChildAtPosition(next, Anchor::Center, {60.f, -108.f});

        m_pageLabel = CCLabelBMFont::create("1/1", "bigFont.fnt");
        m_pageLabel->setScale(0.45f);
        m_mainLayer->addChildAtPosition(m_pageLabel, Anchor::Center, {0.f, -108.f});

        this->refresh();
        return true;
    }

    void refresh() {
        for (auto row : m_rows) row->removeFromParent();
        m_rows.clear();

        m_filtered.clear();
        for (auto const& s : m_all) {
            if (m_query.empty() || s.lower.find(m_query) != std::string::npos) {
                m_filtered.push_back(s);
            }
        }

        size_t pages = std::max<size_t>(1, (m_filtered.size() + PER_PAGE - 1) / PER_PAGE);
        if (m_page >= pages) m_page = pages - 1;

        size_t start = m_page * PER_PAGE;
        for (size_t i = 0; i < PER_PAGE && start + i < m_filtered.size(); i++) {
            auto const& s = m_filtered[start + i];
            std::string text = clip(fmt::format("{} - {} [{}]", s.name, s.artist, s.id), 46);

            auto spr = ButtonSprite::create(text.c_str());
            float w = spr->getContentSize().width;
            float sc = std::min(0.6f, 320.f / std::max(w, 1.f));
            spr->setScale(sc);

            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(SongPickPopup::onPickSong));
            btn->setTag(s.id);
            m_buttonMenu->addChildAtPosition(btn, Anchor::Center, {0.f, 42.f - static_cast<float>(i) * 30.f});
            m_rows.push_back(btn);
        }

        if (m_filtered.empty()) {
            auto label = CCLabelBMFont::create(
                m_all.empty() ? "No downloaded songs yet" : "Nothing found",
                "bigFont.fnt"
            );
            label->setScale(0.45f);
            m_mainLayer->addChildAtPosition(label, Anchor::Center, {0.f, 10.f});
            m_rows.push_back(label);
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
        size_t pages = std::max<size_t>(1, (m_filtered.size() + PER_PAGE - 1) / PER_PAGE);
        if (m_page + 1 < pages) {
            m_page++;
            this->refresh();
        }
    }

    void onPickSong(CCObject* sender) {
        int id = static_cast<CCNode*>(sender)->getTag();
        if (m_onPick) m_onPick(id);
        this->onClose(nullptr);
    }

public:
    static SongPickPopup* create(std::function<void(int)> onPick) {
        auto ret = new SongPickPopup();
        if (ret->init(std::move(onPick))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// ---------- Главное меню музыки ----------

class MusicMenuPopup : public Popup {
protected:
    std::vector<SongEntry> m_songs;
    TextInput* m_inputs[5] = {};
    CCLabelBMFont* m_names[5] = {};

    bool init() {
        if (!Popup::init(400.f, 290.f)) return false;
        this->setTitle("Editor Music");

        m_songs = loadDownloadedSongs();

        for (int i = 0; i < 5; i++) {
            float y = 68.f - static_cast<float>(i) * 38.f;
            int id = static_cast<int>(Mod::get()->getSettingValue<int64_t>(fmt::format("track-{}", i + 1)));

            auto num = CCLabelBMFont::create(fmt::format("{}.", i + 1).c_str(), "goldFont.fnt");
            num->setScale(0.6f);
            m_mainLayer->addChildAtPosition(num, Anchor::Center, {-178.f, y});

            auto input = TextInput::create(86.f, "ID");
            input->setCommonFilter(CommonFilter::Int);
            input->setMaxCharCount(9);
            input->setString(id > 0 ? std::to_string(id) : std::string());
            int slot = i;
            input->setCallback([this, slot](std::string const& text) {
                this->onIdTyped(slot, text);
            });
            m_mainLayer->addChildAtPosition(input, Anchor::Center, {-125.f, y});
            m_inputs[i] = input;

            auto name = CCLabelBMFont::create(slotLabel(id, m_songs).c_str(), "bigFont.fnt");
            name->setScale(0.3f);
            name->setAnchorPoint({0.f, 0.5f});
            m_mainLayer->addChildAtPosition(name, Anchor::Center, {-72.f, y});
            m_names[i] = name;

            auto pickSpr = ButtonSprite::create("Pick");
            pickSpr->setScale(0.55f);
            auto pick = CCMenuItemSpriteExtra::create(pickSpr, this, menu_selector(MusicMenuPopup::onPick));
            pick->setTag(i);
            m_buttonMenu->addChildAtPosition(pick, Anchor::Center, {118.f, y});

            auto clearSpr = ButtonSprite::create("X");
            clearSpr->setScale(0.55f);
            auto clear = CCMenuItemSpriteExtra::create(clearSpr, this, menu_selector(MusicMenuPopup::onClear));
            clear->setTag(i);
            m_buttonMenu->addChildAtPosition(clear, Anchor::Center, {168.f, y});
        }

        auto toggler = CCMenuItemToggler::createWithStandardSprites(
            this, menu_selector(MusicMenuPopup::onToggle), 0.7f
        );
        toggler->toggle(Mod::get()->getSettingValue<bool>("music-enabled"));
        m_buttonMenu->addChildAtPosition(toggler, Anchor::Bottom, {-120.f, 30.f});

        auto toggleLabel = CCLabelBMFont::create("Music on", "bigFont.fnt");
        toggleLabel->setScale(0.45f);
        toggleLabel->setAnchorPoint({0.f, 0.5f});
        m_mainLayer->addChildAtPosition(toggleLabel, Anchor::Bottom, {-95.f, 30.f});

        auto skipSpr = ButtonSprite::create("Next");
        skipSpr->setScale(0.55f);
        auto skip = CCMenuItemSpriteExtra::create(skipSpr, this, menu_selector(MusicMenuPopup::onSkip));
        m_buttonMenu->addChildAtPosition(skip, Anchor::Bottom, {100.f, 30.f});

        return true;
    }

    void setSlotValue(int slot, int id) {
        Mod::get()->setSettingValue<int64_t>(fmt::format("track-{}", slot + 1), static_cast<int64_t>(id));
        if (m_names[slot]) {
            m_names[slot]->setString(slotLabel(id, m_songs).c_str());
        }
    }

    void onIdTyped(int slot, std::string const& text) {
        long long v = text.empty() ? 0 : std::atoll(text.c_str());
        if (v < 0) v = 0;
        if (v > 999999999) v = 999999999;
        this->setSlotValue(slot, static_cast<int>(v));
    }

    void onPick(CCObject* sender) {
        int slot = static_cast<CCNode*>(sender)->getTag();
        auto popup = SongPickPopup::create([this, slot](int id) {
            this->setSlotValue(slot, id);
            if (m_inputs[slot]) m_inputs[slot]->setString(std::to_string(id));
        });
        if (popup) popup->show();
    }

    void onClear(CCObject* sender) {
        int slot = static_cast<CCNode*>(sender)->getTag();
        this->setSlotValue(slot, 0);
        if (m_inputs[slot]) m_inputs[slot]->setString(std::string());
    }

    void onToggle(CCObject* sender) {
        auto toggler = static_cast<CCMenuItemToggler*>(sender);
        Mod::get()->setSettingValue<bool>("music-enabled", !toggler->isToggled());
    }

    void onSkip(CCObject*) {
        EditorMusic::get()->skip();
    }

public:
    static MusicMenuPopup* create() {
        auto ret = new MusicMenuPopup();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// ---------- Кнопка в редакторе ----------

class $modify(MusicEditorUI, EditorUI) {
    bool init(LevelEditorLayer* layer) {
        if (!EditorUI::init(layer)) return false;
        EditorMusic::get()->ensureStarted();

        auto winSize = CCDirector::get()->getWinSize();
        float offX = static_cast<float>(Mod::get()->getSettingValue<int64_t>("music-button-x"));
        float offY = static_cast<float>(Mod::get()->getSettingValue<int64_t>("music-button-y"));

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});

        auto spr = ButtonSprite::create("Music");
        spr->setScale(0.45f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(MusicEditorUI::onMusicMenu));
        btn->setPosition({winSize.width / 2.f + offX, winSize.height - 18.f + offY});
        menu->addChild(btn);

        this->addChild(menu, 100);
        return true;
    }

    void onMusicMenu(CCObject*) {
        if (auto popup = MusicMenuPopup::create()) popup->show();
    }
};
