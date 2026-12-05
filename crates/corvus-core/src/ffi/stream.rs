//! CXX-Qt bridge for the stdout stream of the backend
//! ([`crate::domain::stream`]).
//!
//! The generated C++ class is `corvus::core::SignalStream`. `src/SignalCli.cpp`
//! owns one instance per connection and drives it from the event loop:
//! `QProcess::readyReadStandardOutput` pushes the chunk in, and two timers pull
//! the queued lines back out — `drain()` for the answers of the current pass,
//! `processBacklog()` for the queued `receive` messages.
//!
//! The split is deliberate: the core owns the buffer, the queues and the pacing
//! policy, the C++ side owns `QProcess` and the timers. Timers belong to the
//! event loop, and a slice is only meaningful as "return to the event loop now".

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        // Tells cxx that Qt's implicitly shared value types may cross the bridge
        // by value (they are relocatable even though they have a destructor).
        include!("cxx-qt-lib/assertion_utils.h");

        include!("cxx-qt-lib/qbytearray.h");
        #[namespace = ""]
        type QByteArray = cxx_qt_lib::QByteArray;
    }

    unsafe extern "RustQt" {
        /// The backend's stdout buffer and its two queues of complete lines.
        #[qobject]
        type SignalStream = super::SignalStreamRust;

        /// Queues every complete line in `chunk`; the rest stays buffered until
        /// the line is complete.
        #[qinvokable]
        fn push(self: Pin<&mut SignalStream>, chunk: &QByteArray);

        /// The next line to handle now: an answer, a typing event or a download
        /// notice. Empty when there is none.
        #[qinvokable]
        fn take_foreground(self: Pin<&mut SignalStream>) -> QByteArray;

        #[qinvokable]
        fn foreground_empty(self: &SignalStream) -> bool;

        /// Drops the answers of the previous process and the partial line; the
        /// queued `receive` messages stay.
        #[qinvokable]
        fn reset(self: Pin<&mut SignalStream>);

        /// The next queued `receive` line, oldest first. Empty when the backlog
        /// is through.
        #[qinvokable]
        fn take_backlog(self: Pin<&mut SignalStream>) -> QByteArray;

        #[qinvokable]
        fn backlog_empty(self: &SignalStream) -> bool;

        /// Number of messages that arrived but are not handled yet.
        #[qinvokable]
        fn backlog_len(self: &SignalStream) -> i32;

        /// Starts the slice the foreground lines are handled in.
        #[qinvokable]
        fn begin_drain_slice(self: Pin<&mut SignalStream>);

        /// Whether the foreground slice has used up its budget.
        #[qinvokable]
        fn drain_slice_spent(self: &SignalStream) -> bool;

        /// Starts the slice one backlog batch is handled in.
        #[qinvokable]
        fn begin_backlog_slice(self: Pin<&mut SignalStream>);

        /// Whether the backlog slice has used up its budget.
        #[qinvokable]
        fn backlog_slice_spent(self: &SignalStream) -> bool;

        /// How long to pause between two backlog slices.
        #[qinvokable]
        fn backlog_pause_ms(self: &SignalStream) -> i32;
    }
}

use cxx_qt::CxxQtType;

#[derive(Default)]
pub struct SignalStreamRust {
    buffer: crate::domain::stream::StreamBuffer,
    clock: crate::domain::stream::SliceClock,
}

fn to_byte_array(line: Option<Vec<u8>>) -> qobject::QByteArray {
    match line {
        Some(line) => qobject::QByteArray::from(line.as_slice()),
        None => qobject::QByteArray::default(),
    }
}

/// The mutating invokables receive a `Pin<&mut _>` (CXX-Qt pins the object for
/// the duration of the call); the Rust state is plain data, so a pinned
/// reference is used as a mutable one.
fn state(pinned: std::pin::Pin<&mut qobject::SignalStream>) -> &mut SignalStreamRust {
    pinned.rust_mut().get_mut()
}

impl qobject::SignalStream {
    pub fn push(self: std::pin::Pin<&mut Self>, chunk: &qobject::QByteArray) {
        state(self).buffer.push(chunk.as_slice());
    }

    pub fn take_foreground(self: std::pin::Pin<&mut Self>) -> qobject::QByteArray {
        to_byte_array(state(self).buffer.take_foreground())
    }

    pub fn foreground_empty(&self) -> bool {
        self.buffer.foreground_empty()
    }

    pub fn reset(self: std::pin::Pin<&mut Self>) {
        state(self).buffer.reset();
    }

    pub fn take_backlog(self: std::pin::Pin<&mut Self>) -> qobject::QByteArray {
        to_byte_array(state(self).buffer.take_backlog())
    }

    pub fn backlog_empty(&self) -> bool {
        self.buffer.backlog_empty()
    }

    pub fn backlog_len(&self) -> i32 {
        i32::try_from(self.buffer.backlog_len()).unwrap_or(i32::MAX)
    }

    pub fn begin_drain_slice(self: std::pin::Pin<&mut Self>) {
        state(self).clock.begin();
    }

    pub fn drain_slice_spent(&self) -> bool {
        self.clock.spent(crate::domain::stream::DRAIN_SLICE)
    }

    pub fn begin_backlog_slice(self: std::pin::Pin<&mut Self>) {
        state(self).clock.begin();
    }

    pub fn backlog_slice_spent(&self) -> bool {
        self.clock.spent(crate::domain::stream::BACKLOG_SLICE)
    }

    pub fn backlog_pause_ms(&self) -> i32 {
        crate::domain::stream::BACKLOG_PAUSE_MS
    }
}
