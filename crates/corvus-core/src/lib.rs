//! Corvus application core.
//!
//! Non-visual application logic, written in Rust and consumed by the Qt Widgets
//! front end through CXX-Qt (KDB). The crate is built as a static library and
//! linked into the `app_core` target; Qt keeps the widgets, Rust owns the rules.
//!
//! * [`domain`] — Qt-free logic, testable with a plain `cargo test`.
//! * [`ffi`] — the CXX-Qt bridges that hand the domain to C++.

pub mod domain;
pub mod ffi;
