//! CXX-Qt bridge for the account rules in [`crate::domain::accounts`].

#[cxx_qt::bridge(namespace = "corvus::core")]
pub mod qobject {
    unsafe extern "C++" {
        include!("cxx-qt-lib/assertion_utils.h");

        include!("cxx-qt-lib/qstring.h");
        #[namespace = ""]
        type QString = cxx_qt_lib::QString;

        include!("cxx-qt-lib/qbytearray.h");
        #[namespace = ""]
        type QByteArray = cxx_qt_lib::QByteArray;
    }

    unsafe extern "RustQt" {
        #[qobject]
        type AccountsCore = super::AccountsCoreRust;

        #[qinvokable]
        fn account_key(self: &AccountsCore, backend: &QString, account_id: &QString) -> QString;
        #[qinvokable]
        fn backend_of_account(self: &AccountsCore, account_key: &QString) -> QString;
        #[qinvokable]
        fn is_account_key(self: &AccountsCore, account_key: &QString) -> bool;

        #[qinvokable]
        fn chat_key(self: &AccountsCore, account_key: &QString, local_key: &QString) -> QString;
        #[qinvokable]
        fn is_chat_key(self: &AccountsCore, key: &QString) -> bool;
        #[qinvokable]
        fn chat_account_key(self: &AccountsCore, key: &QString) -> QString;
        #[qinvokable]
        fn chat_local_key(self: &AccountsCore, key: &QString) -> QString;
        #[qinvokable]
        fn is_group_key(self: &AccountsCore, key: &QString) -> bool;

        #[qinvokable]
        fn history_file_name(self: &AccountsCore, account_key: &QString) -> QString;
        #[qinvokable]
        fn legacy_backend(self: &AccountsCore, local_key: &QString) -> QString;
        #[qinvokable]
        fn conversation_backend(self: &AccountsCore, key: &QString) -> QString;

        #[qinvokable]
        fn qualify_record(self: &AccountsCore, record_json: &QByteArray, account_key: &QString) -> QByteArray;
        #[qinvokable]
        fn localize_record(self: &AccountsCore, record_json: &QByteArray, account_key: &QString) -> QByteArray;

        #[qinvokable]
        fn legacy_routes(
            self: &AccountsCore,
            registry: &QByteArray,
            remembered: &QByteArray,
            chats: &QByteArray,
        ) -> QByteArray;
        #[qinvokable]
        fn registry_add(
            self: &AccountsCore,
            registry_json: &QByteArray,
            backend: &QString,
            account_id: &QString,
            enabled: bool,
        ) -> QByteArray;
        #[qinvokable]
        fn registry_remove(self: &AccountsCore, registry_json: &QByteArray, account_key: &QString) -> QByteArray;
        #[qinvokable]
        fn registry_set_enabled(
            self: &AccountsCore,
            registry_json: &QByteArray,
            account_key: &QString,
            enabled: bool,
        ) -> QByteArray;
        #[qinvokable]
        fn registry_key(
            self: &AccountsCore,
            registry_json: &QByteArray,
            backend: &QString,
            account_id: &QString,
        ) -> QString;
    }
}

#[derive(Default)]
pub struct AccountsCoreRust;

fn text(value: &qobject::QString) -> String {
    String::from(value)
}

fn parse(json: &qobject::QByteArray) -> serde_json::Value {
    let bytes: &[u8] = json.as_slice();
    serde_json::from_slice(bytes).unwrap_or_else(|_| serde_json::json!([]))
}

fn encode(value: &serde_json::Value) -> qobject::QByteArray {
    match serde_json::to_vec(value) {
        Ok(bytes) => qobject::QByteArray::from(bytes.as_slice()),
        Err(_) => qobject::QByteArray::from(b"[]".as_slice()),
    }
}

impl qobject::AccountsCore {
    pub fn account_key(&self, backend: &qobject::QString, account_id: &qobject::QString) -> qobject::QString {
        qobject::QString::from(crate::domain::accounts::account_key(&text(backend), &text(account_id)).as_str())
    }

    pub fn backend_of_account(&self, account_key: &qobject::QString) -> qobject::QString {
        qobject::QString::from(crate::domain::accounts::backend_of_account(&text(account_key)))
    }

