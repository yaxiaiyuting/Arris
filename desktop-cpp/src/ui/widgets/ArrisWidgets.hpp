#pragma once

#include "core/Models.hpp"
#include "ui/ThemeManager.hpp"
#include "ui/widgets/ArrisIcons.hpp"

#include <QColor>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QStringList>
#include <QSvgRenderer>
#include <QWidget>

#include <functional>
#include <vector>

class QVariantAnimation;

namespace arris {

// ---------------------------------------------------------------------------
// ArrisWindowBackdrop — root window background with subtle windowLight()
// ---------------------------------------------------------------------------
class ArrisWindowBackdrop : public QWidget {
    Q_OBJECT
public:
    explicit ArrisWindowBackdrop(ThemeManager* theme, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
};

// ---------------------------------------------------------------------------
// ArrisSurface — arrisSurface() tone gradient + 0.7px hairline border
// ---------------------------------------------------------------------------
class ArrisSurface : public QWidget {
    Q_OBJECT
public:
    explicit ArrisSurface(ThemeManager* theme,
                          int radius = AppShapes::Large,
                          bool emphasized = false,
                          QWidget* parent = nullptr);

    void setRadius(int radius);
    void setEmphasized(bool emphasized);
    void setClickable(bool clickable);

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    int m_radius = AppShapes::Large;
    bool m_emphasized = false;
    bool m_clickable = false;
    bool m_hovered = false;
    bool m_pressed = false;
};

// ---------------------------------------------------------------------------
// CoverLightCard — hero card (Daily Mix, Account hero, Stats hero)
// ---------------------------------------------------------------------------
class CoverLightCard : public QWidget {
    Q_OBJECT
public:
    explicit CoverLightCard(ThemeManager* theme,
                            int radius = AppShapes::ExtraLarge,
                            QWidget* parent = nullptr);

    void setClickable(bool clickable);
    void setGroovesVisible(bool visible);

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    int m_radius = AppShapes::ExtraLarge;
    bool m_clickable = false;
    bool m_hovered = false;
    bool m_pressed = false;
    bool m_grooves = true;
};

// ---------------------------------------------------------------------------
// ArrisMasthead — page title on left + 5-bar wave mark + "Arris" on right
// ---------------------------------------------------------------------------
class ArrisMasthead : public QWidget {
    Q_OBJECT
public:
    explicit ArrisMasthead(const QString& title,
                           ThemeManager* theme,
                           bool showBrandMark = true,
                           QWidget* parent = nullptr);
    void setTitle(const QString& title);
    void setSubtitle(const QString& subtitle);

private:
    ThemeManager* m_theme = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;
};

// ---------------------------------------------------------------------------
// ArrisWaveMark — 5 rounded vertical sound-wave bars from ArrisMasthead
// ---------------------------------------------------------------------------
class ArrisWaveMark : public QWidget {
    Q_OBJECT
public:
    explicit ArrisWaveMark(ThemeManager* theme, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {22, 20}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
};

// ---------------------------------------------------------------------------
// TuxSvgWidget — crisp SVG renderer for tux-launcher / tux-monochrome
// ---------------------------------------------------------------------------
class TuxSvgWidget : public QWidget {
    Q_OBJECT
public:
    explicit TuxSvgWidget(const QString& resourcePath = QStringLiteral(":/icons/tux-launcher.svg"),
                          int sizePx = 48,
                          QWidget* parent = nullptr);
    void setResource(const QString& path);
    void setSizePx(int sizePx);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QSvgRenderer m_renderer;
    int m_sizePx = 48;
};

// ---------------------------------------------------------------------------
// RoundedCoverWidget — AppShapes size-to-shape rule + VinylPlaceholder
// ---------------------------------------------------------------------------
class RoundedCoverWidget : public QWidget {
    Q_OBJECT
public:
    explicit RoundedCoverWidget(ThemeManager* theme,
                                int edgePx = 64,
                                bool circular = false,
                                QWidget* parent = nullptr);

    void setEdgePx(int edgePx);
    void setCircular(bool circular);
    void setFallbackTitle(const QString& title);
    void setPixmap(const QPixmap& pixmap);
    void setProtrudingVinyl(bool protruding);
    void clearImage();

    int edgePx() const noexcept { return m_edgePx; }
    bool hasImage() const noexcept { return !m_pixmap.isNull(); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    int m_edgePx = 64;
    bool m_circular = false;
    bool m_protrudingVinyl = false;
    QString m_fallbackTitle;
    QPixmap m_pixmap;
};

// ---------------------------------------------------------------------------
// ArrisButton — pill primary/secondary/ghost button with press feedback
// ---------------------------------------------------------------------------
class ArrisButton : public QPushButton {
    Q_OBJECT
public:
    enum class Style : uint8_t { Primary, Secondary, Ghost, HeroCream };

