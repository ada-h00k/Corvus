//! The CXX-Qt interoperability layer.
//!
//! Each module here is a `#[cxx_qt::bridge]`: Rust owns the implementation and
//! KDB's CXX-Qt generates the C++ header and the QObject glue that the Qt
//! Widgets front end includes. Qt value types (`QString`, `QByteArray`) are the
//! only Qt vocabulary that crosses the boundary; the conversions live next to
//! the bridge so the `domain` modules stay Qt-free.

pub mod accounts;
pub mod conversations;
pub mod envelope;
pub mod model;
pub mod safety_number;
pub mod records;
pub mod profile;
pub mod signal_cli;
pub mod stream;
pub mod wipe;
