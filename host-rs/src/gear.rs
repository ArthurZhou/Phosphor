//! 主机侧档位与校准记录（兼容 tools/host/phosphor_gear.json）。

use std::path::PathBuf;

use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct GearConfig {
    pub vertical: Option<usize>,
    pub timebase: Option<usize>,
    #[serde(default)]
    pub probe: usize,
    pub sample_rate: Option<f64>,
    pub zero_code: Option<f64>,
    #[serde(default = "default_mode_key")]
    pub mode_key: u8,
}

fn default_mode_key() -> u8 {
    5
}

impl Default for GearConfig {
    fn default() -> Self {
        Self {
            vertical: None,
            timebase: None,
            probe: 0,
            sample_rate: None,
            zero_code: None,
            mode_key: 5,
        }
    }
}

impl GearConfig {
    pub fn config_path() -> PathBuf {
        if let Ok(exe) = std::env::current_exe()
            && let Some(dir) = exe.parent()
        {
            let p = dir.join("phosphor_gear.json");
            if p.exists() {
                return p;
            }
        }
        let fallback = PathBuf::from("tools/host/phosphor_gear.json");
        if fallback.exists() {
            return fallback;
        }
        PathBuf::from("phosphor_gear.json")
    }

    pub fn load() -> Self {
        let path = Self::config_path();
        if let Ok(txt) = std::fs::read_to_string(path)
            && let Ok(cfg) = serde_json::from_str::<Self>(&txt)
        {
            return cfg;
        }
        Self::default()
    }

    pub fn save(&self) -> Result<(), String> {
        let path = Self::config_path();
        let json = serde_json::to_string_pretty(self).map_err(|e| e.to_string())?;
        std::fs::write(path, json).map_err(|e| e.to_string())
    }
}
