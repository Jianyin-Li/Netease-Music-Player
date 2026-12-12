#include "LoginDialog.h"

#include <QDesktopServices>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "core/IMusicService.h"

namespace {

constexpr int kModulePixels = 6;
constexpr int kQuietModules = 4;

QString toQString(const std::string& value)
{
    return QString::fromStdString(value);
}

} // namespace

LoginDialog::LoginDialog(nmp::IMusicService& music, QWidget* parent)
    : QDialog(parent)
    , music_(music)
    , pollTimer_(new QTimer(this))
{
    setWindowTitle(QStringLiteral("登录 Simple NE Music"));
    resize(420, 460);

    auto* tabs = new QTabWidget(this);

    // --- QR -----------------------------------------------------------------
    auto* qrPage = new QWidget(tabs);
    auto* qrLayout = new QVBoxLayout(qrPage);
    qrLabel_ = new QLabel(qrPage);
    qrLabel_->setAlignment(Qt::AlignCenter);
    qrLabel_->setMinimumSize(280, 280);
    qrLabel_->setText(QStringLiteral("正在获取二维码…"));
    qrLayout->addWidget(qrLabel_, 1);

    qrStatus_ = new QLabel(QStringLiteral("用网易云音乐 App 扫码登录"), qrPage);
    qrStatus_->setAlignment(Qt::AlignCenter);
    qrLayout->addWidget(qrStatus_);

    qrRefresh_ = new QPushButton(QStringLiteral("刷新二维码"), qrPage);
    qrLayout->addWidget(qrRefresh_);

    auto* qrHint = new QLabel(
        QStringLiteral("若手机提示「设备环境异常，本次操作已拦截」，这是网易的风控提示。\n"
                       "改用「Cookie」页：网页登录后导入 Cookie，最稳定。"),
        qrPage);
    qrHint->setWordWrap(true);
    qrHint->setAlignment(Qt::AlignCenter);
    qrHint->setStyleSheet(QStringLiteral("color: palette(mid);"));
    qrLayout->addWidget(qrHint);
    tabs->addTab(qrPage, QStringLiteral("二维码"));

    // --- phone --------------------------------------------------------------
    auto* phonePage = new QWidget(tabs);
    auto* phoneLayout = new QVBoxLayout(phonePage);
    auto* form = new QFormLayout;
    phoneEdit_ = new QLineEdit(phonePage);
    phoneEdit_->setPlaceholderText(QStringLiteral("手机号"));
    passwordEdit_ = new QLineEdit(phonePage);
    passwordEdit_->setPlaceholderText(QStringLiteral("密码"));
    passwordEdit_->setEchoMode(QLineEdit::Password);
    form->addRow(QStringLiteral("手机号"), phoneEdit_);
    form->addRow(QStringLiteral("密码"), passwordEdit_);
    phoneLayout->addLayout(form);
    phoneLogin_ = new QPushButton(QStringLiteral("登录"), phonePage);
    phoneLogin_->setDefault(true);
    phoneLayout->addWidget(phoneLogin_);
    phoneLayout->addStretch(1);
    tabs->addTab(phonePage, QStringLiteral("手机号"));

    // --- cookie -------------------------------------------------------------
    auto* cookiePage = new QWidget(tabs);
    auto* cookieLayout = new QVBoxLayout(cookiePage);
    auto* hint = new QLabel(
        QStringLiteral("1. 点下方按钮在浏览器打开 music.163.com 并登录；\n"
                       "2. 开发者工具 → Application/存储 → Cookies → music.163.com，"
                       "复制含 MUSIC_U 的整行 Cookie；\n"
                       "3. 粘贴到下框，点「导入 Cookie」。"),
        cookiePage);
    hint->setWordWrap(true);
    cookieLayout->addWidget(hint);
    cookieEdit_ = new QPlainTextEdit(cookiePage);
    cookieEdit_->setPlaceholderText(QStringLiteral("MUSIC_U=...; __csrf=...;"));
    cookieLayout->addWidget(cookieEdit_, 1);
    auto* cookieRow = new QHBoxLayout;
    auto* openWebButton = new QPushButton(QStringLiteral("打开网页登录"), cookiePage);
    auto* cookieButton = new QPushButton(QStringLiteral("导入 Cookie"), cookiePage);
    cookieRow->addWidget(openWebButton);
    cookieRow->addStretch(1);
    cookieRow->addWidget(cookieButton);
    cookieLayout->addLayout(cookieRow);
    tabs->addTab(cookiePage, QStringLiteral("Cookie"));

    auto* root = new QVBoxLayout(this);
    root->addWidget(tabs);

    connect(qrRefresh_, &QPushButton::clicked, this, &LoginDialog::startQrLogin);
    connect(phoneLogin_, &QPushButton::clicked, this, &LoginDialog::submitPassword);
    connect(passwordEdit_, &QLineEdit::returnPressed, this, &LoginDialog::submitPassword);
    connect(cookieButton, &QPushButton::clicked, this, &LoginDialog::submitCookie);
    connect(openWebButton, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://music.163.com/#/login")));
    });
    connect(pollTimer_, &QTimer::timeout, this, &LoginDialog::pollQrStatus);
    pollTimer_->setInterval(2000);

    startQrLogin();
}

