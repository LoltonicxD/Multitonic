#pragma once

#include "tools/studio/StudioSettings.h"

#include <QDialog>
#include <QHash>

class QCheckBox;
class QComboBox;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QListWidget;
class QNetworkAccessManager;
class QPlainTextEdit;
class QSpinBox;
class QStackedWidget;

namespace mt::studio {

// Réglages d'un encodeur vidéo (partagé par la diffusion et l'enregistrement).
class EncoderForm : public QWidget
{
    Q_OBJECT
public:
    EncoderForm(bool streaming, QWidget *parent = nullptr);
    void load(const EncoderSettings &e);
    EncoderSettings value() const;
    void refreshAvailability();

private:
    void encoderChanged();
    void rateControlChanged();

    bool m_streaming;
    QComboBox *m_encoder;
    QComboBox *m_rc;
    QSpinBox *m_bitrate;
    QSpinBox *m_maxBitrate;
    QSpinBox *m_quality;
    QSpinBox *m_keyframe;
    QComboBox *m_preset;
    QComboBox *m_profile;
    QComboBox *m_tune;
    QSpinBox *m_bframes;
    QCheckBox *m_psycho;
    QLineEdit *m_custom;
    QLabel *m_qualityLabel;
    QLabel *m_bitrateLabel;
    QLabel *m_maxLabel;
};

class StudioSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    StudioSettingsDialog(const StudioSettings &settings, bool outputsActive, QWidget *parent = nullptr);
    StudioSettings settings() const;
    // Ouvre directement une page (« stream », « output », « audio », « video »…).
    void showPage(const QString &page);

private:
    QWidget *buildGeneral();
    QWidget *buildStream();
    QWidget *buildOutput();
    QWidget *buildAudio();
    QWidget *buildVideo();
    QWidget *buildHotkeys();
    QWidget *buildAdvanced();
    void serviceChanged();
    void refreshTwitchServers();

    StudioSettings m_s;
    bool m_outputsActive;
    QListWidget *m_nav;
    QStackedWidget *m_pages;
    QStringList m_pageIds;

    // Général
    QCheckBox *m_confirmStart, *m_confirmStop, *m_confirmStopRec, *m_recordWhenStreaming, *m_keepRecording,
        *m_snapping, *m_swap, *m_safeAreas;
    QSpinBox *m_snapDistance;
    // Diffusion
    QComboBox *m_service, *m_server;
    QLineEdit *m_key, *m_user, *m_pass;
    QCheckBox *m_useAuth;
    QLabel *m_serviceHelp, *m_keyLink, *m_recommend;
    QPushButton *m_refreshServers;
    QNetworkAccessManager *m_net = nullptr;
    QCheckBox *m_primaryEnabled;
    QListWidget *m_destList;                      // multi-diffusion : destinations supplémentaires
    QList<StreamDestination> m_extraDests;
    void refreshDestinationList();
    void editDestination(int index);              // -1 = nouvelle destination
    // Sortie
    EncoderForm *m_streamEnc, *m_recordEnc;
    QSpinBox *m_streamAudioBitrate, *m_recordAudioBitrate, *m_replaySeconds;
    QComboBox *m_streamTrack, *m_format, *m_audioEncoder;
    QLineEdit *m_folder, *m_pattern;
    QCheckBox *m_sameAsStream, *m_remux, *m_replay;
    QList<QCheckBox *> m_tracks;
    // Audio
    QComboBox *m_rate, *m_channels, *m_desktop1, *m_desktop2, *m_mic1, *m_mic2, *m_mic3, *m_monitorDev, *m_decay;
    QCheckBox *m_peakHold;
    // Vidéo
    QComboBox *m_base, *m_output, *m_scale, *m_fps, *m_colorFormat, *m_colorSpace, *m_colorRange;
    // Raccourcis
    QHash<QString, QKeySequenceEdit *> m_keys;
    // Avancé
    QCheckBox *m_reconnect, *m_nodelay;
    QSpinBox *m_retryDelay, *m_maxRetries, *m_previewFps;
    QLineEdit *m_shots;
};

} // namespace mt::studio
