fn main() {
    cxx_qt_build::CxxQtBuilder::new()
        .qt_module("Core")
        .file("src/ffi/accounts.rs")
        .file("src/ffi/safety_number.rs")
        .file("src/ffi/envelope.rs")
        .file("src/ffi/conversations.rs")
        .file("src/ffi/model.rs")
        .file("src/ffi/profile.rs")
        .file("src/ffi/records.rs")
        .file("src/ffi/signal_cli.rs")
        .file("src/ffi/stream.rs")
        .file("src/ffi/wipe.rs")
        .build();
}
