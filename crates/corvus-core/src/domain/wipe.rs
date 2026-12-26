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
const SIGNAL_STATE_NAMES: [&str; 6] =
    ["accounts.json.tmp", "accounts.json", "accounts.json.enc", "trust.json", "trust.json.enc", "keyring.enc"];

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

fn is_login_session(name: &str) -> bool {
    let Some(stem) = [".sqlite", ".sqlite-wal", ".sqlite-shm"].iter().find_map(|ext| name.strip_suffix(ext)) else {
        return false;
    };
    stem.split_once('-').is_some_and(|(pid, time)| {
        [pid, time].iter().all(|part| !part.is_empty() && part.bytes().all(|b| b.is_ascii_digit()))
    })
}

fn is_signal_account(name: &str, dir: &Path) -> bool {
    let pending =
        name.strip_prefix(".link-").is_some_and(|id| !id.is_empty() && id.bytes().all(|b| b.is_ascii_digit()));
    let aci =
        name.len() == 36
            && name.bytes().enumerate().all(|(i, b)| {
                if matches!(i, 8 | 13 | 18 | 23) {
                    b == b'-'
                } else {
                    b.is_ascii_hexdigit()
                }
            });
    (aci || pending)
        && ["store.db3", "store.db3.enc", "store.db3.sqlcipher"]
            .iter()
            .any(|file| fs::symlink_metadata(dir.join(file)).is_ok_and(|meta| meta.is_file()))
}

// A custom root can be shared. Only select backend state, never the root
// itself, arbitrary subdirectories, or unrelated files in accounts/.
fn custom_targets(root: &Path, backend: &str) -> Vec<PathBuf> {
    let mut paths = Vec::new();
    if !fs::symlink_metadata(root).is_ok_and(|meta| meta.is_dir()) {
        return paths;
    }
    let accounts = root.join("accounts");
    if fs::symlink_metadata(&accounts).is_ok_and(|meta| meta.is_dir()) {
        if let Ok(entries) = fs::read_dir(&accounts) {
            for entry in entries.flatten() {
                let name = entry.file_name();
                let id = name.to_string_lossy();
                if !entry.file_type().is_ok_and(|kind| kind.is_dir()) {
                    continue;
                }
                let owned = if backend == "signal" {
                    is_signal_account(&id, &entry.path())
                } else {
                    (id.len() == 16 || (backend == "irc" && id.len() == 64))
                        && id.bytes().all(|b| b.is_ascii_hexdigit())
                        && ["config.json", "account"]
                            .iter()
                            .any(|file| fs::symlink_metadata(entry.path().join(file)).is_ok_and(|meta| meta.is_file()))
                };
                if owned {
                    paths.push(entry.path());
                }
            }
        }
    }
    let mut files = Vec::new();
    if backend == "signal" {
        files.extend(SIGNAL_STATE_NAMES);
    } else if backend != "irc" {
        files.push("keyring.enc");
    }
    if backend == "telegram" {
        files.push("api.json");
        let login = root.join("login");
        if fs::symlink_metadata(&login).is_ok_and(|meta| meta.is_dir()) {
            if let Ok(entries) = fs::read_dir(login) {
                for entry in entries.flatten() {
                    let name = entry.file_name();
                    let name = name.to_string_lossy();
                    if entry.file_type().is_ok_and(|kind| kind.is_file()) && is_login_session(&name) {
                        paths.push(entry.path());
                    }
                }
            }
        }
    }
    for file in files {
        let path = root.join(file);
        if fs::symlink_metadata(&path).is_ok_and(|meta| meta.is_file()) {
            paths.push(path);
        }
    }
    paths
}