    pub fn is_account_key(&self, account_key: &qobject::QString) -> bool {
        crate::domain::accounts::is_account_key(&text(account_key))
    }

    pub fn chat_key(&self, account_key: &qobject::QString, local_key: &qobject::QString) -> qobject::QString {
        qobject::QString::from(crate::domain::accounts::chat_key(&text(account_key), &text(local_key)).as_str())
    }

    pub fn is_chat_key(&self, key: &qobject::QString) -> bool {
        crate::domain::accounts::is_chat_key(&text(key))
    }

    pub fn chat_account_key(&self, key: &qobject::QString) -> qobject::QString {
        qobject::QString::from(crate::domain::accounts::chat_account_key(&text(key)).as_str())
    }

    pub fn chat_local_key(&self, key: &qobject::QString) -> qobject::QString {
        qobject::QString::from(crate::domain::accounts::chat_local_key(&text(key)).as_str())
    }

    pub fn is_group_key(&self, key: &qobject::QString) -> bool {
        crate::domain::accounts::is_group_key(&text(key))
    }

    pub fn history_file_name(&self, account_key: &qobject::QString) -> qobject::QString {
        qobject::QString::from(crate::domain::accounts::history_file_name(&text(account_key)).as_str())
    }

    pub fn legacy_backend(&self, local_key: &qobject::QString) -> qobject::QString {
        qobject::QString::from(crate::domain::accounts::legacy_backend(&text(local_key)))
    }

    pub fn conversation_backend(&self, key: &qobject::QString) -> qobject::QString {
        qobject::QString::from(crate::domain::accounts::conversation_backend(&text(key)))
    }

    pub fn qualify_record(&self, record_json: &qobject::QByteArray, account_key: &qobject::QString) -> qobject::QByteArray {
        let value = parse(record_json);
        let qualified = if value.is_object() {
            crate::domain::accounts::qualify_record(&value, &text(account_key))
        } else {
            value
        };
        encode(&qualified)
    }

    pub fn localize_record(&self, record_json: &qobject::QByteArray, account_key: &qobject::QString) -> qobject::QByteArray {
        let value = parse(record_json);
        let localized = if value.is_object() {
            crate::domain::accounts::localize_record(&value, &text(account_key))
        } else {
            value
        };
        encode(&localized)
    }

    pub fn legacy_routes(
        &self,
        registry: &qobject::QByteArray,
        remembered: &qobject::QByteArray,
        chats: &qobject::QByteArray,
    ) -> qobject::QByteArray {
        encode(&crate::domain::accounts::legacy_routes(
            &parse(registry),
            &parse(remembered),
            &parse(chats),
        ))
    }

    pub fn registry_add(
        &self,
        registry_json: &qobject::QByteArray,
        backend: &qobject::QString,
        account_id: &qobject::QString,
        enabled: bool,
    ) -> qobject::QByteArray {
        let registry = parse(registry_json);
        encode(&crate::domain::accounts::registry_add(
            &registry,
            &text(backend),
            &text(account_id),
            enabled,
        ))
    }

    pub fn registry_remove(&self, registry_json: &qobject::QByteArray, account_key: &qobject::QString) -> qobject::QByteArray {
        let registry = parse(registry_json);
        encode(&crate::domain::accounts::registry_remove(&registry, &text(account_key)))
    }

    pub fn registry_set_enabled(
        &self,
        registry_json: &qobject::QByteArray,
        account_key: &qobject::QString,
        enabled: bool,
    ) -> qobject::QByteArray {
        let registry = parse(registry_json);
        encode(&crate::domain::accounts::registry_set_enabled(
            &registry,
            &text(account_key),
            enabled,
        ))
    }

    pub fn registry_key(
        &self,
        registry_json: &qobject::QByteArray,
        backend: &qobject::QString,
        account_id: &qobject::QString,
    ) -> qobject::QString {
        let registry = parse(registry_json);
        qobject::QString::from(
            crate::domain::accounts::registry_key(&registry, &text(backend), &text(account_id)).as_str(),
        )
    }
}