    explicit ArrisButton(const QString& text,
                         ThemeManager* theme,
                         Style style = Style::Primary,
                         QWidget* parent = nullptr);

    void setButtonStyle(Style style);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    Style m_style = Style::Primary;
    bool m_hovered = false;
};

// ---------------------------------------------------------------------------
// ArrisIconButton — circular/rounded 36..48px icon button
// ---------------------------------------------------------------------------
class ArrisIconButton : public QPushButton {
    Q_OBJECT
public:
    explicit ArrisIconButton(const QString& glyph,
                             ThemeManager* theme,
                             int sizePx = 40,
                             bool filled = false,
                             QWidget* parent = nullptr);
    explicit ArrisIconButton(ArrisIcon icon,
                             ThemeManager* theme,
                             int sizePx = 40,
                             bool filled = false,
                             QWidget* parent = nullptr);
    void setFilled(bool filled);
    void setActive(bool active);
    void setGlyph(const QString& glyph);
    void setIconGlyph(ArrisIcon icon);
    void setStrokeWidth(double w);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    QString m_glyph;
    ArrisIcon m_icon = ArrisIcon::None;
    double m_strokeWidth = 1.75;
    int m_sizePx = 40;
    bool m_filled = false;
    bool m_active = false;
    bool m_hovered = false;
};

// ---------------------------------------------------------------------------
// ArrisChip — capsule filter chip with optional checkmark
// ---------------------------------------------------------------------------
class ArrisChip : public QPushButton {
    Q_OBJECT
public:
    explicit ArrisChip(const QString& text,
                       ThemeManager* theme,
                       bool selected = false,
                       QWidget* parent = nullptr);
    void setSelected(bool selected);
    bool isSelected() const noexcept { return m_selected; }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    bool m_selected = false;
    bool m_hovered = false;
};

// ---------------------------------------------------------------------------
// ArrisSegmentedTabs — shared segmented tab switcher (underline + pill ink)
// ---------------------------------------------------------------------------
class ArrisSegmentedTabs : public QWidget {
    Q_OBJECT
public:
    explicit ArrisSegmentedTabs(const QStringList& labels,
                                ThemeManager* theme,
                                int initialIndex = 0,
                                QWidget* parent = nullptr);

    void setLabels(const QStringList& labels);
    void setCurrentIndex(int index, bool emitSignal = false);
    int currentIndex() const noexcept { return m_currentIndex; }
    void setTabEnabled(int index, bool enabled);

signals:
    void currentChanged(int index);

private:
    void rebuild();
    void updateVisuals();

    ThemeManager* m_theme = nullptr;
    QStringList m_labels;
    int m_currentIndex = 0;
    QHBoxLayout* m_layout = nullptr;
    std::vector<QPushButton*> m_buttons;
};

// ---------------------------------------------------------------------------
// ArrisSearchField — 16px rounded search input with clear button & spinner
// ---------------------------------------------------------------------------
class ArrisSearchField : public QWidget {
    Q_OBJECT
public:
    explicit ArrisSearchField(ThemeManager* theme,
                              const QString& placeholder = QStringLiteral("搜索歌曲、歌手、专辑或歌词…"),
                              QWidget* parent = nullptr);

    QString text() const;
    void setText(const QString& text);
    void setLoading(bool loading);
    void setPlaceholderText(const QString& text);
    QLineEdit* lineEdit() const noexcept { return m_edit; }

signals:
    void textChanged(const QString& text);
    void submitted(const QString& text);
    void cleared();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateStyle();

    ThemeManager* m_theme = nullptr;
    QLineEdit* m_edit = nullptr;
    ArrisIconButton* m_clearBtn = nullptr;
    QLabel* m_statusLabel = nullptr;
    ArrisVectorIcon* m_searchIcon = nullptr;
    bool m_focused = false;
};

// ---------------------------------------------------------------------------
// ArrisToggleSwitch — 46x26 pill switch matching Android SettingSwitchRow
// ---------------------------------------------------------------------------
class ArrisToggleSwitch : public QAbstractButton {
    Q_OBJECT
public:
    explicit ArrisToggleSwitch(ThemeManager* theme, bool checked = false, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {46, 26}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    double m_thumbPos = 0.0;
    QPointer<QVariantAnimation> m_anim;
};

// ---------------------------------------------------------------------------
// SlimProgressBar — 2px idle / 4px hover-drag track + thumb halo + time tip
// ---------------------------------------------------------------------------
class SlimProgressBar : public QWidget {
    Q_OBJECT
public:
    explicit SlimProgressBar(ThemeManager* theme, QWidget* parent = nullptr);

