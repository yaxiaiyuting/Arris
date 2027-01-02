#include "ui/UpdateDialog.hpp"

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace arris {

UpdateDialog::UpdateDialog(DesktopUpdater* updater,
                           const DesktopUpdateInfo& info,
                           ThemeManager* theme,
                           std::optional<PlatformOverride> platformOverride,
                           QWidget* parent)
    : QDialog(parent),
      m_updater(updater),
      m_info(info),
      m_theme(theme) {
    if (platformOverride.has_value()) {
        m_isWindows = platformOverride->isWindows;
        m_isLegacyWin7 = platformOverride->isLegacyWin7;
        m_winMode = platformOverride->winMode;
        m_linuxDistro = platformOverride->linuxDistro;
    } else {
#ifdef Q_OS_WIN
        m_isWindows = true;
#ifdef ARRIS_LEGACY_WIN7
        m_isLegacyWin7 = true;
#endif
        m_winMode = DesktopUpdater::detectWindowsInstallMode(QCoreApplication::applicationDirPath());
#else
        m_isWindows = false;
        m_linuxDistro = DesktopUpdater::detectCurrentLinuxDistro();
#endif
    }

    const QString platform = DesktopUpdater::preferredAssetPlatform(
        m_isWindows, m_isLegacyWin7, m_winMode, m_linuxDistro);
    m_targetAsset = m_info.findAsset(platform);

    setWindowTitle(QStringLiteral("发现新版本 · Arris"));
    setModal(true);
    setMinimumSize(520, 440);
    resize(560, 500);

    buildUi();
    updateThemeStyles();

    if (m_theme) {
        connect(m_theme, &ThemeManager::themeChanged, this, &UpdateDialog::updateThemeStyles);
    }
    if (m_updater) {
        connect(m_updater, &DesktopUpdater::downloadProgress, this, &UpdateDialog::onDownloadProgress);
        connect(m_updater, &DesktopUpdater::downloadFinished, this, &UpdateDialog::onDownloadFinished);
        connect(m_updater, &DesktopUpdater::downloadFailed, this, &UpdateDialog::onDownloadFailed);
        connect(this, &QDialog::finished, this, [this] {
            // Includes Escape and the window close button.
            if (m_downloading) {
                m_downloading = false;
                m_updater->cancelDownload();
            }
        });
    }
}

QString UpdateDialog::formatSize(int64_t bytes) {
    if (bytes <= 0) return {};
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    return QStringLiteral("%1 MB").arg(mb, 0, 'f', mb >= 10.0 ? 0 : 1);
}

void UpdateDialog::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 20, 22, 18);
    root->setSpacing(14);

    // Header summary card
    m_headerCard = new ArrisSurface(m_theme, AppShapes::Large, false, this);
    auto* headerLay = new QHBoxLayout(m_headerCard);
    headerLay->setContentsMargins(18, 16, 18, 16);
    headerLay->setSpacing(12);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(4);
    m_titleLabel = new QLabel(QStringLiteral("发现新版本 v%1").arg(m_info.version), m_headerCard);
    m_titleLabel->setTextFormat(Qt::PlainText);
    m_titleLabel->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700; background: transparent;"));
    const QString curVer = m_updater ? m_updater->currentVersion() : QCoreApplication::applicationVersion();
    QString meta = QStringLiteral("当前版本 v%1").arg(curVer);
    if (!m_info.publishedAt.isEmpty()) {
        meta += QStringLiteral(" · %1").arg(m_info.publishedAt.left(10));
    }
    if (m_targetAsset && m_targetAsset->size > 0) {
        meta += QStringLiteral(" · %1").arg(formatSize(m_targetAsset->size));
    }
    m_metaLabel = new QLabel(meta, m_headerCard);
    m_metaLabel->setTextFormat(Qt::PlainText);
    m_metaLabel->setStyleSheet(QStringLiteral("font-size: 12px; background: transparent;"));
    titleCol->addWidget(m_titleLabel);
    titleCol->addWidget(m_metaLabel);

    const QString badgeText = m_isWindows
        ? (m_isLegacyWin7 ? QStringLiteral("Win7 Legacy") : QStringLiteral("Windows")) +
              (m_winMode == WindowsInstallMode::Installer ? QStringLiteral(" 安装版") : QStringLiteral(" 便携版"))
        : DesktopUpdater::linuxDistroLabel(m_linuxDistro);
    m_badgeLabel = new QLabel(badgeText, m_headerCard);
    m_badgeLabel->setAlignment(Qt::AlignCenter);

    headerLay->addLayout(titleCol, 1);
    headerLay->addWidget(m_badgeLabel, 0, Qt::AlignTop);
    root->addWidget(m_headerCard);

    // Release notes
    m_notesHeader = new QLabel(QStringLiteral("更新内容"), this);
    m_notesHeader->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; background: transparent;"));
    root->addWidget(m_notesHeader);

    m_notesView = new QPlainTextEdit(this);
    m_notesView->setReadOnly(true);
    m_notesView->setPlainText(m_info.body.trimmed().isEmpty()
                                  ? QStringLiteral("修复问题并提升稳定性，详见官网或 Release 页面。")
                                  : m_info.body.trimmed());
    m_notesView->setMinimumHeight(140);
    root->addWidget(m_notesView, 1);

    // Platform-specific action area
    if (m_isWindows) {
        m_winSection = new QWidget(this);
        auto* winLay = new QVBoxLayout(m_winSection);
        winLay->setContentsMargins(0, 0, 0, 0);
        winLay->setSpacing(6);

        m_progressBar = new QProgressBar(m_winSection);
        m_progressBar->setRange(0, 100);
        m_progressBar->setValue(0);
        m_progressBar->setTextVisible(false);
        m_progressBar->setFixedHeight(6);
        m_progressBar->hide();

        const QString defaultHint = m_targetAsset
            ? (m_winMode == WindowsInstallMode::Installer
                   ? QStringLiteral("将自动校验 SHA-256，校验通过后退出当前窗口并启动安装程序。")
                   : QStringLiteral("校验完成后将打开 ZIP 所在目录。请先退出 Arris，再解压覆盖。"))
            : QStringLiteral("当前发布没有可校验的对应版本，请前往官网下载页查看。");
        m_statusLabel = new QLabel(defaultHint, m_winSection);
        m_statusLabel->setTextFormat(Qt::PlainText);
        m_statusLabel->setWordWrap(true);
        m_statusLabel->setStyleSheet(QStringLiteral("font-size: 12px; background: transparent;"));

        winLay->addWidget(m_progressBar);
        winLay->addWidget(m_statusLabel);
        root->addWidget(m_winSection);
    } else {
        m_linuxSection = new QWidget(this);
        auto* linuxLay = new QVBoxLayout(m_linuxSection);
        linuxLay->setContentsMargins(0, 0, 0, 0);
        linuxLay->setSpacing(6);

        const QString debName = m_info.findAsset(QStringLiteral("linux-deb")).value_or(DesktopUpdateAsset{}).name;
        const QString rpmName = m_info.findAsset(QStringLiteral("linux-rpm")).value_or(DesktopUpdateAsset{}).name;
        const QString cmd = DesktopUpdater::linuxUpdateCommand(m_linuxDistro, debName, rpmName);

        const QString hintText = (m_linuxDistro == LinuxDistroFamily::Arch)
            ? QStringLiteral("Linux 版由包管理器维护，复制以下命令到终端即可升级：")
            : (m_linuxDistro == LinuxDistroFamily::Debian || m_linuxDistro == LinuxDistroFamily::Fedora)
                  ? QStringLiteral("请先从官网下载新包，然后在终端执行以下命令升级：")
                  : QStringLiteral("请前往官网下载页查看对应发行版的更新说明：");
        m_linuxHintLabel = new QLabel(hintText, m_linuxSection);
        m_linuxHintLabel->setWordWrap(true);
        m_linuxHintLabel->setStyleSheet(QStringLiteral("font-size: 12px; background: transparent;"));

        m_cmdEdit = new QLineEdit(cmd, m_linuxSection);
        m_cmdEdit->setReadOnly(true);
        m_cmdEdit->setCursorPosition(0);

        m_statusLabel = new QLabel(m_linuxSection);
        m_statusLabel->setStyleSheet(QStringLiteral("font-size: 12px; background: transparent;"));
        m_statusLabel->hide();

        linuxLay->addWidget(m_linuxHintLabel);
        linuxLay->addWidget(m_cmdEdit);
        linuxLay->addWidget(m_statusLabel);
        root->addWidget(m_linuxSection);
    }

    // Bottom buttons
    auto* btnRow = new QHBoxLayout();
    btnRow->setContentsMargins(0, 4, 0, 0);
    btnRow->setSpacing(8);

    m_dismissBtn = new ArrisButton(QStringLiteral("忽略此版本"), m_theme, ArrisButton::Style::Ghost, this);
    m_laterBtn = new ArrisButton(m_isWindows ? QStringLiteral("稍后") : QStringLiteral("知道了"),
                                 m_theme, ArrisButton::Style::Ghost, this);
    m_secondaryBtn = new ArrisButton(m_isWindows ? QStringLiteral("官网下载") : QStringLiteral("打开官网下载页"),
                                     m_theme, ArrisButton::Style::Secondary, this);

    QString primaryLabel;
    if (m_isWindows) {
        if (!m_targetAsset) {
            primaryLabel = QStringLiteral("打开官网下载页");
        } else if (m_winMode == WindowsInstallMode::Installer) {
            primaryLabel = QStringLiteral("一键下载并更新");
        } else {
            primaryLabel = QStringLiteral("下载便携版 ZIP");
        }
    } else if (m_linuxDistro == LinuxDistroFamily::Other) {
        primaryLabel = QStringLiteral("打开官网下载页");
    } else {
        primaryLabel = QStringLiteral("复制更新命令");
    }
    m_primaryBtn = new ArrisButton(primaryLabel, m_theme, ArrisButton::Style::Primary, this);
    m_primaryBtn->setObjectName(QStringLiteral("updateDialogPrimaryBtn"));

    if (!m_isWindows && m_linuxDistro == LinuxDistroFamily::Other) {
        m_secondaryBtn->hide();
    } else if (m_isWindows && !m_targetAsset) {
        m_secondaryBtn->hide();
    }

    connect(m_dismissBtn, &QPushButton::clicked, this, [this] {
        emit dismissRequested(m_info.version);
        reject();
    });
    connect(m_laterBtn, &QPushButton::clicked, this, [this] {
        reject();
    });
    connect(m_secondaryBtn, &QPushButton::clicked, this, [this] {
        const QUrl url(m_info.pageUrl.isEmpty() ? QStringLiteral("https://arris.de5.net/#download") : m_info.pageUrl);
        if (DesktopUpdater::isTrustedHttpsUrl(url)) {
            QDesktopServices::openUrl(url);
        }
    });
    connect(m_primaryBtn, &QPushButton::clicked, this, &UpdateDialog::onPrimaryClicked);

    btnRow->addWidget(m_dismissBtn);
    btnRow->addWidget(m_laterBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(m_secondaryBtn);
    btnRow->addWidget(m_primaryBtn);
    root->addLayout(btnRow);
}

