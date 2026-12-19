//! Backend data removed by the duress wipe.
//!
//! Signal and Matrix have their own cleanup in the Qt layer; IRC, XMPP and
//! Telegram keep all their per-installation data in one private directory. The
//! path lookup here mirrors `root()` in each backend so the wipe removes the
//! exact directory the backend would open.

use std::path::{Path, PathBuf};

fn env_value<F>(get: &F, name: &str) -> Option<String>
where
    F: Fn(&str) -> Option<String>,
{
    get(name).filter(|value| !value.is_empty())
}

fn xdg_data_base<F>(get: &F) -> Option<PathBuf>
where
    F: Fn(&str) -> Option<String>,
{
    if let Some(data) = env_value(get, "XDG_DATA_HOME") {
        return Some(PathBuf::from(data));
    }
    env_value(get, "HOME").map(|home| PathBuf::from(home).join(".local/share"))
}

/// Directories of the IRC, XMPP and Telegram backends that must be removed.
///
/// `get` returns an environment variable value; `temp_dir` is used only for
/// the IRC backend's fallback when neither data directory nor home is set.
pub fn backend_data_dirs<F>(get: F, temp_dir: &Path) -> Vec<PathBuf>
where
    F: Fn(&str) -> Option<String>,
{
    let mut dirs = Vec::new();

    // corvus-irc/src/accounts.rs root()
    if let Some(dir) = env_value(&get, "CORVUS_IRC_DATA_DIR") {
        dirs.push(PathBuf::from(dir));
    } else if let Some(data) = env_value(&get, "XDG_DATA_HOME") {
        dirs.push(PathBuf::from(data).join("corvus-irc"));
    } else if let Some(home) = env_value(&get, "HOME") {
        dirs.push(PathBuf::from(home).join(".local/share/corvus-irc"));
    } else {
        dirs.push(temp_dir.join("corvus-irc"));
    }

    // corvus-xmpp/src/accounts.rs root()
    if let Some(dir) = env_value(&get, "CORVUS_XMPP_DATA_DIR") {
        dirs.push(PathBuf::from(dir));
    } else if let Some(data) = env_value(&get, "XDG_DATA_HOME") {
        dirs.push(PathBuf::from(data).join("corvus-xmpp"));
    } else if let Some(home) = env_value(&get, "HOME") {
        dirs.push(PathBuf::from(home).join(".local/share/corvus-xmpp"));
    }

    // corvus-gram/src/accounts.rs root(). Older builds stored their data under
    // "corvus-telegram"; remove both so old data is gone even when the current
    // directory exists too.
    if let Some(dir) = env_value(&get, "CORVUS_GRAM_DATA_DIR")
        .or_else(|| env_value(&get, "CORVUS_TELEGRAM_DATA_DIR"))
    {
        dirs.push(PathBuf::from(dir));
    } else if let Some(base) = xdg_data_base(&get) {
        dirs.push(base.join("corvus-gram"));
        dirs.push(base.join("corvus-telegram"));
    }

    dirs
}

fn remove_path(path: &Path) {
    let Ok(metadata) = std::fs::symlink_metadata(path) else {
        return;
    };
    if metadata.is_dir() {
        let _ = std::fs::remove_dir_all(path);
    } else {
        // A symlink is removed itself and never followed.
        let _ = std::fs::remove_file(path);
    }
}

/// Removes every directory returned by [`backend_data_dirs`].
pub fn wipe_paths(paths: &[PathBuf]) {
    for path in paths {
        remove_path(path);
    }
}