LoginDialog::~LoginDialog()
{
    pollTimer_->stop();
}

void LoginDialog::startQrLogin()
{
    pollTimer_->stop();
    qrKey_.clear();
    qrLabel_->setPixmap(QPixmap());
    qrLabel_->setText(QStringLiteral("正在获取二维码…"));
    setQrStatus(QStringLiteral("用网易云音乐 App 扫码登录"));

    music_.qrLoginCreate([this](const nmp::Result<nmp::QrLoginSession>& result) {
        if (!result.success) {
            setQrStatus(QStringLiteral("获取二维码失败：%1").arg(toQString(result.message)));
            return;
        }
        qrKey_ = result.value.key;
        const auto matrix = nmp::makeQrMatrix(result.value.url);
        if (!matrix.success) {
            setQrStatus(QStringLiteral("二维码生成失败：%1").arg(toQString(matrix.message)));
            return;
        }
        showQr(matrix.value);
        pollTimer_->start();
    });
}

void LoginDialog::showQr(const nmp::QrMatrix& matrix)
{
    const int modules = matrix.size + kQuietModules * 2;
    QImage image(modules * kModulePixels, modules * kModulePixels, QImage::Format_RGB32);
    image.fill(Qt::white);

    QPainter painter(&image);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::black);
    for (int y = 0; y < matrix.size; ++y) {
        for (int x = 0; x < matrix.size; ++x) {
            if (!matrix.dark(x, y)) {
                continue;
            }
            painter.drawRect((x + kQuietModules) * kModulePixels,
                             (y + kQuietModules) * kModulePixels,
                             kModulePixels,
                             kModulePixels);
        }
    }
    painter.end();

    qrLabel_->setPixmap(QPixmap::fromImage(image));
}

void LoginDialog::pollQrStatus()
{
    if (qrKey_.empty()) {
        return;
    }
    const std::string key = qrKey_;
    music_.qrLoginCheck(key, [this](const nmp::Result<nmp::QrLoginStatus>& result) {
        if (!result.success) {
            pollTimer_->stop();
            setQrStatus(QStringLiteral("登录失败：%1").arg(toQString(result.message)));
            return;
        }
        setQrStatus(toQString(result.value.message));
        switch (result.value.state) {
        case nmp::QrLoginState::Confirmed:
            pollTimer_->stop();
            succeed();
            break;
        case nmp::QrLoginState::Expired:
            pollTimer_->stop();
            qrLabel_->setText(QStringLiteral("二维码已过期"));
            break;
        default:
            break;
        }
    });
}

void LoginDialog::submitPassword()
{
    const QString phone = phoneEdit_->text().trimmed();
    const QString password = passwordEdit_->text();
    if (phone.isEmpty() || password.isEmpty()) {
        reportError(QStringLiteral("请输入手机号和密码"));
        return;
    }
    phoneLogin_->setEnabled(false);
    music_.loginCellphone(phone.toStdString(),
                          password.toStdString(),
                          [this](const nmp::Result<nmp::LoginStatus>& result) {
                              phoneLogin_->setEnabled(true);
                              if (!result.success) {
                                  reportError(QStringLiteral("登录失败：%1")
                                                  .arg(toQString(result.message)));
                                  return;
                              }
                              succeed();
                          });
}

void LoginDialog::submitCookie()
{
    const QString cookie = cookieEdit_->toPlainText().trimmed();
    if (cookie.isEmpty()) {
        reportError(QStringLiteral("请先粘贴 Cookie"));
        return;
    }
    music_.loginWithCookie(cookie.toStdString(),
                           [this](const nmp::Result<nmp::LoginStatus>& result) {
                               if (!result.success) {
                                   reportError(QStringLiteral("Cookie 无效：%1")
                                                   .arg(toQString(result.message)));
                                   return;
                               }
                               succeed();
                           });
}

void LoginDialog::reportError(const QString& text)
{
    QMessageBox::warning(this, QStringLiteral("登录"), text);
}

void LoginDialog::setQrStatus(const QString& text)
{
    qrStatus_->setText(text);
}

void LoginDialog::succeed()
{
    pollTimer_->stop();
    emit loggedIn();
    accept();
}
