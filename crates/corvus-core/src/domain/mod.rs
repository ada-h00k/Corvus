//! Qt-independent application logic.
//!
//! Nothing in this module knows about Qt, `QString` or the CXX-Qt bridge: the
//! code works on `&str`/`String` so it can be unit tested with a plain
//! `cargo test`, and the `ffi` layer is the only place that converts to and
//! from Qt value types. That split is what lets each further phase of the
//! migration grow the core without dragging Qt types deeper into it.

pub mod accounts;
pub mod conversations;
pub mod envelope;
pub mod model;
pub mod profile;
pub mod records;
pub mod safety_number;
pub mod signal_cli;
pub mod stream;
pub mod wipe;
