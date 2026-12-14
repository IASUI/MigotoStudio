use serde::{Deserialize, Deserializer, Serialize};

pub fn deserialize_null_default<'de, D, T>(deserializer: D) -> Result<T, D::Error>
where
    T: Default + Deserialize<'de>,
    D: Deserializer<'de>,
{
    let opt = Option::deserialize(deserializer)?;
    Ok(opt.unwrap_or_default())
}

#[derive(Serialize)]
pub struct ApiResponse<T> {
    pub ok: bool,
    pub data: Option<T>,
    pub error: Option<String>,
}

impl<T> ApiResponse<T> {
    pub fn success(data: T) -> Self {
        Self { ok: true, data: Some(data), error: None }
    }
    pub fn fail(msg: impl Into<String>) -> Self {
        Self { ok: false, data: None, error: Some(msg.into()) }
    }
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct GameInfo {
    pub input_dir: String,
    pub target_dir: String, // Actual directory containing target .exe (e.g. Binaries\Win64 for Unreal)
    pub exe_name: Option<String>,
    pub engine: String,           // "Unreal" | "Unity" | "Generic"
    pub arch: String,             // "x64" | "x86" | "Unknown"
    pub graphics_api: String,     // "DX11" | "DX12" | "DX11/DX12" | "Vulkan" | "OpenGL" | "Unknown"
    pub has_3dmigoto: bool,
    pub has_overlay: bool,
    pub has_reshade: bool,
    pub has_shader_toggler: bool,
    pub has_d3d11_conflict: bool,
    pub conflict_note: Option<String>,
    pub recommended_backend: String, // "3dmigoto" | "shadertoggler"
    pub recommendation_reason: String,
    pub config_path: Option<String>,
    pub mods_dir: Option<String>,
    pub hidden_rule_count: usize,
    pub mod_count: usize,
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct HiddenRule {
    pub id: String,
    pub name: String,
    pub kind: String, // "PS" | "VS" | "IB" | "CS"
    pub hash: String,
    pub enabled: bool,
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct ModEntry {
    pub name: String,
    pub rel_path: String,
    pub enabled: bool,
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct IniEntry {
    pub section: String,
    pub key: String,
    pub value: String,
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct OverlayProfile {
    #[serde(default = "default_true")]
    pub enabled: bool,
    #[serde(default = "default_true")]
    pub hide_green_text: bool,
    #[serde(default = "default_true")]
    pub auto_load_on_start: bool,
    #[serde(default = "default_hotkey")]
    pub toggle_hotkey: String,
    #[serde(default = "default_opacity")]
    pub glass_opacity: f32,
    #[serde(default = "default_blur")]
    pub glass_blur: f32,
    #[serde(default = "default_true")]
    pub master_rules_enabled: bool,
    #[serde(default)]
    pub stereo_enabled: bool,
    #[serde(default = "default_stereo_mode")]
    pub stereo_mode: String,
    #[serde(default = "default_sep")]
    pub separation: f32,
    #[serde(default = "default_conv")]
    pub convergence: f32,
    #[serde(default, deserialize_with = "deserialize_null_default")]
    pub hidden_rules: Vec<HiddenRule>,
}

fn default_true() -> bool { true }
fn default_hotkey() -> String { "Insert".into() }
fn default_opacity() -> f32 { 0.48 }
fn default_blur() -> f32 { 26.0 }
fn default_stereo_mode() -> String { "auto".into() }
fn default_sep() -> f32 { 20.0 }
fn default_conv() -> f32 { 1.0 }

impl Default for OverlayProfile {
    fn default() -> Self {
        Self {
            enabled: true,
            hide_green_text: true,
            auto_load_on_start: true,
            toggle_hotkey: default_hotkey(),
            glass_opacity: default_opacity(),
            glass_blur: default_blur(),
            master_rules_enabled: true,
            stereo_enabled: false,
            stereo_mode: default_stereo_mode(),
            separation: default_sep(),
            convergence: default_conv(),
            hidden_rules: Vec::new(),
        }
    }
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct DeployRequest {
    pub game_dir: String,
    #[serde(default = "default_auto")]
    pub backend_mode: String, // "auto" | "3dmigoto" | "shadertoggler"
    #[serde(default = "default_true")]
    pub enable_overlay: bool,
    #[serde(default = "default_true")]
    pub hide_green_text: bool,
    #[serde(default = "default_true")]
    pub auto_load_profile: bool,
    #[serde(default = "default_hotkey")]
    pub toggle_hotkey: String,
    #[serde(default)]
    pub force_reinstall: bool,
    #[serde(default)]
    pub force_dx11_unreal: bool,
    #[serde(default)]
    pub mirror_prefix: String,
    #[serde(default)]
    pub cache_dir: String,
    #[serde(default)]
    pub native_dir: String, // Where bundled MigotoStudioOverlay_x64/x86.dll live
    #[serde(default = "default_opacity")]
    pub glass_opacity: f32,
    #[serde(default = "default_blur")]
    pub glass_blur: f32,
    #[serde(default)]
    pub stereo_enabled: bool,
    #[serde(default = "default_stereo_mode")]
    pub stereo_mode: String,
    #[serde(default = "default_sep")]
    pub separation: f32,
    #[serde(default = "default_conv")]
    pub convergence: f32,
    #[serde(default, deserialize_with = "deserialize_null_default")]
    pub hidden_rules: Vec<HiddenRule>,
    #[serde(default, deserialize_with = "deserialize_null_default")]
    pub extra_ini_entries: Vec<IniEntry>,
}

fn default_auto() -> String { "auto".into() }

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct GameConfigDto {
    pub target_dir: String,
    pub config_path: String,
    pub profile: OverlayProfile,
    pub mods: Vec<ModEntry>,
    pub all_ini_entries: Vec<IniEntry>,
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct UninstallRequest {
    pub game_dir: String,
    #[serde(default = "default_true")]
    pub keep_mods_and_rules: bool,
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct CacheFileEntry {
    pub name: String,
    pub size_bytes: u64,
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct CacheInfo {
    pub cache_dir: String,
    pub file_count: usize,
    pub total_bytes: u64,
    pub files: Vec<CacheFileEntry>,
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct AppUpdateInfo {
    pub current_version: String,
    pub latest_version: String,
    pub has_update: bool,
    pub release_url: String,
    pub download_url: Option<String>,
    pub asset_name: Option<String>,
    pub release_notes: String,
    pub is_prerelease: bool,
}
