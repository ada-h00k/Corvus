//! Encrypted chat-history store with a small C ABI for the Qt GUI.
//!
//! All data crosses the boundary as UTF-8 JSON strings (see `store::Record`).
//! The handle is single-threaded from the caller's point of view: use it from
//! one thread at a time.

pub mod json;
pub mod rng;
pub mod secret;
pub mod store;
pub mod writer;

use std::ffi::{c_char, c_int, c_void, CStr, CString};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::path::Path;

use store::{KdfParams, Record, Store, StoreError};

pub const SC_OK: c_int = 0;
pub const SC_ERR_WRONG_PASSPHRASE: c_int = 1;
pub const SC_ERR_CORRUPT: c_int = 2;
pub const SC_ERR_EXISTS: c_int = 3;
pub const SC_ERR_IO: c_int = 4;
pub const SC_ERR_CRYPTO: c_int = 5;
pub const SC_ERR_ARG: c_int = 6;
pub const SC_ERR_PANIC: c_int = 7;

/// Opaque handle exposed to C.
pub struct ScStore(Store);

pub(crate) fn code(e: &StoreError) -> c_int {
    match e {
        StoreError::EmptyPassphrase => SC_ERR_ARG,
        StoreError::WrongPassphrase => SC_ERR_WRONG_PASSPHRASE,
        StoreError::Corrupt(_) => SC_ERR_CORRUPT,
        StoreError::AlreadyExists => SC_ERR_EXISTS,
        StoreError::Io(_) => SC_ERR_IO,
        StoreError::Crypto(_) => SC_ERR_CRYPTO,
        // An oversized record is a rejected argument, not a broken store. The
        // append-batch fallback in HistoryStore retries records one by one on
        // SC_ERR_ARG, so only the oversized record is lost, not its neighbours.
        StoreError::TooLarge(_) => SC_ERR_ARG,
    }
}

unsafe fn cstr<'a>(p: *const c_char) -> Option<&'a str> {
    if p.is_null() {
        None
    } else {
        CStr::from_ptr(p).to_str().ok()
    }
}

unsafe fn set(err: *mut c_int, v: c_int) {
    if !err.is_null() {
        *err = v;
    }
}

/// Run `f`, turning a panic into `on_panic` (unwinding across `extern "C"` is UB).
fn guard<T>(on_panic: T, f: impl FnOnce() -> T) -> T {
    catch_unwind(AssertUnwindSafe(f)).unwrap_or(on_panic)
}

/// Rotate a profile with all its writers closed.
///
/// # Safety
/// All arguments must be valid null-terminated UTF-8 strings during the call.
#[no_mangle]
pub unsafe extern "C" fn sc_store_rotate(dir: *const c_char, old: *const c_char, new: *const c_char) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(dir), Some(old), Some(new)) = (cstr(dir), cstr(old), cstr(new)) else { return SC_ERR_ARG };
        Store::rotate(Path::new(dir), old, new, KdfParams::default()).map_or_else(|e| code(&e), |_| SC_OK)
    })
}

/// Complete or roll back a pending profile rotation.
///
/// # Safety
/// The directory must be a null-terminated UTF-8 string during the call.
#[no_mangle]
pub unsafe extern "C" fn sc_store_finish_rotation(dir: *const c_char, commit: c_int) -> c_int {
    guard(SC_ERR_PANIC, || {
        let Some(dir) = cstr(dir) else { return SC_ERR_ARG };
        Store::finish_rotation(Path::new(dir), commit != 0).map_or_else(|e| code(&e), |_| SC_OK)
    })
}

/// Inspect the legacy file without repairing it. Free the resulting JSON with sc_string_free.
///
/// # Safety
/// Both strings must be valid null-terminated UTF-8. The output must be writable.
#[no_mangle]
pub unsafe extern "C" fn sc_store_legacy_chats(
    path: *const c_char,
    pass: *const c_char,
    out: *mut *mut c_char,
) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(path), Some(pass), Some(out)) = (cstr(path), cstr(pass), out.as_mut()) else {
            return SC_ERR_ARG;
        };
        *out = std::ptr::null_mut();
        match Store::legacy_chats(Path::new(path), pass) {
            Ok(json) => {
                let Ok(text) = CString::new(json) else { return SC_ERR_CORRUPT };
                *out = text.into_raw();
                SC_OK
            }
            Err(e) => code(&e),
        }
    })
}

