#pragma once

// Entry point to the Rust application core (`crates/corvus-core`).
//
// CXX-Qt generates these headers from the `#[cxx_qt::bridge]` modules while the
// crate is built; CMake adds cargo's generated include roots to the include path
// (see the "Rust: application core" section in CMakeLists.txt). Only the Qt
// Widgets front end includes this file — the widgets themselves stay C++.

#include "corvus-core/src/ffi/accounts.cxxqt.h"
#include "corvus-core/src/ffi/conversations.cxxqt.h"
#include "corvus-core/src/ffi/envelope.cxxqt.h"
#include "corvus-core/src/ffi/model.cxxqt.h"
#include "corvus-core/src/ffi/profile.cxxqt.h"
#include "corvus-core/src/ffi/records.cxxqt.h"
#include "corvus-core/src/ffi/safety_number.cxxqt.h"
#include "corvus-core/src/ffi/signal_cli.cxxqt.h"
#include "corvus-core/src/ffi/stream.cxxqt.h"
#include "corvus-core/src/ffi/wipe.cxxqt.h"