    void setPositionMs(int64_t posMs);
    void setDurationMs(int64_t durMs);
    void setBuffering(bool buffering);

    int64_t positionMs() const noexcept { return m_positionMs; }
    int64_t durationMs() const noexcept { return m_durationMs; }

signals:
    void seekRequested(qint64 posMs);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    double ratioAtX(double x) const;

    ThemeManager* m_theme = nullptr;
    int64_t m_positionMs = 0;
    int64_t m_durationMs = 0;
    bool m_buffering = false;
    bool m_hovered = false;
    bool m_dragging = false;
    double m_dragRatio = 0.0;
};

// ---------------------------------------------------------------------------
// SongRowWidget — List & Queue styles (Queue uses 16px rounded active pill)
// ---------------------------------------------------------------------------
class SongRowWidget : public QWidget {
    Q_OBJECT
public:
    enum class Style : uint8_t { List, Queue, Compact };

    explicit SongRowWidget(const SongItem& song,
                           ThemeManager* theme,
                           Style style = Style::List,
                           bool active = false,
                           QWidget* parent = nullptr);

    const SongItem& song() const noexcept { return m_song; }
    void setCoverPixmap(const QPixmap& pixmap);
    void setActive(bool active);
    void setIndexBadge(int oneBasedIndex);
    void setSelected(bool selected);
    void setSelectionMode(bool enabled);

signals:
    void clicked(const arris::SongItem& song);
    void playNextClicked(const arris::SongItem& song);
    void moreClicked(const arris::SongItem& song, const QPoint& globalPos);
    void removeClicked(const arris::SongItem& song);
    void moveUpClicked(const arris::SongItem& song);
    void moveDownClicked(const arris::SongItem& song);
    void selectionToggled(const arris::SongItem& song);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void buildUi();
    void applyTheme();

    SongItem m_song;
    ThemeManager* m_theme = nullptr;
    Style m_style = Style::List;
    bool m_active = false;
    bool m_hovered = false;
    bool m_pressed = false;
    bool m_selectionMode = false;
    bool m_selected = false;

    RoundedCoverWidget* m_cover = nullptr;
    QLabel* m_indexLabel = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_subtitleLabel = nullptr;
    QLabel* m_durationLabel = nullptr;
    QLabel* m_sourceBadge = nullptr;
    QLabel* m_vipBadge = nullptr;
    QPushButton* m_checkMark = nullptr;
    QWidget* m_actionsWrap = nullptr;
};

// ---------------------------------------------------------------------------
// PlaylistCardWidget — Card & List modes with independent circular Play btn
// ---------------------------------------------------------------------------
class PlaylistCardWidget : public QWidget {
    Q_OBJECT
public:
    enum class Mode : uint8_t { Card, List };

    explicit PlaylistCardWidget(const Playlist& playlist,
                                ThemeManager* theme,
                                Mode mode = Mode::Card,
                                int coverSize = 152,
                                QWidget* parent = nullptr);

    const Playlist& playlist() const noexcept { return m_playlist; }
    void setCoverPixmap(const QPixmap& pixmap);
    void setSubtitle(const QString& text);

signals:
    void opened(const arris::Playlist& playlist);
    void playClicked(const arris::Playlist& playlist);
    void contextMenuRequested(const arris::Playlist& playlist, const QPoint& globalPos);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    Playlist m_playlist;
    ThemeManager* m_theme = nullptr;
    Mode m_mode = Mode::Card;
    bool m_hovered = false;
    bool m_pressed = false;
    RoundedCoverWidget* m_cover = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;
    ArrisIconButton* m_playBtn = nullptr;
};

// ---------------------------------------------------------------------------
// QrCodeWidget — native QR rendering using libqrencode
// ---------------------------------------------------------------------------
class QrCodeWidget : public QWidget {
    Q_OBJECT
public:
    explicit QrCodeWidget(int sizePx = 216, QWidget* parent = nullptr);
    void setQrText(const QString& text);
    void setQrPixmap(const QPixmap& pixmap);
    void clearQr();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    int m_sizePx = 216;
    QPixmap m_pixmap;
    QString m_fallbackText;
};

// ---------------------------------------------------------------------------
// ArrisBackButton — circular 42x42 MetroIconButtonSurface back button
// ---------------------------------------------------------------------------
class ArrisBackButton : public QAbstractButton {
    Q_OBJECT
public:
    explicit ArrisBackButton(ThemeManager* theme,
                             const QString& tooltip = QStringLiteral("返回"),
                             int sizePx = 42,
                             QWidget* parent = nullptr);