/// Split the legacy store using a JSON object mapping every conversation to its filename.
///
/// # Safety
/// Arguments must be valid null-terminated UTF-8 strings for the duration of this call.
#[no_mangle]
pub unsafe extern "C" fn sc_store_migrate(path: *const c_char, pass: *const c_char, routes: *const c_char) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(path), Some(pass), Some(routes)) = (cstr(path), cstr(pass), cstr(routes)) else {
            return SC_ERR_ARG;
        };
        let Ok(json::Value::Obj(routes)) = json::Value::parse(routes) else { return SC_ERR_ARG };
        match Store::migrate(Path::new(path), pass, &routes, KdfParams::default()) {
            Ok(()) => SC_OK,
            Err(e) => code(&e),
        }
    })
}

/// 1 if a history file exists at `path`, else 0.
#[no_mangle]
pub unsafe extern "C" fn sc_store_exists(path: *const c_char) -> c_int {
    match cstr(path) {
        Some(p) => Store::exists(Path::new(p)) as c_int,
        None => 0,
    }
}

/// Create a new, empty, encrypted history file. Returns NULL on error (`*err` set).
#[no_mangle]
pub unsafe extern "C" fn sc_store_create(path: *const c_char, pass: *const c_char, err: *mut c_int) -> *mut ScStore {
    guard(std::ptr::null_mut(), || {
        let (Some(path), Some(pass)) = (cstr(path), cstr(pass)) else {
            set(err, SC_ERR_ARG);
            return std::ptr::null_mut();
        };
        match Store::create(Path::new(path), pass, KdfParams::default()) {
            Ok(s) => {
                set(err, SC_OK);
                Box::into_raw(Box::new(ScStore(s)))
            }
            Err(e) => {
                set(err, code(&e));
                std::ptr::null_mut()
            }
        }
    })
}

/// Open and decrypt. On success `*records_json` receives a JSON array of all
/// records (free with `sc_string_free`). Returns NULL on error (`*err` set).
#[no_mangle]
pub unsafe extern "C" fn sc_store_open(
    path: *const c_char,
    pass: *const c_char,
    records_json: *mut *mut c_char,
    err: *mut c_int,
) -> *mut ScStore {
    guard(std::ptr::null_mut(), || {
        let (Some(path), Some(pass)) = (cstr(path), cstr(pass)) else {
            set(err, SC_ERR_ARG);
            return std::ptr::null_mut();
        };
        match Store::open(Path::new(path), pass) {
            Ok((s, recs)) => {
                if !records_json.is_null() {
                    let json = Record::vec_to_json(&recs);
                    *records_json = CString::new(json).map(CString::into_raw).unwrap_or(std::ptr::null_mut());
                }
                set(err, SC_OK);
                Box::into_raw(Box::new(ScStore(s)))
            }
            Err(e) => {
                set(err, code(&e));
                std::ptr::null_mut()
            }
        }
    })
}

/// Encrypt and append one record (a JSON object). Returns 0 or an error code.
#[no_mangle]
pub unsafe extern "C" fn sc_store_append(s: *mut ScStore, record_json: *const c_char) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(s), Some(j)) = (s.as_mut(), cstr(record_json)) else { return SC_ERR_ARG };
        let Ok(rec) = Record::from_json(j) else { return SC_ERR_ARG };
        match s.0.append(&rec) {
            Ok(()) => SC_OK,
            Err(e) => code(&e),
        }
    })
}

/// Encrypt and append a JSON array of records with a single fsync. Returns 0 or an error code.
#[no_mangle]
pub unsafe extern "C" fn sc_store_append_batch(s: *mut ScStore, records_json: *const c_char) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(s), Some(j)) = (s.as_mut(), cstr(records_json)) else { return SC_ERR_ARG };
        let Ok(recs) = Record::vec_from_json(j) else { return SC_ERR_ARG };
        match s.0.append_batch(&recs) {
            Ok(()) => SC_OK,
            Err(e) => code(&e),
        }
    })
}

/// Replace the whole history by a JSON array of records (compaction/delete).
#[no_mangle]
pub unsafe extern "C" fn sc_store_rewrite(s: *mut ScStore, records_json: *const c_char) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(s), Some(j)) = (s.as_mut(), cstr(records_json)) else { return SC_ERR_ARG };
        let Ok(recs) = Record::vec_from_json(j) else { return SC_ERR_ARG };
        match s.0.rewrite(&recs) {
            Ok(()) => SC_OK,
            Err(e) => code(&e),
        }
    })
}

/// Change the passphrase (rotates the data key and re-encrypts all records).
#[no_mangle]
pub unsafe extern "C" fn sc_store_change_passphrase(s: *mut ScStore, old: *const c_char, new: *const c_char) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(s), Some(old), Some(new)) = (s.as_mut(), cstr(old), cstr(new)) else { return SC_ERR_ARG };
        match s.0.change_passphrase(old, new, KdfParams::default()) {
            Ok(()) => SC_OK,
            Err(e) => code(&e),
        }
    })
}

