//! The background writer behind the GUI's history store.
//!
//! Writing a record means encrypting it and waiting for an `fsync`; doing that
//! on the GUI thread would show as a stutter on every message. The queue
//! therefore lives here, in Rust, and `HistoryStore` in C++ forwards to it:
//!
//! * **appends are queued, not written.** Everything that is queued when the
//!   worker wakes up goes out as one batch: one write, one `fsync`. A failure is
//!   reported back as an [`Event::AppendFailed`].
//! * **a rewrite is a barrier.** The worker handles the queue in order, so a
//!   queued rewrite runs after the appends before it and before the appends
//!   after it. When it is done, [`Event::RewriteDone`] carries the token the
//!   caller chose for the completion callback.
//! * **everything else waits for the queue.** `rewrite`, `change_passphrase` and
//!   `flush` block until what was queued has been written, so the file always
//!   reflects the calls in the order they were made.
//!
//! A malformed record must not take its neighbours down: when a batch is
//! rejected, every record is retried on its own, so only the bad one is lost.

use std::collections::VecDeque;
use std::ffi::{c_int, c_void};
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Condvar, Mutex};
use std::thread::JoinHandle;

use crate::store::{KdfParams, Record, Store};
use crate::{code, SC_ERR_ARG, SC_ERR_IO, SC_OK};

/// A queued write.
enum Job {
    /// Consecutive records; they are written as one batch. Further appends join
    /// the tail while it is still queued, so a burst becomes a single write.
    Append(Vec<String>),
    /// Replace the whole history with `json` (a JSON array of records) and
    /// report the result under `token`.
    Rewrite { json: String, token: i32 },
}

#[derive(Default)]
struct State {
    jobs: VecDeque<Job>,
    busy: bool,
    stop: bool,
}

/// Where the worker reports finished work. The C ABI passes a function pointer
/// and the caller's context; in Rust the same shape keeps the writer free of a
/// dependency on any particular event loop.
#[derive(Clone, Copy)]
pub struct Sink {
    function: Option<unsafe extern "C" fn(*mut c_void, c_int, c_int, c_int)>,
    user: *mut c_void,
}

// The pointer is only ever handed back to the same function the caller passed;
// the caller is responsible for keeping its context alive until the writer is
// closed (the Qt front end closes the writer before the object goes away).
unsafe impl Send for Sink {}
unsafe impl Sync for Sink {}

impl Sink {
    pub fn new(
        function: Option<unsafe extern "C" fn(*mut c_void, c_int, c_int, c_int)>,
        user: *mut c_void,
    ) -> Sink {
        Sink { function, user }
    }

    /// Kind 0: an append failed (token is unused). Kind 1: a rewrite finished.
    fn send(&self, kind: c_int, token: c_int, code: c_int) {
        if let Some(function) = self.function {
            // The C++ side only forwards to the GUI thread's event loop.
            unsafe { function(self.user, kind, token, code) };
        }
    }
}

struct Inner {
    /// Whether a store is open. Checked without a lock on the append path: taking
    /// the store lock there would make every append wait for the encryption and
    /// `fsync` the worker is in the middle of.
    open: AtomicBool,
    /// The open store. A separate lock from the queue: queueing an append must
    /// never wait for an encryption or an `fsync` to finish.
    store: Mutex<Option<Store>>,
    state: Mutex<State>,
    wake: Condvar,
    idle: Condvar,
    sink: Sink,
}

/// The background writer. Dropping it closes the store, after everything that
/// was queued has been written.
pub struct Writer {
    inner: Arc<Inner>,
    thread: Option<JoinHandle<()>>,
}

impl Writer {
    /// Opens (or creates) the history file and starts the writer thread.
    ///
    /// Returns the decrypted records as JSON text when opening, `None` when the
    /// file was just created.
    pub fn start(
        path: &str,
        passphrase: &str,
        create: bool,
        sink: Sink,
    ) -> Result<(Writer, Option<String>), c_int> {
        let path = Path::new(path);
        let (store, records) = if create {
            (Store::create(path, passphrase, KdfParams::default()).map_err(|e| code(&e))?, None)
        } else {
            let (store, records) = Store::open(path, passphrase).map_err(|e| code(&e))?;
            (store, Some(Record::vec_to_json(&records)))
        };

        let inner = Arc::new(Inner {
            open: AtomicBool::new(true),
            store: Mutex::new(Some(store)),
            state: Mutex::new(State::default()),
            wake: Condvar::new(),
            idle: Condvar::new(),
            sink,
        });
        let worker = {
            let inner = Arc::clone(&inner);
            std::thread::Builder::new()
                .name("history-writer".to_owned())
                .spawn(move || run(inner))
                .map_err(|_| SC_ERR_IO)?
        };
        Ok((Writer { inner, thread: Some(worker) }, records))
    }

