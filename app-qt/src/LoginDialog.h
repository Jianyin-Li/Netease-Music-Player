#pragma once

#include <QDialog>

#include <string>

#include "core/QrCode.h"

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTimer;

namespace nmp {
class IMusicService;
}

/// Three login paths, mirroring the official client:
///   * QR (poll every 2 s, cookie persisted by Core on confirm)
///   * phone + password (md5 hashing lives in the API layer)
///   * cookie import (pasted from a browser or another client)
class LoginDialog : public QDialog {
    Q_OBJECT

public:
    explicit LoginDialog(nmp::IMusicService& music, QWidget* parent = nullptr);
    ~LoginDialog() override;

signals:
    void loggedIn();

private slots:
    void startQrLogin();
    void pollQrStatus();
    void submitPassword();
    void submitCookie();

private:
    void showQr(const nmp::QrMatrix& matrix);
    void setQrStatus(const QString& text);
    void reportError(const QString& text);
    void succeed();

    nmp::IMusicService& music_;

    QLabel* qrLabel_ = nullptr;
    QLabel* qrStatus_ = nullptr;
    QPushButton* qrRefresh_ = nullptr;
    QLineEdit* phoneEdit_ = nullptr;
    QLineEdit* passwordEdit_ = nullptr;
    QPushButton* phoneLogin_ = nullptr;
    QPlainTextEdit* cookieEdit_ = nullptr;

    QTimer* pollTimer_ = nullptr;
    std::string qrKey_;
};
