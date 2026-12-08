// ---------- Кнопки в редакторе ----------

#include <cstdlib>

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