void UpdateDialog::updateThemeStyles() {
    const auto p = m_theme ? m_theme->palette() : ArrisPalette{};
    setStyleSheet(QStringLiteral("QDialog { background: %1; color: %2; }")
                      .arg(p.background.name(), p.onBackground.name()));

    if (m_titleLabel) {
        m_titleLabel->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 700; color: %1; background: transparent;")
                                        .arg(p.onSurface.name()));
    }
    if (m_metaLabel) {
        m_metaLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                                       .arg(p.onSurfaceVariant.name()));
    }
    if (m_badgeLabel) {
        m_badgeLabel->setStyleSheet(QStringLiteral(
            "font-size: 11px; font-weight: 600; color: %1; background: %2; "
            "padding: 4px 10px; border-radius: 10px;")
            .arg(p.primary.name(), ThemeManager::withAlpha(p.primary, p.isDark ? 0.18 : 0.12).name(QColor::HexArgb)));
    }
    if (m_notesHeader) {
        m_notesHeader->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 600; color: %1; background: transparent;")
                                         .arg(p.onSurface.name()));
    }
    if (m_notesView) {
        m_notesView->setStyleSheet(QStringLiteral(
            "QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; "
            "border-radius: 10px; padding: 10px; font-size: 12.5px; }")
            .arg(p.surfaceContainerLow.name(), p.onSurface.name(), p.outlineVariant.name()));
    }
    if (m_linuxHintLabel) {
        m_linuxHintLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                                            .arg(p.onSurfaceVariant.name()));
    }
    if (m_cmdEdit) {
        m_cmdEdit->setStyleSheet(QStringLiteral(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; "
            "padding: 8px 10px; font-family: monospace; font-size: 12px; }")
            .arg(p.surfaceContainerLow.name(), p.onSurface.name(), p.outlineVariant.name()));
    }
    if (m_statusLabel) {
        m_statusLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: %1; background: transparent;")
                                         .arg(p.onSurfaceVariant.name()));
    }
    if (m_progressBar) {
        m_progressBar->setStyleSheet(QStringLiteral(
            "QProgressBar { background: %1; border-radius: 3px; border: none; }"
            "QProgressBar::chunk { background: %2; border-radius: 3px; }")
            .arg(p.surfaceContainerHighest.name(), (p.isDark ? p.primary : p.accentInk).name()));
    }
}