/// State paths of the IRC, XMPP and Telegram backends that must be removed.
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
        dirs.extend(custom_targets(Path::new(&dir), "irc"));
    } else if let Some(data) = env_value(&get, "XDG_DATA_HOME") {
        dirs.push(PathBuf::from(data).join("corvus-irc"));
    } else if let Some(home) = env_value(&get, "HOME") {
        dirs.push(PathBuf::from(home).join(".local/share/corvus-irc"));
    } else {
        dirs.push(temp_dir.join("corvus-irc"));
    }

    // corvus-xmpp/src/accounts.rs root()
    if let Some(dir) = env_value(&get, "CORVUS_XMPP_DATA_DIR") {
        dirs.extend(custom_targets(Path::new(&dir), "xmpp"));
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
        dirs.extend(custom_targets(Path::new(&dir), "telegram"));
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
        return custom_targets(Path::new(&dir), "signal");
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
    let Ok(meta) = file.metadata() else { return };
    #[cfg(unix)]
    {
        use std::os::unix::fs::MetadataExt;
        // Never overwrite unrelated names for the same inode.
        if meta.nlink() != 1 {
            return;
        }
    }
    let len = meta.len();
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

// Only the app's exact history filenames and known in-progress variants
// qualify. Hidden writer files can outlive their final file after a crash.
fn history_base(name: &str) -> Option<&str> {
    let base = if let Some(hidden) = name.strip_prefix('.') {
        let mut parts = hidden.strip_suffix(".tmp")?.rsplitn(3, '.');
        for _ in 0..2 {
            let part = parts.next()?;
            if part.is_empty() || !part.bytes().all(|b| b.is_ascii_digit()) {
                return None;
            }
        }
        parts.next()?
    } else {
        name.strip_suffix(".tmp").unwrap_or(name)
    };
    let base = base.strip_suffix(".migrate").or_else(|| base.strip_suffix(".rollback")).unwrap_or(base);
    if base == "history.corvus" {
        return Some(base);
    }
    let id = base.strip_prefix("history-")?.strip_suffix(".corvus")?;
    (id.len() == 16 && id.bytes().all(|b| b.is_ascii_hexdigit() && !b.is_ascii_uppercase())).then_some(base)
}

/// An empty selection means duress. Ordinary account removal only unlinks
/// matching files and leaves the main file until cleanup of temporary files succeeds.
pub fn remove_history(dir: &Path, selected: &str) -> bool {
    let Ok(entries) = fs::read_dir(dir) else { return false };
    let mut files = Vec::new();
    let mut ok = true;
    for entry in entries {
        let Ok(entry) = entry else {
            ok = false;
            continue;
        };
        let name = entry.file_name();
        let Some(name) = name.to_str() else { continue };
        let Some(base) = history_base(name) else { continue };
        if !selected.is_empty() && base != selected {
            continue;
        }
        if !entry.file_type().is_ok_and(|kind| kind.is_file() || kind.is_symlink()) {
            ok = false;
            continue;
        }
        files.push(entry.path());
    }
    files.sort_by_key(|path| path.file_name().is_some_and(|name| name == selected));
    for path in files {
        if selected.is_empty() {
            remove_path(&path);
            ok &= fs::symlink_metadata(&path).is_err_and(|e| e.kind() == std::io::ErrorKind::NotFound);
        } else if !ok || fs::remove_file(path).is_err() {
            return false;
        }
    }
    ok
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
    fn custom_roots_preserve_unrelated_files() {
        let root = temp_path("shared");
        let account = root.join("accounts/0123456789abcdef");
        fs::create_dir_all(&account).unwrap();
        for file in ["notes", "accounts/notes", "api.json", "keyring.enc", "accounts/0123456789abcdef/config.json"] {
            fs::write(root.join(file), b"data").unwrap();
        }
        fs::create_dir_all(root.join("login")).unwrap();
        fs::write(root.join("login/other.sqlite"), b"keep").unwrap();
        fs::write(root.join("login/123-456.sqlite-wal"), b"test").unwrap();
        let vars = [("CORVUS_GRAM_DATA_DIR", root.to_str().unwrap()), ("CORVUS_TELEGRAM_DATA_DIR", "/unused")];
        let env = lookup(&vars);
        let targets = backend_data_dirs(env, Path::new("/tmp"));
        assert!(!targets.contains(&root));
        assert!(targets.contains(&account));
        assert!(targets.contains(&root.join("api.json")));
        wipe_paths(&targets);
        assert!(root.join("notes").exists() && root.join("accounts/notes").exists());
        assert!(root.join("login/other.sqlite").is_file());
        assert!(!root.join("login/123-456.sqlite-wal").exists());
        assert!(!account.exists() && !root.join("keyring.enc").exists());
        fs::remove_dir_all(&root).unwrap();
    }

    #[test]
    fn history_cleanup_handles_orphans_and_respects_account_scope() {
        let root = temp_path("history");
        fs::create_dir_all(&root).unwrap();
        let target = "history-0123456789abcdef.corvus";
        let other = "history-fedcba9876543210.corvus";
        let scratch = format!(".{target}.42.5.tmp");
        let orphan = ".history.corvus.migrate.123.4.tmp";
        for name in [target, other, &scratch, orphan, "history-notes.corvus", ".history.corvus.a.4.tmp"] {
            fs::write(root.join(name), b"data").unwrap();
        }
        assert!(remove_history(&root, target));
        assert!(!root.join(target).exists() && !root.join(scratch).exists());
        assert!(root.join(other).exists() && root.join(orphan).exists());
        assert!(remove_history(&root, ""));
        assert!(!root.join(other).exists() && !root.join(orphan).exists());
        assert!(root.join("history-notes.corvus").exists() && root.join(".history.corvus.a.4.tmp").exists());
        fs::remove_dir_all(root).unwrap();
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

        let root = temp_path("signal");
        let account = root.join("accounts/00000000-1111-2222-3333-444444444444");
        fs::create_dir_all(&account).unwrap();
        fs::write(account.join("store.db3"), b"test").unwrap();
        fs::write(root.join("accounts/notes"), b"keep").unwrap();
        fs::write(root.join("keyring.enc"), b"test").unwrap();
        let vars = [("CORVUS_CLI_DIR", root.to_str().unwrap())];
        let targets = signal_targets(&lookup(&vars));
        assert!(targets.contains(&account));
        assert!(targets.contains(&root.join("keyring.enc")));
        assert!(!targets.contains(&root));
        wipe_paths(&targets);
        assert!(root.join("accounts/notes").is_file());
        assert!(!account.exists());
        fs::remove_dir_all(&root).unwrap();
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
