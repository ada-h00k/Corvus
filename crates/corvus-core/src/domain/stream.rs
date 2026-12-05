//! The backend's stdout as a stream of lines, and the pacing rules that keep
//! the GUI thread responsive while they are handled.
//!
//! `corvus-cli` writes newline-delimited JSON on its standard output. Reading
//! it is nothing but buffering: a line can arrive in many chunks (a base64
//! attachment is a single line of several megabytes), and a chunk can hold many
//! lines. [`StreamBuffer`] turns the chunks into complete, trimmed lines.
//!
//! Two queues are kept apart on purpose:
//!
//! * **foreground** — answers to calls, typing events and download notices. They
//!   are cheap and someone is waiting for them, so they are handled at once.
//! * **backlog** — `receive` notifications. After a reconnect the backend
//!   replays everything it missed, and each message costs history writes, list
//!   rebuilds and notifications. They are worked off in slices so the window
//!   keeps painting and typing meanwhile.
//!
//! The queues are independent of the process: [`StreamBuffer::reset`] (a
//! `stop()` or `start()`) drops the partial line and the answers that belonged
//! to the old process but keeps the queued messages — they were already read
//! from the backend and must not be lost.
//!
//! The clock is *not* here in the sense of timers: the Qt side owns the event
//! loop. This module owns the policy (how long a slice may take, how long the
//! pause between two slices is); [`SliceClock`] only answers "is the budget of
//! this slice used up?".

use std::collections::VecDeque;
use std::time::{Duration, Instant};

/// How long [`StreamBuffer::foreground`] lines may be handled in one go before
/// the loop must hand control back to the event loop.
pub const DRAIN_SLICE: Duration = Duration::from_millis(12);

/// The share of the GUI thread the backlog may take per slice.
pub const BACKLOG_SLICE: Duration = Duration::from_millis(10);

/// The pause between two backlog slices: painting, typing and the answers from
/// the drain pass come first.
pub const BACKLOG_PAUSE_MS: i32 = 6;

/// How far into a line [`is_receive_line`] looks for the method name.
const RECEIVE_HEAD_BYTES: usize = 200;

/// Buffered stdout plus the two queues the drain loop pulls from.
#[derive(Default)]
pub struct StreamBuffer {
    /// Bytes that did not form a complete line yet.
    pending: Vec<u8>,
    /// No `'\n'` exists in `pending` before this offset: a line that arrives in
    /// many chunks is not scanned from its start again for every chunk.
    search_from: usize,
    foreground: VecDeque<Vec<u8>>,
    backlog: VecDeque<Vec<u8>>,
}

impl StreamBuffer {
    /// Appends one chunk of stdout and queues every complete line it completes.
    ///
    /// Lines are trimmed (Qt's `QByteArray::trimmed` rules) and empty ones are
    /// dropped. Classification happens here, before any callback runs, so that
    /// nothing a callback does — `stop()`, `start()` — can lose a line that was
    /// already read from the backend.
    pub fn push(&mut self, chunk: &[u8]) {
        if chunk.is_empty() {
            return;
        }
        self.pending.extend_from_slice(chunk);
        self.split_lines();
    }

    fn split_lines(&mut self) {
        let mut pos = 0;
        loop {
            let from = pos.max(self.search_from);
            if from >= self.pending.len() {
                break;
            }
            let Some(offset) = self.pending[from..].iter().position(|byte| *byte == b'\n') else {
                break;
            };
            let end = from + offset;
            let line = trim_whitespace(&self.pending[pos..end]);
            pos = end + 1;
            if line.is_empty() {
                continue;
            }
            if is_receive_line(line) {
                self.backlog.push_back(line.to_vec());
            } else {
                self.foreground.push_back(line.to_vec());
            }
        }
        self.pending.drain(..pos);
        // Whatever is left is one incomplete line.
        self.search_from = self.pending.len();
    }

    /// The next line to handle now: an answer, a typing event, a download notice.
    pub fn take_foreground(&mut self) -> Option<Vec<u8>> {
        self.foreground.pop_front()
    }

    pub fn foreground_empty(&self) -> bool {
        self.foreground.is_empty()
    }

    /// Drops the answers of the previous process together with the partial line.
    ///
    /// The backlog stays: those messages were read from the backend, so a
    /// `stop()`/`start()` (a reconnect) must not throw them away.
    pub fn clear_foreground(&mut self) {
        self.foreground.clear();
        self.pending.clear();
        self.search_from = 0;
    }

