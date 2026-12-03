#pragma once

#include "tools/audio/AudioIO.h"
#include "tools/audio/AudioProject.h"
#include "tools/audio/Effects.h"

#include <QDialog>
#include <QHash>
#include <QPointer>

#include <atomic>
#include <functional>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QTableWidget;

namespace mt::audio {

class AudioEngine;

// Exécute un calcul long dans un fil secondaire avec une fenêtre de progression.
// « progress » (0–1, ou < 0 si inconnu) et « cancel » sont partagés avec le calcul.
// Renvoie false si l'utilisateur a annulé.
using BusyTask = std::function<void(std::atomic<double> &progress, std::atomic<bool> &cancel)>;
bool runBusy(QWidget *parent, const QString &label, const BusyTask &task, bool cancellable = false);

// Courbe de réponse d'un égaliseur / filtre, ou courbe de transfert d'un compresseur.
class CurveView : public QWidget
{
    Q_OBJECT
public:
    enum class Mode { Frequency, Transfer };
    explicit CurveView(Mode mode, QWidget *parent = nullptr);
    void setFunction(std::function<double(double)> fn); // fréquence (Hz) → dB, ou entrée dB → sortie dB
    QSize sizeHint() const override { return {460, 150}; }

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    Mode m_mode;
    std::function<double(double)> m_fn;
};

// Boîte de dialogue générique construite à partir de la description d'un effet.
class EffectDialog : public QDialog
{
    Q_OBJECT
public:
    EffectDialog(const fx::Effect &effect, const Buffer &previewSource, const fx::Context &context, AudioEngine *engine,
                 dsp::NoiseProfile *noiseProfile, std::function<Buffer()> noiseSelection, QWidget *parent = nullptr);
    fx::Values values() const;
    static fx::Values lastValues(const fx::Effect &effect);

private:
    void setValues(const fx::Values &v);
    void refreshCurve();
    void preview();

    const fx::Effect &m_effect;
    Buffer m_previewSource;
    fx::Context m_context;
    QPointer<AudioEngine> m_engine;
    dsp::NoiseProfile *m_profile;
    std::function<Buffer()> m_noiseSelection;
    QHash<QString, std::function<QVariant()>> m_getters;
    QHash<QString, std::function<void(const QVariant &)>> m_setters;
    CurveView *m_curve = nullptr;
    QLabel *m_profileStatus = nullptr;
};

struct ExportRequest
{
    io::ExportOptions options;
    QString path;
    bool selectionOnly = false;
    bool perLabel = false;     // un fichier par marqueur (région)
};

class ExportDialog : public QDialog
{
    Q_OBJECT
public:
    ExportDialog(bool hasSelection, bool hasLabels, double projectSeconds, int projectRate, QWidget *parent = nullptr);
    ExportRequest request() const;

private:
    void updateFormat();
    void updateEstimate();

    QComboBox *m_format;
    QComboBox *m_bitrate;
    QComboBox *m_rate;
    QComboBox *m_channels;
    QComboBox *m_range;
    QLineEdit *m_path;
    QHash<QString, QLineEdit *> m_tags;
    QLabel *m_estimate;
    double m_seconds;
    double m_selectionSeconds = 0;
    int m_projectRate;
};

// Spectre de fréquences (analyse FFT) avec lecture de la note sous la souris.
class SpectrumDialog : public QDialog
{
    Q_OBJECT
public:
    SpectrumDialog(const Buffer &b, QWidget *parent = nullptr);
};

// Mesures : crête, RMS, sonie LUFS, composante continue, écrêtage.
class StatsDialog : public QDialog
{
    Q_OBJECT
public:
    StatsDialog(const Buffer &b, const QString &scope, QWidget *parent = nullptr);
};

class LabelsDialog : public QDialog
{
    Q_OBJECT
public:
    LabelsDialog(const std::vector<Label> &labels, int rate, QWidget *parent = nullptr);
    std::vector<Label> labels() const;
    int jumpTo() const { return m_jump; }

private:
    QTableWidget *m_table;
    int m_rate;
    int m_jump = -1;
};

// Préférences : périphériques, enregistrement, fréquence par défaut.
class AudioSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    AudioSettingsDialog(AudioEngine *engine, QWidget *parent = nullptr);
};

namespace prefs {
int defaultRate();
int recordChannels();
bool playOthersWhileRecording();
}

} // namespace mt::audio
