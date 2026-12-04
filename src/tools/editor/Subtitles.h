#pragma once

#include "tools/editor/EditProject.h"

#include <QString>
#include <QVector>

// Sous-titres du montage : fichiers .srt, découpage des phrases reconnues en répliques lisibles,
// langues et modèles de reconnaissance vocale proposés.
namespace mt::editor::subtitles {

// Morceau de texte reconnu, avec son minutage (secondes sur la timeline).
struct Segment
{
    double start = 0;
    double end = 0;
    QString text;
};

// Horodatage SRT : « 00:01:02,345 ».
QString srtTime(double seconds);
QString toSrt(const QVector<TextClip> &cues);
// Lit un fichier .srt (ou WebVTT simple). Les répliques renvoyées n'ont que texte et minutage.
QVector<TextClip> fromSrt(const QString &content, QString *error = nullptr);

struct CueOptions
{
    int maxChars = 42;          // longueur maximale d'une réplique (sur une ou deux lignes)
    int lineChars = 32;         // au-delà, la réplique passe sur deux lignes
    double minDuration = 0.6;   // durée minimale d'affichage (s)
    double maxGapFill = 0.3;    // un trou plus court est comblé (la réplique reste affichée)
};
// Transforme les segments reconnus en répliques : texte nettoyé, découpé selon la longueur
// maximale (au prorata du temps), retours à la ligne équilibrés, durées minimales.
QVector<TextClip> cuesFromSegments(const QVector<Segment> &segments, const CueOptions &options = {});
// Coupe une phrase en deux lignes équilibrées si elle dépasse « lineChars ».
QString wrapLines(const QString &text, int lineChars);

struct Language
{
    QString code;   // code whisper (« fr », « en »…), vide = détection automatique
    QString label;
};
const QVector<Language> &languages();

struct Model
{
    QString id;
    QString file;          // nom du fichier ggml
    QString label;
    QString description;
    int sizeMb = 0;
    QString url() const;
};
const QVector<Model> &models();
const Model *model(const QString &id);
// Dossier des modèles téléchargés (données de l'application).
QString modelsDirectory();
QString modelPath(const Model &m);
bool isModelInstalled(const Model &m);

// Apparences prêtes à l'emploi pour les sous-titres.
struct Style
{
    QString name;
    TextClip look;
};
const QVector<Style> &styles();

} // namespace mt::editor::subtitles
