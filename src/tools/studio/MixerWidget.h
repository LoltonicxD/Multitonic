#pragma once

#include "tools/studio/AudioDsp.h"

#include <QHash>
#include <QPointer>
#include <QWidget>

class QLabel;
class QSlider;
class QToolButton;
class QVBoxLayout;

namespace mt::studio {

class AudioMixer;
class StudioModel;

// Vumètre stéréo horizontal : zones verte / jaune / rouge, RMS, crête et maintien de crête.
class VuMeter : public QWidget
{
    Q_OBJECT
public:
    explicit VuMeter(QWidget *parent = nullptr);
    void setLevels(const MeterLevels &l);
    void setMuted(bool muted);
    QSize sizeHint() const override { return {240, 22}; }
    QSize minimumSizeHint() const override { return {80, 18}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    MeterLevels m_levels;
    bool m_muted = false;
};

// Conversion position du fader (0..1) ↔ gain linéaire (courbe cubique, 1 = 0 dB).
float faderToGain(double pos);
double gainToFader(float gain);

class ChannelStrip : public QWidget
{
    Q_OBJECT
public:
    ChannelStrip(StudioModel *model, const QString &sourceId, QWidget *parent = nullptr);
    QString sourceId() const { return m_id; }
    void refresh();
    void setLevels(const MeterLevels &l);

signals:
    void filtersRequested(const QString &sourceId);
    void propertiesRequested(const QString &sourceId);
    void advancedRequested();

private:
    QPointer<StudioModel> m_model;
    QString m_id;
    QLabel *m_name;
    QLabel *m_db;
    VuMeter *m_meter;
    QSlider *m_fader;
    QToolButton *m_mute;
    QToolButton *m_monitor;
    QToolButton *m_menu;
};

// Dock « Mixeur audio » : une tranche par source sonore.
class MixerPanel : public QWidget
{
    Q_OBJECT
public:
    MixerPanel(StudioModel *model, AudioMixer *mixer, QWidget *parent = nullptr);
    void rebuild();

signals:
    void filtersRequested(const QString &sourceId);
    void propertiesRequested(const QString &sourceId);
    void advancedRequested();

private:
    void updateMeters();

    QPointer<StudioModel> m_model;
    QPointer<AudioMixer> m_mixer;
    QVBoxLayout *m_list;
    QHash<QString, ChannelStrip *> m_strips;
    QLabel *m_empty;
};

} // namespace mt::studio