void UpdateDialog::onPrimaryClicked() {
    if (!m_isWindows) {
        if (m_linuxDistro == LinuxDistroFamily::Other) {
            const QUrl url(m_info.pageUrl.isEmpty() ? QStringLiteral("https://arris.de5.net/#linux-install") : m_info.pageUrl);
            if (DesktopUpdater::isTrustedHttpsUrl(url)) QDesktopServices::openUrl(url);
            return;
        }
        if (m_cmdEdit) {
            if (auto* cb = QApplication::clipboard()) {
                cb->setText(m_cmdEdit->text());
            }
            if (m_statusLabel) {
                m_statusLabel->setText(QStringLiteral("已复制到剪贴板，在终端粘贴执行即可。"));
                m_statusLabel->show();
            }
        }
        return;
    }

    if (!m_targetAsset || !m_updater) {
        const QUrl url(m_info.pageUrl.isEmpty() ? QStringLiteral("https://arris.de5.net/#download") : m_info.pageUrl);
        if (DesktopUpdater::isTrustedHttpsUrl(url)) QDesktopServices::openUrl(url);
        return;
    }

    if (!m_downloadedFilePath.isEmpty()) {
        const QString dir = QFileInfo(m_downloadedFilePath).absolutePath();
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        return;
    }

    if (m_downloading) {
        m_updater->cancelDownload();
        m_downloading = false;
        if (m_progressBar) m_progressBar->hide();
        if (m_statusLabel) m_statusLabel->setText(QStringLiteral("已取消下载。"));
        m_primaryBtn->setText(m_winMode == WindowsInstallMode::Installer
                                  ? QStringLiteral("一键下载并更新")
                                  : QStringLiteral("下载便携版 ZIP"));
        return;
    }

    m_downloading = true;
    m_downloadedFilePath.clear();
    if (m_progressBar) {
        m_progressBar->setValue(0);
        m_progressBar->show();
    }
    if (m_statusLabel) {
        m_statusLabel->setText(QStringLiteral("正在连接下载节点…"));
    }
    m_primaryBtn->setText(QStringLiteral("取消下载"));
    m_updater->startDownload(m_info, *m_targetAsset);
}

