#pragma once

#include "core/EqualizerModel.hpp"
#include "ui/ThemeManager.hpp"

#include <QDialog>
#include <QJsonArray>
#include <QString>

#include <array>
#include <vector>

class QHBoxLayout;
class QLabel;
class QScrollArea;
class QSlider;
class QTimer;

namespace arris {

class ArrisChip;
class ArrisToggleSwitch;
class FrequencyCurveWidget;

class EqualizerDialog : public QDialog {
    Q_OBJECT
public:
    explicit EqualizerDialog(ThemeManager* theme,
                             bool enabled,
                             const QString& presetName,
                             const EqualizerModel::GainsArray& gainsMb,
                             const QJsonArray& customPresets,
                             QWidget* parent = nullptr);

    bool eqEnabled() const noexcept { return m_enabled; }
    QString presetName() const { return m_presetName; }
    EqualizerModel::GainsArray gainsMb() const noexcept { return m_gainsMb; }
    QJsonArray customPresets() const { return m_customPresets; }

signals:
    void equalizerChanged(bool enabled,
                          const QString& presetName,
                          const arris::EqualizerModel::GainsArray& gainsMb,
                          const QJsonArray& customPresets);

protected:
    void done(int r) override;

private:
    void buildUi();
    void updateThemeStyles();
    void rebuildPresetChips();
    void syncControlsFromState();
    void applyPreset(const QString& name, const EqualizerModel::GainsArray& gains);
    void onBandGainChanged(int bandIndex, int gainMb);
    void onSaveCustomPreset();
    void onImportPreset();
    void onExportPreset();
    void onReset();
    void scheduleEmitChanged();
    void flushEmitChanged();
    void emitChanged();
    QString matchPresetName(const EqualizerModel::GainsArray& gains) const;
    std::vector<EqualizerModel::Preset> decodedCustomPresets() const;
    void setDecodedCustomPresets(const std::vector<EqualizerModel::Preset>& presets);
    void showStatus(const QString& text, bool isError = false);
    static bool containsControlChars(const QString& text) noexcept;
    static QString sanitizeExportFilename(const QString& name);
    static QString formatBandFreq(int hz);
    static QString formatDb(int gainMb);

    ThemeManager* m_theme = nullptr;
    bool m_enabled = false;
    QString m_presetName;
    EqualizerModel::GainsArray m_gainsMb{};
    QJsonArray m_customPresets;
    bool m_updatingControls = false;
    bool m_statusIsError = false;
    bool m_pendingEmit = false;

    QTimer* m_emitDebounceTimer = nullptr;

    QLabel* m_titleLabel = nullptr;
    QLabel* m_subtitleLabel = nullptr;
    QLabel* m_enableLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    ArrisToggleSwitch* m_enableSwitch = nullptr;
    FrequencyCurveWidget* m_curveWidget = nullptr;

    QScrollArea* m_presetsScroll = nullptr;
    QWidget* m_builtInChipsWrap = nullptr;
    QHBoxLayout* m_builtInChipsLayout = nullptr;
    QWidget* m_customChipsWrap = nullptr;
    QHBoxLayout* m_customChipsLayout = nullptr;
    std::vector<std::pair<QString, ArrisChip*>> m_presetChips;

    std::array<QSlider*, EqualizerModel::BAND_COUNT> m_sliders{};
    std::array<QLabel*, EqualizerModel::BAND_COUNT> m_dbLabels{};
    std::array<QLabel*, EqualizerModel::BAND_COUNT> m_freqLabels{};
};

} // namespace arris