/// Close the store and wipe the key from memory.
#[no_mangle]
pub unsafe extern "C" fn sc_store_close(s: *mut ScStore) {
    if !s.is_null() {
        drop(Box::from_raw(s));
    }
}

#[no_mangle]
pub unsafe extern "C" fn sc_string_free(s: *mut c_char) {
    if !s.is_null() {
        drop(CString::from_raw(s));
    }
}

// ---- background writer ----------------------------------------------------
//
// The queue, the batching and the ordering live in `writer.rs`. The Qt front
// end only forwards to it (see src/HistoryStore.cpp): it hands over a callback
// for finished work and a context pointer, and the writer calls it from its own
// thread whenever an append failed or a queued rewrite is done.

/// Called from the writer thread. `kind` 0 = append failed, 1 = rewrite done.
/// The callback must not block: the Qt side only posts to its event loop.
pub type ScEventFn = unsafe extern "C" fn(user: *mut c_void, kind: c_int, token: c_int, code: c_int);

/// Opaque handle with an open store and a running writer thread.
pub struct ScWriter(writer::Writer);

/// Opens (`create` = 0) or creates (`create` = 1) the history file and starts the
/// background writer. Returns NULL on error (`*err` set).
/// On success `*records_json` holds the decrypted records when opening (free with
/// `sc_string_free`); it stays NULL when the file was created.
#[no_mangle]
pub unsafe extern "C" fn sc_writer_start(
    path: *const c_char,
    pass: *const c_char,
    create: c_int,
    records_json: *mut *mut c_char,
    err: *mut c_int,
    on_event: Option<ScEventFn>,
    user: *mut c_void,
) -> *mut ScWriter {
    guard(std::ptr::null_mut(), || {
        let (Some(path), Some(pass)) = (cstr(path), cstr(pass)) else {
            set(err, SC_ERR_ARG);
            return std::ptr::null_mut();
        };
        match writer::Writer::start(path, pass, create != 0, writer::Sink::new(on_event, user)) {
            Ok((w, records)) => {
                if !records_json.is_null() {
                    if let Some(records) = records {
                        *records_json = CString::new(records).map(CString::into_raw).unwrap_or(std::ptr::null_mut());
                    }
                }
                set(err, SC_OK);
                Box::into_raw(Box::new(ScWriter(w)))
            }
            Err(e) => {
                set(err, e);
                std::ptr::null_mut()
            }
        }
    })
}

/// Queues one record (a JSON object). Returns 0 or an error code.
#[no_mangle]
pub unsafe extern "C" fn sc_writer_append(w: *mut ScWriter, record_json: *const c_char) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(w), Some(j)) = (w.as_ref(), cstr(record_json)) else { return SC_ERR_ARG };
        w.0.append(j)
    })
}

/// Queues a rewrite of the whole history (a JSON array of records). `token` is
/// reported back with the result.
#[no_mangle]
pub unsafe extern "C" fn sc_writer_rewrite_async(w: *mut ScWriter, records_json: *const c_char, token: c_int) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(w), Some(j)) = (w.as_ref(), cstr(records_json)) else { return SC_ERR_ARG };
        w.0.rewrite_async(j, token)
    })
}

/// Waits for queued work, then replaces the whole history. Returns 0 or an error code.
#[no_mangle]
pub unsafe extern "C" fn sc_writer_rewrite(w: *mut ScWriter, records_json: *const c_char) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(w), Some(j)) = (w.as_ref(), cstr(records_json)) else { return SC_ERR_ARG };
        w.0.rewrite(j)
    })
}

/// Waits for queued work, then rotates the key. Returns 0 or an error code.
#[no_mangle]
pub unsafe extern "C" fn sc_writer_change_passphrase(w: *mut ScWriter, old: *const c_char, new: *const c_char) -> c_int {
    guard(SC_ERR_PANIC, || {
        let (Some(w), Some(old), Some(new)) = (w.as_ref(), cstr(old), cstr(new)) else {
            return SC_ERR_ARG;
        };
        w.0.change_passphrase(old, new)
    })
}

/// Blocks until everything queued so far has been written.
#[no_mangle]
pub unsafe extern "C" fn sc_writer_flush(w: *mut ScWriter) {
    if let Some(w) = w.as_ref() {
        w.0.flush();
    }
}

/// Writes what is still queued, stops the writer thread and closes the store.
#[no_mangle]
pub unsafe extern "C" fn sc_writer_close(w: *mut ScWriter) {
    if !w.is_null() {
        drop(Box::from_raw(w)); // Writer::drop closes the store
    }
}

#[cfg(test)]
mod ffi_tests {
    use super::*;

    fn c(s: &str) -> CString {
        CString::new(s).unwrap()
    }