    /// The same as [`StreamBuffer::clear_foreground`], for the whole buffer.
    pub fn reset(&mut self) {
        self.clear_foreground();
    }

    /// The next queued `receive` line, oldest first.
    pub fn take_backlog(&mut self) -> Option<Vec<u8>> {
        self.backlog.pop_front()
    }

    pub fn backlog_empty(&self) -> bool {
        self.backlog.is_empty()
    }

    pub fn backlog_len(&self) -> usize {
        self.backlog.len()
    }
}

/// `{"jsonrpc":"2.0","method":"receive","params":{…}}` recognised from the
/// start of the line, without parsing it — a parse is the expensive part.
///
/// `receiveTyping` does not match: it answers a typing indicator and is as cheap
/// as any other foreground event.
pub fn is_receive_line(line: &[u8]) -> bool {
    let head = &line[..line.len().min(RECEIVE_HEAD_BYTES)];
    contains(head, b"\"method\"") && contains(head, b"\"receive\"")
}

/// `QByteArray::trimmed` trims exactly these six characters.
fn trim_whitespace(bytes: &[u8]) -> &[u8] {
    let is_space = |byte: &u8| matches!(byte, b' ' | b'\t' | b'\n' | b'\x0b' | b'\x0c' | b'\r');
    let start = bytes.iter().position(|byte| !is_space(byte)).unwrap_or(bytes.len());
    let end = bytes.iter().rposition(|byte| !is_space(byte)).map_or(start, |last| last + 1);
    &bytes[start..end]
}

fn contains(haystack: &[u8], needle: &[u8]) -> bool {
    !needle.is_empty() && haystack.windows(needle.len()).any(|window| window == needle)
}

/// Measures how long the current slice has been running.
///
/// One instance is enough: the drain pass and the backlog pass never run at the
/// same time (both are driven from the GUI thread).
#[derive(Default)]
pub struct SliceClock {
    started: Option<Instant>,
}

impl SliceClock {
    /// Starts a new slice.
    pub fn begin(&mut self) {
        self.started = Some(Instant::now());
    }