void UpdateDialog::onDownloadProgress(qint64 received, qint64 total, const QString& host) {
    if (!m_isWindows || !m_downloading) return;
    const int pct = (total > 0) ? std::clamp(static_cast<int>(100.0 * received / total), 0, 100) : 0;
    if (m_progressBar) {
        m_progressBar->setRange(0, total > 0 ? 100 : 0);
        if (total > 0) m_progressBar->setValue(pct);
        m_progressBar->show();
    }
    if (m_statusLabel) {
        const QString recStr = formatSize(received);
        const QString totStr = total > 0 ? formatSize(total) : QStringLiteral("?");
        m_statusLabel->setText(
            total > 0
                ? QStringLiteral("正在从 %1 下载：%2 / %3 (%4%)").arg(host, recStr, totStr).arg(pct)
                : QStringLiteral("正在从 %1 下载：%2").arg(host, recStr));
    }
}

void UpdateDialog::onDownloadFinished(const QString& filePath, const DesktopUpdateAsset& asset) {
    if (!m_isWindows || !m_downloading || !m_targetAsset || asset.name != m_targetAsset->name) return;
    m_downloading = false;
    m_downloadedFilePath = filePath;
    if (m_progressBar) {
        m_progressBar->setRange(0, 100);
        m_progressBar->setValue(100);
    }

    if (m_winMode == WindowsInstallMode::Installer) {
        QString err;
        const bool launched = DesktopUpdater::launchWindowsInstaller(filePath, *m_targetAsset, &err);
        if (launched) {
            if (m_statusLabel) {
                m_statusLabel->setText(QStringLiteral("校验通过，正在退出并启动安装程序…"));
            }
            accept();
            emit quitForUpdateRequested();
            return;
        }
        if (m_statusLabel) {
            m_statusLabel->setText(err.isEmpty() ? QStringLiteral("校验通过，请打开目录手动运行安装程序。") : err);
        }
        m_primaryBtn->setText(QStringLiteral("打开安装包目录"));
    } else {
        const QString dir = QFileInfo(filePath).absolutePath();
        m_primaryBtn->setText(QStringLiteral("打开下载目录"));
        const bool opened = QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        m_statusLabel->setText(opened
            ? QStringLiteral("ZIP 已通过校验，请先退出 Arris，再解压覆盖当前目录。")
            : QStringLiteral("ZIP 已通过校验。请手动打开目录 %1").arg(QDir::toNativeSeparators(dir)));
    }
}

void UpdateDialog::onDownloadFailed(const QString& errorMessage) {
    if (!m_isWindows || !m_downloading) return;
    m_downloading = false;
    if (m_progressBar) m_progressBar->hide();
    if (m_statusLabel) {
        m_statusLabel->setText(QStringLiteral("下载失败：%1。也可点击「官网下载」更换线路。").arg(errorMessage));
    }
    m_primaryBtn->setText(m_winMode == WindowsInstallMode::Installer
                              ? QStringLiteral("重试下载并更新")
                              : QStringLiteral("重试下载 ZIP"));
}

} // namespace arris