    /// Queues one record (a JSON object). [`SC_OK`] means accepted; the write
    /// itself happens on the worker and reports failures as [`Sink`] events.
    pub fn append(&self, record_json: &str) -> c_int {
        if !self.inner.open.load(Ordering::Relaxed) {
            return SC_ERR_ARG;
        }
        let mut state = self.inner.state.lock().unwrap_or_else(|e| e.into_inner());
        match state.jobs.back_mut() {
            Some(Job::Append(batch)) => batch.push(record_json.to_owned()),
            _ => state.jobs.push_back(Job::Append(vec![record_json.to_owned()])),
        }
        drop(state);
        self.inner.wake.notify_one();
        SC_OK
    }

    /// Queues a rewrite of the whole history; `token` comes back with the result.
    pub fn rewrite_async(&self, records_json: &str, token: c_int) -> c_int {
        if !self.inner.open.load(Ordering::Relaxed) {
            return SC_ERR_ARG;
        }
        self.inner
            .state
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .jobs
            .push_back(Job::Rewrite { json: records_json.to_owned(), token });
        self.inner.wake.notify_one();
        SC_OK
    }

    /// Waits for everything queued, then replaces the history.
    pub fn rewrite(&self, records_json: &str) -> c_int {
        self.flush();
        let mut store = self.inner.store.lock().unwrap_or_else(|e| e.into_inner());
        let Some(store) = store.as_mut() else { return SC_ERR_ARG };
        match Record::vec_from_json(records_json) {
            Ok(records) => store.rewrite(&records).err().map(|e| code(&e)).unwrap_or(SC_OK),
            Err(_) => SC_ERR_ARG,
        }
    }

    /// Waits for everything queued, then rotates the key.
    pub fn change_passphrase(&self, old: &str, new: &str) -> c_int {
        self.flush();
        let mut store = self.inner.store.lock().unwrap_or_else(|e| e.into_inner());
        let Some(store) = store.as_mut() else { return SC_ERR_ARG };
        store
            .change_passphrase(old, new, KdfParams::default())
            .err()
            .map(|e| code(&e))
            .unwrap_or(SC_OK)
    }

    /// Blocks until what was queued so far has been written.
    pub fn flush(&self) {
        let mut state = self.inner.state.lock().unwrap_or_else(|e| e.into_inner());
        while !state.jobs.is_empty() || state.busy {
            state = self.inner.idle.wait(state).unwrap_or_else(|e| e.into_inner());
        }
    }

    pub fn is_open(&self) -> bool {
        self.inner.open.load(Ordering::Relaxed)
    }

    /// Writes what is still queued, stops the worker and closes the store.
    pub fn close(&mut self) {
        // Reject new appends first: the worker writes what is already queued
        // before it stops, so nothing accepted gets lost and nothing accepted
        // after this point is silently dropped.
        self.inner.open.store(false, Ordering::Relaxed);
        if let Some(worker) = self.thread.take() {
            {
                let mut state = self.inner.state.lock().unwrap_or_else(|e| e.into_inner());
                state.stop = true;
            }
            self.inner.wake.notify_all();
            let _ = worker.join();
        }
        // Dropping the store wipes the data key (see store.rs).
        *self.inner.store.lock().unwrap_or_else(|e| e.into_inner()) = None;
    }
}

impl Drop for Writer {
    fn drop(&mut self) {
        self.close();
    }
}

fn run(inner: Arc<Inner>) {
    loop {
        let mut batch = {
            let mut state = inner.state.lock().unwrap_or_else(|e| e.into_inner());
            while state.jobs.is_empty() && !state.stop {
                state = inner.wake.wait(state).unwrap_or_else(|e| e.into_inner());
            }
            if state.jobs.is_empty() {
                break; // stopped, and nothing is left to write
            }
            state.busy = true;
            std::mem::take(&mut state.jobs)
        };

        // Rewrites are barriers: appends before them are written first.
        let mut pending: Vec<String> = Vec::new();
        for job in batch.drain(..) {
            match job {
                Job::Append(records) => pending.extend(records),
                Job::Rewrite { json, token } => {
                    if !pending.is_empty() {
                        append_batch(&inner, &pending);
                        pending.clear();
                    }
                    let rc = rewrite(&inner, &json);
                    inner.sink.send(1, token, rc);
                }
            }
        }
        if !pending.is_empty() {
            append_batch(&inner, &pending);
        }

        inner.state.lock().unwrap_or_else(|e| e.into_inner()).busy = false;
        inner.idle.notify_all();
    }
    inner.idle.notify_all();
}