    #[test]
    fn c_abi_roundtrip() {
        let dir = std::env::temp_dir().join(format!("sc-ffi-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let path = c(dir.join("h.corvus").to_str().unwrap());
        let (pw, pw2) = (c("correct horse"), c("battery staple"));
        let rec = |t: &str| c(&format!(r#"{{"t":"m","c":"+49","ts":1,"s":"A","x":"{t}","o":false}}"#));

        unsafe {
            assert_eq!(sc_store_exists(path.as_ptr()), 0);
            let mut err = -1;
            let s = sc_store_create(path.as_ptr(), pw.as_ptr(), &mut err);
            assert!(!s.is_null() && err == SC_OK);
            assert_eq!(sc_store_append(s, rec("one").as_ptr()), SC_OK);
            assert_eq!(sc_store_append(s, rec("two").as_ptr()), SC_OK);
            assert_eq!(sc_store_append(s, c("not json").as_ptr()), SC_ERR_ARG);
            sc_store_close(s);
            assert_eq!(sc_store_exists(path.as_ptr()), 1);

            let mut out: *mut c_char = std::ptr::null_mut();
            let bad = sc_store_open(path.as_ptr(), pw2.as_ptr(), &mut out, &mut err);
            assert!(bad.is_null() && err == SC_ERR_WRONG_PASSPHRASE);

            let s = sc_store_open(path.as_ptr(), pw.as_ptr(), &mut out, &mut err);
            assert!(!s.is_null() && err == SC_OK);
            let json = CStr::from_ptr(out).to_str().unwrap().to_string();
            sc_string_free(out);
            assert!(json.contains("one") && json.contains("two"));

            assert_eq!(sc_store_change_passphrase(s, pw.as_ptr(), pw2.as_ptr()), SC_OK);
            assert_eq!(sc_store_rewrite(s, c(&format!("[{}]", rec("only").to_str().unwrap())).as_ptr()), SC_OK);
            sc_store_close(s);

            let s = sc_store_open(path.as_ptr(), pw2.as_ptr(), &mut out, &mut err);
            assert!(!s.is_null());
            let json = CStr::from_ptr(out).to_str().unwrap().to_string();
            sc_string_free(out);
            assert!(json.contains("only") && !json.contains("one"));
            sc_store_close(s);
        }
    }

    #[test]
    fn writer_abi_queues_writes_and_reports_events() {
        use std::sync::Mutex;

        // What the Qt front end passes in: a context pointer and a callback.
        unsafe extern "C" fn collect(user: *mut c_void, kind: c_int, token: c_int, code: c_int) {
            let events = unsafe { &*(user as *const Mutex<Vec<(c_int, c_int, c_int)>>) };
            events.lock().unwrap().push((kind, token, code));
        }

        let dir = std::env::temp_dir().join(format!("sc-writer-abi-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let path = c(dir.join("h.corvus").to_str().unwrap());
        let pw = c("correct horse");
        let rec = |ts: i64| c(&format!(r#"{{"t":"m","c":"+49","ts":{ts},"s":"A","x":"t","o":false}}"#));
        let events: Mutex<Vec<(c_int, c_int, c_int)>> = Mutex::new(Vec::new());
        let context = &events as *const Mutex<Vec<(c_int, c_int, c_int)>> as *mut c_void;

        unsafe {
            let mut err = -1;
            let mut records: *mut c_char = std::ptr::null_mut();
            let w = sc_writer_start(
                path.as_ptr(),
                pw.as_ptr(),
                1,
                &mut records,
                &mut err,
                Some(collect),
                context,
            );
            assert!(!w.is_null() && err == SC_OK);
            assert!(records.is_null(), "creating a file returns no records");

            for ts in 0..100 {
                assert_eq!(sc_writer_append(w, rec(ts).as_ptr()), SC_OK);
            }
            assert_eq!(sc_writer_rewrite_async(w, c("[]").as_ptr(), 42), SC_OK);
            // Accepted here, rejected by the writer: the handler must hear about it.
            assert_eq!(sc_writer_append(w, c("not json").as_ptr()), SC_OK);
            sc_writer_flush(w);

            let collected = events.lock().unwrap().clone();
            assert!(collected.contains(&(1, 42, SC_OK)), "rewrite done event: {collected:?}");
            assert!(collected.iter().any(|e| e.0 == 0 && e.2 == SC_ERR_ARG), "append failed event: {collected:?}");

            sc_writer_close(w);

            let mut err = -1;
            let w = sc_writer_start(
                path.as_ptr(),
                pw.as_ptr(),
                0,
                &mut records,
                &mut err,
                Some(collect),
                context,
            );
            assert!(!w.is_null() && err == SC_OK);
            let json = CStr::from_ptr(records).to_str().unwrap().to_string();
            sc_string_free(records);
            assert_eq!(json, "[]", "the queued rewrite replaced the history");
            sc_writer_close(w);
        }
    }
}
