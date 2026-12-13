#pragma once
#include <string>
#include <vector>

struct HiddenRuleItem {
    std::string id;
    std::string name;
    std::string kind = "PS"; // PS | VS | IB
    std::string hash;
    bool enabled = true;
};

struct ModEntryItem {
    std::string name;
    std::string rel_path;
    bool enabled = true;
};

struct OverlayProfileData {
    bool enabled = true;
    bool hide_green_text = true;
    bool auto_load_on_start = true;
    std::string toggle_hotkey = "Insert";
    float glass_opacity = 0.56f;
    float glass_blur = 26.0f;
    bool master_rules_enabled = true;
    bool stereo_enabled = false;
    std::string stereo_mode = "auto";
    float separation = 20.0f;
    float convergence = 1.0f;
    std::vector<HiddenRuleItem> hidden_rules;
};

class ProfileStore {
public:
    void InitFromModuleDir(const std::wstring& gameDir);
    void Load();
    void SaveAndApply();
    void RefreshMods();
    bool ToggleMod(size_t index);
    void AddHiddenRule(const std::string& kind, const std::string& hash, const std::string& name);
    void RemoveHiddenRule(size_t index);
    void TriggerF10Reload();

    OverlayProfileData profile;
    std::vector<ModEntryItem> mods;

private:
    std::wstring m_gameDir;
    void WriteHiddenRulesIni();
};