/// One write and one `fsync` for the whole batch.
fn append_batch(inner: &Inner, records: &[String]) {
    let rc = {
        let mut guard = inner.store.lock().unwrap_or_else(|e| e.into_inner());
        let Some(store) = guard.as_mut() else { return };

        let json = format!("[{}]", records.join(","));
        let mut rc = match Record::vec_from_json(&json) {
            Ok(parsed) => store.append_batch(&parsed).err().map(|e| code(&e)).unwrap_or(SC_OK),
            Err(_) => SC_ERR_ARG,
        };
        if rc == SC_ERR_ARG && records.len() > 1 {
            // A malformed record must not take its neighbours down: retry every
            // record on its own so only the bad one is lost.
            rc = SC_OK;
            for record in records {
                let one = match Record::from_json(record) {
                    Ok(parsed) => store.append(&parsed).err().map(|e| code(&e)).unwrap_or(SC_OK),
                    Err(_) => SC_ERR_ARG,
                };
                if one != SC_OK {
                    rc = one;
                }
            }
        }
        rc
    };
    if rc != SC_OK {
        inner.sink.send(0, 0, rc);
    }
}

fn rewrite(inner: &Inner, records_json: &str) -> c_int {
    let mut store = inner.store.lock().unwrap_or_else(|e| e.into_inner());
    let Some(store) = store.as_mut() else { return SC_ERR_ARG };
    match Record::vec_from_json(records_json) {
        Ok(records) => store.rewrite(&records).err().map(|e| code(&e)).unwrap_or(SC_OK),
        Err(_) => SC_ERR_ARG,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SC_ERR_WRONG_PASSPHRASE;
    use std::sync::mpsc::{channel, Receiver, Sender};
    use std::time::{Duration, Instant};

    /// Collects the events the writer would hand to C++.
    fn quiet() -> Sink {
        sink().0
    }

    fn sink() -> (Sink, Receiver<(i32, i32, i32)>) {
        let (sender, receiver): (Sender<(i32, i32, i32)>, _) = channel();
        let boxed = Box::new(sender);
        unsafe extern "C" fn forward(user: *mut c_void, kind: c_int, token: c_int, code: c_int) {
            let sender = unsafe { &*(user as *const Sender<(i32, i32, i32)>) };
            let _ = sender.send((kind, token, code));
        }
        // The sender lives as long as the writer does; it is leaked here because
        // the test process is short-lived and the C++ side owns its context the
        // same way.
        let user = Box::into_raw(boxed) as *mut c_void;
        (Sink::new(Some(forward), user), receiver)
    }

    fn tmp(name: &str) -> String {
        let dir = std::env::temp_dir().join(format!("sc-writer-{}-{name}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        dir.join("h.corvus").to_str().unwrap().to_owned()
    }

    fn record(ts: i64) -> String {
        format!(r#"{{"t":"m","c":"+49","ts":{ts},"s":"A","x":"text","o":false}}"#)
    }

    fn timestamps(records_json: &str) -> Vec<i64> {
        Record::vec_from_json(records_json)
            .unwrap()
            .iter()
            .map(|r| match r {
                Record::Msg { ts, .. } => *ts,
                other => panic!("unexpected record {other:?}"),
            })
            .collect()
    }

    #[test]
    fn appends_are_written_in_order_and_survive_a_close() {
        let path = tmp("order");
        let (sink, _events) = sink();
        {
            let (mut writer, records) = Writer::start(&path, "pw", true, sink).unwrap();
            assert!(records.is_none());
            for ts in 0..200 {
                assert_eq!(writer.append(&record(ts)), SC_OK);
            }
            writer.close();
        }
        let (mut writer, records) = Writer::start(&path, "pw", false, quiet()).unwrap();
        writer.close();
        assert_eq!(timestamps(&records.unwrap()), (0..200).collect::<Vec<_>>());
    }

    #[test]
    fn a_rewrite_is_ordered_between_the_appends_around_it() {
        let path = tmp("barrier");
        let (sink, events) = sink();
        let (mut writer, _) = Writer::start(&path, "pw", true, sink).unwrap();
        for ts in 0..50 {
            writer.append(&record(ts));
        }
        let kept: Vec<i64> = (0..50).step_by(2).collect();
        let snapshot = format!("[{}]", kept.iter().map(|ts| record(*ts)).collect::<Vec<_>>().join(","));
        assert_eq!(writer.rewrite_async(&snapshot, 7), SC_OK);
        for ts in 100..120 {
            writer.append(&record(ts));
        }
        writer.flush();
        assert_eq!(events.recv_timeout(Duration::from_secs(10)).unwrap(), (1, 7, SC_OK));
        writer.close();

        let (mut writer, records) = Writer::start(&path, "pw", false, quiet()).unwrap();
        writer.close();
        let mut expected = kept;
        expected.extend(100..120);
        assert_eq!(timestamps(&records.unwrap()), expected);
    }

    #[test]
    fn a_sync_rewrite_waits_for_the_queue() {
        let path = tmp("sync");
        let (mut writer, _) = Writer::start(&path, "pw", true, quiet()).unwrap();
        for ts in 0..200 {
            writer.append(&record(ts));
        }
        assert_eq!(writer.rewrite(&format!("[{}]", record(7))), SC_OK);
        writer.append(&record(999));
        writer.close();

        let (mut writer, records) = Writer::start(&path, "pw", false, quiet()).unwrap();
        writer.close();
        assert_eq!(timestamps(&records.unwrap()), vec![7, 999]);
    }

    #[test]
    fn a_malformed_record_does_not_take_its_neighbours_down() {
        let path = tmp("malformed");
        let (sink, events) = sink();
        let (mut writer, _) = Writer::start(&path, "pw", true, sink).unwrap();
        writer.append(&record(1));
        writer.append(r#"{"t":"no-such-kind"}"#);
        writer.append(&record(2));
        writer.close();

        let (mut writer, records) = Writer::start(&path, "pw", false, quiet()).unwrap();
        writer.close();
        assert_eq!(timestamps(&records.unwrap()), vec![1, 2]);
        assert_eq!(events.recv_timeout(Duration::from_secs(10)).unwrap(), (0, 0, SC_ERR_ARG));
    }

    #[test]
    fn a_closed_writer_rejects_new_work() {
        let path = tmp("closed");
        let (mut writer, _) = Writer::start(&path, "pw", true, quiet()).unwrap();
        writer.close();
        assert_eq!(writer.append(&record(1)), SC_ERR_ARG);
        assert_eq!(writer.rewrite_async("[]", 1), SC_ERR_ARG);
        assert_eq!(writer.rewrite("[]"), SC_ERR_ARG);
        assert!(!writer.is_open());
        writer.flush(); // does not hang
    }

    #[test]
    fn the_wrong_passphrase_is_reported_and_no_writer_starts() {
        let path = tmp("passphrase");
        {
            let (mut writer, _) = Writer::start(&path, "right", true, quiet()).unwrap();
            writer.close();
        }
        // Writer has no Debug, so unwrap_err is not available.
        assert!(matches!(Writer::start(&path, "wrong", false, quiet()), Err(SC_ERR_WRONG_PASSPHRASE)));

        let (mut writer, _) = Writer::start(&path, "right", false, quiet()).unwrap();
        assert_eq!(writer.change_passphrase("right", "new"), SC_OK);
        writer.append(&record(3));
        writer.close();
        assert!(matches!(Writer::start(&path, "right", false, quiet()), Err(SC_ERR_WRONG_PASSPHRASE)));
        let (mut writer, records) = Writer::start(&path, "new", false, quiet()).unwrap();
        writer.close();
        assert_eq!(timestamps(&records.unwrap()), vec![3]);
    }

    #[test]
    fn flush_waits_for_a_burst_of_appends() {
        let path = tmp("flush");
        let (mut writer, _) = Writer::start(&path, "pw", true, quiet()).unwrap();
        let started = Instant::now();
        for ts in 0..500 {
            writer.append(&record(ts));
        }
        writer.flush();
        assert!(started.elapsed() < Duration::from_secs(30));
        writer.close();
        let (mut writer, records) = Writer::start(&path, "pw", false, quiet()).unwrap();
        writer.close();
        assert_eq!(timestamps(&records.unwrap()).len(), 500);
    }
}