    QSize sizeHint() const override { return {m_sizePx, m_sizePx}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    ThemeManager* m_theme = nullptr;
    int m_sizePx = 42;
    bool m_hovered = false;
};

// ---------------------------------------------------------------------------
// ArrisSectionLabel — 12px semibold section title matching SettingsRows.kt
// ---------------------------------------------------------------------------
class ArrisSectionLabel : public QLabel {
    Q_OBJECT
public:
    explicit ArrisSectionLabel(const QString& text,
                               ThemeManager* theme,
                               QWidget* parent = nullptr);

private:
    void applyTheme();
    ThemeManager* m_theme = nullptr;
};

// ---------------------------------------------------------------------------
// ArrisSettingsNavRow — Level-1 hub row inside a unified ArrisSurface
// ---------------------------------------------------------------------------
class ArrisSettingsNavRow : public QWidget {
    Q_OBJECT
public:
    explicit ArrisSettingsNavRow(ArrisIcon icon,
                                 const QString& title,
                                 const QString& subtitle,
                                 ThemeManager* theme,
                                 bool showDivider = true,
                                 QWidget* parent = nullptr);

    void setTitle(const QString& title);
    void setSubtitle(const QString& subtitle);
    void setShowDivider(bool show);

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void applyTheme();

    ThemeManager* m_theme = nullptr;
    ArrisIcon m_icon = ArrisIcon::None;
    bool m_showDivider = true;
    bool m_hovered = false;
    bool m_pressed = false;
    QWidget* m_iconBadge = nullptr;
    ArrisVectorIcon* m_iconWidget = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_subtitleLabel = nullptr;
    ArrisVectorIcon* m_chevron = nullptr;
};

// ---------------------------------------------------------------------------
// ArrisSwitchRow — whole-row clickable switch row matching SettingSwitchRow
// ---------------------------------------------------------------------------
class ArrisSwitchRow : public QWidget {
    Q_OBJECT
public:
    explicit ArrisSwitchRow(const QString& title,
                            const QString& description,
                            ThemeManager* theme,
                            bool checked = false,
                            QWidget* parent = nullptr);

    bool isChecked() const noexcept;
    void setChecked(bool checked);
    void setRowEnabled(bool enabled);
    void setDescription(const QString& description);
    void setShowDivider(bool show);

signals:
    void toggled(bool checked);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void applyTheme();

    ThemeManager* m_theme = nullptr;
    bool m_rowEnabled = true;
    bool m_showDivider = true;
    bool m_hovered = false;
    bool m_pressed = false;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_descLabel = nullptr;
    ArrisToggleSwitch* m_switch = nullptr;
};

// ---------------------------------------------------------------------------
// ArrisActionRow — whole-row clickable action row matching SettingActionRow
// ---------------------------------------------------------------------------
class ArrisActionRow : public QWidget {
    Q_OBJECT
public:
    explicit ArrisActionRow(const QString& label,
                            const QString& subtitle,
                            const QString& trailingText,
                            bool accentLabel,
                            ThemeManager* theme,
                            bool showDivider = true,
                            QWidget* parent = nullptr);

    void setLabel(const QString& label);
    void setSubtitle(const QString& subtitle);
    void setTrailingText(const QString& trailing);
    void setAccentLabel(bool accent);
    void setRowEnabled(bool enabled);
    void setShowDivider(bool show);

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void applyTheme();

    ThemeManager* m_theme = nullptr;
    bool m_accentLabel = false;
    bool m_rowEnabled = true;
    bool m_showDivider = true;
    bool m_hovered = false;
    bool m_pressed = false;
    QLabel* m_label = nullptr;
    QLabel* m_subtitle = nullptr;
    QLabel* m_trailing = nullptr;
    ArrisVectorIcon* m_chevron = nullptr;
};

// ---------------------------------------------------------------------------
// ArrisCacheUsageLine — indented key-value breakdown row (SettingsRows.kt)
// ---------------------------------------------------------------------------
class ArrisCacheUsageLine : public QWidget {
    Q_OBJECT
public:
    explicit ArrisCacheUsageLine(const QString& label,
                                 const QString& value,
                                 ThemeManager* theme,
                                 QWidget* parent = nullptr);

    void setValue(const QString& value);

private:
    void applyTheme();

    ThemeManager* m_theme = nullptr;
    QLabel* m_label = nullptr;
    QLabel* m_value = nullptr;
};

} // namespace arris
