//! Backend data removed by the duress wipe.
//!
//! Every backend keeps its per-installation data in one private directory. The
//! path lookup here mirrors `root()` in each backend so the wipe removes the
//! exact directory the backend would open. Files are overwritten before they
//! are unlinked (best effort on the filesystem, never following symlinks).

use std::fs::{self, OpenOptions};
use std::io::{Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};

/// Files corvus-cli stores in its data directory. Used only when
/// `CORVUS_CLI_DIR` points at a folder that may hold unrelated files.
const SIGNAL_STATE_NAMES: [&str; 6] = [
    "accounts",
    "accounts.json",
    "accounts.json.enc",
    "trust.json",
    "trust.json.enc",
    "keyring.enc",
];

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

/// Signal's data directory, or its state files when `CORVUS_CLI_DIR` points at
/// a folder that can contain unrelated data.
fn signal_targets<F>(get: &F) -> Vec<PathBuf>
where
    F: Fn(&str) -> Option<String>,
{
    if let Some(dir) = env_value(get, "CORVUS_CLI_DIR") {
        let base = PathBuf::from(dir);
        return SIGNAL_STATE_NAMES.iter().map(|name| base.join(name)).collect();
    }
    let mut target = xdg_data_base(get).map(|base| base.join("corvus-cli"));
    if target.is_none() {
        target = Some(std::env::temp_dir().join("corvus-cli"));
    }
    target.into_iter().collect()
}

fn matrix_data_dir<F>(get: &F, temp_dir: &Path) -> PathBuf
where
    F: Fn(&str) -> Option<String>,
{
    match xdg_data_base(get) {
        Some(base) => base.join("corvus-matrix"),
        None => temp_dir.join("corvus-matrix"),
    }
}

/// Overwrite a regular file with zeros (best effort) before it is removed.
fn overwrite_file(path: &Path) {
    let Ok(mut file) = OpenOptions::new().read(true).write(true).open(path) else {
        return;
    };
    let Ok(len) = file.metadata().map(|meta| meta.len()) else {
        return;
    };
    let zeros = [0u8; 64 * 1024];
    let mut left = len;
    if file.seek(SeekFrom::Start(0)).is_err() {
        return;
    }
    while left > 0 {
        let chunk = left.min(zeros.len() as u64) as usize;
        if file.write_all(&zeros[..chunk]).is_err() {
            break;
        }
        left -= chunk as u64;
    }
    let _ = file.sync_data();
}

fn remove_path(path: &Path) {
    let Ok(metadata) = fs::symlink_metadata(path) else {
        return;
    };
    if metadata.file_type().is_symlink() {
        // A symlink is removed itself and never followed.
        let _ = fs::remove_file(path);
    } else if metadata.is_dir() {
        if let Ok(entries) = fs::read_dir(path) {
            for entry in entries.flatten() {
                remove_path(&entry.path());
            }
        }
        let _ = fs::remove_dir(path);
    } else {
        overwrite_file(path);
        let _ = fs::remove_file(path);
    }
}

/// Removes every path returned by [`backend_data_dirs`] and other callers.
pub fn wipe_paths(paths: &[PathBuf]) {
    for path in paths {
        remove_path(path);
    }
}

/// Overwrites and removes one file or directory (used for history files too).
pub fn wipe_path(path: &Path) {
    remove_path(path);
}

/// Removes the data directories of every backend using the current process
/// environment.
pub fn wipe_backend_data() {
    let get = |name: &str| std::env::var(name).ok();
    let temp = std::env::temp_dir();
    let mut paths = backend_data_dirs(&get, &temp);
    paths.extend(signal_targets(&get));
    paths.push(matrix_data_dir(&get, &temp));
    wipe_paths(&paths);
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
    fn signal_and_matrix_locations_are_covered() {
        let env = lookup(&[("XDG_DATA_HOME", "/data")]);
        assert_eq!(
            signal_targets(&env),
            vec![PathBuf::from("/data/corvus-cli")]
        );
        assert_eq!(
            matrix_data_dir(&env, Path::new("/tmp")),
            PathBuf::from("/data/corvus-matrix")
        );

        let configured = lookup(&[("CORVUS_CLI_DIR", "/custom")]);
        let targets = signal_targets(&configured);
        assert!(targets.contains(&PathBuf::from("/custom/accounts")));
        assert!(targets.contains(&PathBuf::from("/custom/keyring.enc")));
        assert!(!targets.contains(&PathBuf::from("/custom")));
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
