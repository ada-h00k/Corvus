#pragma once

#include <QDialog>

class ProfilePage;

// Accounts → Signal/Matrix → <account> → Profile …: the profile of one account in its own window.
//
// The window only hosts a ProfilePage. MainWindow fills the page and answers its
// signals, so this class stays free of backend code. Like the settings window, the
// buttons act at once; there is nothing to apply, only Close.
class ProfileDialog : public QDialog
{
    Q_OBJECT
public:
    ProfileDialog(const QString &title, ProfilePage *page, QWidget *parent = nullptr);
};