    /// Whether the slice has used up `budget`. A clock that was never started
    /// never spends its budget.
    pub fn spent(&self, budget: Duration) -> bool {
        self.started.is_some_and(|start| start.elapsed() >= budget)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn lines(buffer: &mut StreamBuffer) -> (Vec<String>, Vec<String>) {
        let mut foreground = Vec::new();
        while let Some(line) = buffer.take_foreground() {
            foreground.push(String::from_utf8(line).unwrap());
        }
        let mut backlog = Vec::new();
        while let Some(line) = buffer.take_backlog() {
            backlog.push(String::from_utf8(line).unwrap());
        }
        (foreground, backlog)
    }

    fn receive(timestamp: i64) -> String {
        format!(
            "{{\"jsonrpc\":\"2.0\",\"method\":\"receive\",\"params\":{{\"envelope\":{{\"timestamp\":{timestamp}}}}}}}"
        )
    }

    #[test]
    fn splits_chunks_into_complete_lines() {
        let mut buffer = StreamBuffer::default();
        buffer.push(receive(1).as_bytes());
        buffer.push(b"\n");
        assert_eq!(buffer.backlog_len(), 1);
        assert!(buffer.foreground_empty());
        let (foreground, backlog) = lines(&mut buffer);
        assert!(foreground.is_empty());
        assert_eq!(backlog, vec![receive(1)]);
    }

    #[test]
    fn keeps_an_incomplete_line_until_the_rest_arrives() {
        let mut buffer = StreamBuffer::default();
        buffer.push(b"{\"id\":7,\"result\":\"po");
        assert!(buffer.foreground_empty());
        buffer.push(b"ng\"}\n");
        let (foreground, backlog) = lines(&mut buffer);
        assert_eq!(foreground, vec!["{\"id\":7,\"result\":\"pong\"}".to_owned()]);
        assert!(backlog.is_empty());
    }

    #[test]
    fn handles_several_lines_in_one_chunk_and_trims_them() {
        let mut buffer = StreamBuffer::default();
        buffer.push(
            "\r\n  {\"id\":1,\"result\":0}  \n\n\t{\"id\":2,\"result\":0}\x0b\n".as_bytes(),
        );
        let (foreground, backlog) = lines(&mut buffer);
        assert_eq!(
            foreground,
            vec!["{\"id\":1,\"result\":0}".to_owned(), "{\"id\":2,\"result\":0}".to_owned()]
        );
        assert!(backlog.is_empty());
    }

    #[test]
    fn separates_messages_from_answers_and_typing_events() {
        let mut buffer = StreamBuffer::default();
        let typing = "{\"jsonrpc\":\"2.0\",\"method\":\"receiveTyping\",\"params\":{}}";
        let notice = "{\"jsonrpc\":\"2.0\",\"method\":\"attachmentDownloaded\",\"params\":{}}";
        buffer.push(format!("{}\n{}\n{}\n{}\n", receive(2), typing, receive(3), notice).as_bytes());

        let (foreground, backlog) = lines(&mut buffer);
        assert_eq!(backlog, vec![receive(2), receive(3)]);
        assert_eq!(foreground, vec![typing.to_owned(), notice.to_owned()]);
    }

    #[test]
    fn a_long_line_is_split_across_many_chunks() {
        let mut buffer = StreamBuffer::default();
        let payload = "A".repeat(3 * 1024 * 1024);
        let line = format!("{{\"id\":1,\"result\":\"{payload}\"}}");
        // 64 KiB chunks, like a pipe hands them over.
        for chunk in line.as_bytes().chunks(64 * 1024) {
            buffer.push(chunk);
        }
        assert!(buffer.foreground_empty());
        buffer.push(b"\n");
        let (foreground, backlog) = lines(&mut buffer);
        assert_eq!(foreground.len(), 1);
        assert_eq!(foreground[0], line);
        assert!(backlog.is_empty());
    }

    #[test]
    fn the_backlog_survives_a_restart_and_the_answers_do_not() {
        let mut buffer = StreamBuffer::default();
        buffer.push(format!("{}\n{}\n", receive(4), "{\"id\":8,\"result\":1}").as_bytes());
        // A line of the old process that never became complete.
        buffer.push(b"{\"id\":9,\"result\":\"unfinished");
        assert_eq!(buffer.backlog_len(), 1);
        assert_eq!(buffer.foreground, vec![br#"{"id":8,"result":1}"#.to_vec()]);

        buffer.reset();
        assert!(buffer.foreground_empty());
        assert_eq!(buffer.backlog_len(), 1, "queued messages are kept");
        let (foreground, backlog) = lines(&mut buffer);
        assert!(foreground.is_empty());
        assert_eq!(backlog, vec![receive(4)]);
    }

    #[test]
    fn an_empty_chunk_changes_nothing() {
        let mut buffer = StreamBuffer::default();
        buffer.push(b"");
        assert!(buffer.foreground_empty());
        assert!(buffer.backlog_empty());
    }

    #[test]
    fn recognises_receive_lines_without_parsing() {
        assert!(is_receive_line(receive(1).as_bytes()));
        assert!(is_receive_line(
            br#"{"method":"receive","params":{"envelope":{}}}"#
        ));
        assert!(!is_receive_line(
            br#"{"jsonrpc":"2.0","method":"receiveTyping","params":{}}"#
        ));
        assert!(!is_receive_line(br#"{"id":1,"result":"receive"}"#));
        // Only the head of the line is inspected.
        let far = format!("{{\"pad\":\"{}\",\"method\":\"receive\"}}", "A".repeat(500));
        assert!(!is_receive_line(far.as_bytes()));
    }

    #[test]
    fn the_slice_budget_is_spent_only_after_it_started() {
        let mut clock = SliceClock::default();
        assert!(!clock.spent(Duration::ZERO), "a clock that never started");

        clock.begin();
        assert!(clock.spent(Duration::ZERO));
        assert!(!clock.spent(Duration::from_secs(3600)));

        std::thread::sleep(Duration::from_millis(2));
        assert!(clock.spent(Duration::from_millis(1)));
        assert!(!clock.spent(Duration::from_secs(3600)));
    }

    #[test]
    fn the_slice_budgets_keep_the_drain_pass_short() {
        // The GUI thread handles every line itself: a slice must stay well below
        // a frame, and the pause must let it be scheduled promptly.
        assert!(DRAIN_SLICE.as_millis() <= 12);
        assert!(BACKLOG_SLICE.as_millis() <= 10);
        assert!(BACKLOG_PAUSE_MS > 0 && BACKLOG_PAUSE_MS <= 10);
    }
}
