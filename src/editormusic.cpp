#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/fmod/fmod.hpp>
#include <cstring>
#include <filesystem>
#include <string>
#include <typeinfo>
#include <vector>

using namespace geode::prelude;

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
        CCDirector::get()->getScheduler()->scheduleSelector(
            schedule_selector(EditorMusic::tick), this, 0.5f, false
        );
    }

    // Показываем уведомление только когда состояние поменялось
    void note(std::string const& msg) {
        if (msg == m_lastNote) return;
        m_lastNote = msg;
        log::info("{}", msg);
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

    // Играет ли музыка уровня или превью трека: проверяем, бежит ли её время
    bool levelMusicActive() {
        auto audio = FMODAudioEngine::get();
        if (!audio) return false;
        unsigned int ms = audio->getMusicTimeMS(0);
        bool moving = (ms != m_lastMs);
        m_lastMs = ms;
        return moving;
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
            int id = ids[m_index % ids.size()];
            m_index = (m_index + 1) % ids.size();

            std::string path = std::string(MusicDownloadManager::sharedState()->pathForSong(id));
            if (!std::filesystem::exists(path)) {
                this->note(fmt::format("Editor music: song {} is not downloaded", id));
                continue;
            }

            this->stopAll();
            if (audio->m_system->createStream(path.c_str(), FMOD_DEFAULT, nullptr, &m_sound) != FMOD_OK) {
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
            this->note(fmt::format("Editor music: playing song {}", id));
            return;
        }
    }

    void tick(float) {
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
            this->note("Editor music: no tracks set (add song IDs in the mod settings)");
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
            this->note(fmt::format("Editor music: playing song {}", m_currentId));
        }
    }
};

class $modify(MusicEditorUI, EditorUI) {
    bool init(LevelEditorLayer* layer) {
        if (!EditorUI::init(layer)) return false;
        EditorMusic::get()->ensureStarted();
        return true;
    }
};