/// Removes the IRC, XMPP and Telegram data directories using the current
/// process environment.
pub fn wipe_backend_data() {
    let dirs = backend_data_dirs(|name| std::env::var(name).ok(), &std::env::temp_dir());
    wipe_paths(&dirs);
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::HashMap;
    use std::time::{SystemTime, UNIX_EPOCH};

    fn lookup<'a>(values: &'a [(&'a str, &'a str)]) -> impl Fn(&str) -> Option<String> + 'a {
        let map: HashMap<String, String> = values
            .iter()
            .map(|(key, value)| ((*key).to_string(), (*value).to_string()))
            .collect();
        move |name| map.get(name).cloned()
    }

    fn temp_path(tag: &str) -> PathBuf {
        let nanos = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|duration| duration.as_nanos())
            .unwrap_or(0);
        std::env::temp_dir().join(format!("corvus-wipe-{tag}-{}-{nanos}", std::process::id()))
    }

    #[test]
    fn uses_xdg_data_home_like_the_backends() {
        let env = lookup(&[("XDG_DATA_HOME", "/data"), ("HOME", "/home/u")]);
        let temp = Path::new("/tmp");
        assert_eq!(
            backend_data_dirs(env, temp),
            vec![
                PathBuf::from("/data/corvus-irc"),
                PathBuf::from("/data/corvus-xmpp"),
                PathBuf::from("/data/corvus-gram"),
                PathBuf::from("/data/corvus-telegram"),
            ]
        );
    }

    #[test]
    fn falls_back_to_home_and_empty_values_are_ignored() {
        let env = lookup(&[
            ("CORVUS_IRC_DATA_DIR", ""),
            ("CORVUS_XMPP_DATA_DIR", ""),
            ("CORVUS_GRAM_DATA_DIR", ""),
            ("HOME", "/home/u"),
        ]);
        let temp = Path::new("/tmp");
        assert_eq!(
            backend_data_dirs(env, temp),
            vec![
                PathBuf::from("/home/u/.local/share/corvus-irc"),
                PathBuf::from("/home/u/.local/share/corvus-xmpp"),
                PathBuf::from("/home/u/.local/share/corvus-gram"),
                PathBuf::from("/home/u/.local/share/corvus-telegram"),
            ]
        );
    }

    #[test]
    fn irc_uses_the_temporary_directory_without_any_environment() {
        let env = lookup(&[]);
        let dirs = backend_data_dirs(env, Path::new("/tmp"));
        assert_eq!(dirs, vec![PathBuf::from("/tmp/corvus-irc")]);
    }

    #[test]
    fn explicit_data_directories_win() {
        let env = lookup(&[
            ("CORVUS_IRC_DATA_DIR", "/custom/irc"),
            ("CORVUS_XMPP_DATA_DIR", "/custom/xmpp"),
            ("CORVUS_TELEGRAM_DATA_DIR", "/custom/telegram"),
            ("XDG_DATA_HOME", "/data"),
        ]);
        let temp = Path::new("/tmp");
        assert_eq!(
            backend_data_dirs(env, temp),
            vec![
                PathBuf::from("/custom/irc"),
                PathBuf::from("/custom/xmpp"),
                PathBuf::from("/custom/telegram"),
            ]
        );

        let env = lookup(&[
            ("CORVUS_GRAM_DATA_DIR", "/custom/gram"),
            ("CORVUS_TELEGRAM_DATA_DIR", "/custom/telegram"),
            ("XDG_DATA_HOME", "/data"),
        ]);
        let dirs = backend_data_dirs(env, temp);
        assert!(dirs.contains(&PathBuf::from("/custom/gram")));
        assert!(!dirs.contains(&PathBuf::from("/custom/telegram")));
        assert!(!dirs.contains(&PathBuf::from("/data/corvus-gram")));
    }

    #[test]
    fn wipe_paths_removes_directories_and_files() {
        let base = temp_path("remove");
        let dir = base.join("corvus-irc/accounts/abc");
        let file = base.join("corvus-gram/api.json");
        assert!(std::fs::create_dir_all(&dir).is_ok());
        assert!(std::fs::create_dir_all(base.join("corvus-gram")).is_ok());
        assert!(std::fs::write(&file, b"secret").is_ok());
        assert!(std::fs::write(dir.join("config.json"), b"{}").is_ok());

        wipe_paths(&[base.join("corvus-irc"), file.clone()]);

        assert!(!base.join("corvus-irc").exists());
        assert!(!file.exists());
        assert!(base.join("corvus-gram").exists());
        let _ = std::fs::remove_dir_all(&base);
    }

    #[cfg(unix)]
    #[test]
    fn wipe_paths_removes_a_symlink_without_following_it() {
        let base = temp_path("symlink");
        let target = base.join("target");
        let link = base.join("link");
        assert!(std::fs::create_dir_all(&target).is_ok());
        assert!(std::fs::write(target.join("keep"), b"keep").is_ok());
        assert!(std::os::unix::fs::symlink(&target, &link).is_ok());

        wipe_paths(std::slice::from_ref(&link));

        assert!(std::fs::symlink_metadata(&link).is_err());
        assert!(target.join("keep").exists());
        let _ = std::fs::remove_dir_all(&base);
    }
}
