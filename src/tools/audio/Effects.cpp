#include "tools/audio/Effects.h"

#include <QObject>
#include <QRandomGenerator>

#include <algorithm>
#include <cmath>

namespace mt::audio::fx {

namespace {

Param num(const QString &key, const QString &label, double min, double max, double def, int decimals = 1,
          const QString &unit = {}, const QString &tip = {})
{
    Param p;
    p.key = key;
    p.label = label;
    p.min = min;
    p.max = max;
    p.def = def;
    p.decimals = decimals;
    p.unit = unit;
    p.tip = tip;
    return p;
}

Param choice(const QString &key, const QString &label, const QStringList &choices, int def = 0)
{
    Param p;
    p.key = key;
    p.label = label;
    p.kind = Param::Choice;
    p.choices = choices;
    p.min = 0;
    p.max = choices.size() - 1;
    p.def = def;
    p.decimals = 0;
    return p;
}

Param toggle(const QString &key, const QString &label, bool def)
{
    Param p;
    p.key = key;
    p.label = label;
    p.kind = Param::Toggle;
    p.def = def ? 1 : 0;
    return p;
}

Param text(const QString &key, const QString &label, const QString &def)
{
    Param p;
    p.key = key;
    p.label = label;
    p.kind = Param::Text;
    p.defText = def;
    return p;
}

QStringList curves()
{
    return {QObject::tr("Linéaire"), QObject::tr("Logarithmique (doux à l'oreille)"), QObject::tr("Exponentielle"),
            QObject::tr("En S")};
}

QStringList waves()
{
    return {QObject::tr("Sinusoïde"), QObject::tr("Carré"), QObject::tr("Dent de scie"), QObject::tr("Triangle")};
}

Param durationParam()
{
    return num("duration", QObject::tr("Durée"), 0.01, 3600, 5, 2, QObject::tr("s"),
               QObject::tr("Ignorée si une zone est sélectionnée : le son remplit la sélection."));
}

qint64 generatorFrames(const Values &v, const Context &c)
{
    return c.selectionFrames > 0 ? c.selectionFrames : qint64(std::llround(number(v, "duration", 5) * c.rate));
}

Values vals(std::initializer_list<std::pair<const char *, QVariant>> list)
{
    Values v;
    for (const auto &[k, val] : list)
        v.insert(QString::fromLatin1(k), val);
    return v;
}

QVector<Effect> build()
{
    using B = Buffer;
    using V = Values;
    using C = Context;
    QVector<Effect> all;

    // ===================== Volume =====================
    {
        Effect e;
        e.id = "amplify";
        e.name = QObject::tr("Amplifier");
        e.description = QObject::tr("Monte ou baisse le volume de la sélection.");
        e.category = Category::Volume;
        e.params = {num("gain", QObject::tr("Gain"), -50, 50, 3, 1, QObject::tr("dB"))};
        e.presets = {{QObject::tr("Doubler (+6 dB)"), vals({{"gain", 6.02}})},
                     {QObject::tr("Moitié (−6 dB)"), vals({{"gain", -6.02}})}};
        e.apply = [](const B &in, const V &v, const C &) { B b = in; dsp::gain(b, number(v, "gain")); return b; };
        all << e;
    }
    {
        Effect e;
        e.id = "normalize";
        e.name = QObject::tr("Normaliser (crête)");
        e.description = QObject::tr("Ajuste le volume pour que la crête atteigne le niveau voulu.");
        e.category = Category::Volume;
        e.params = {num("peak", QObject::tr("Crête maximale"), -30, 0, -1, 1, QObject::tr("dBFS")),
                    toggle("dc", QObject::tr("Supprimer la composante continue (DC)"), true),
                    toggle("independent", QObject::tr("Normaliser les canaux séparément"), false)};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::normalize(b, number(v, "peak"), v.value("dc").toBool(), v.value("independent").toBool());
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "loudness";
        e.name = QObject::tr("Normaliser la sonie (LUFS)");
        e.description = QObject::tr("Règle le volume perçu (norme EBU R128 / ITU BS.1770), comme les plateformes de streaming.");
        e.category = Category::Volume;
        e.params = {num("target", QObject::tr("Sonie cible"), -40, -5, -14, 1, QObject::tr("LUFS")),
                    toggle("limit", QObject::tr("Limiter les crêtes à −1 dBFS"), true)};
        e.presets = {{QObject::tr("Spotify / YouTube (−14 LUFS)"), vals({{"target", -14.0}})},
                     {QObject::tr("Apple Music (−16 LUFS)"), vals({{"target", -16.0}})},
                     {QObject::tr("Podcast (−16 LUFS)"), vals({{"target", -16.0}})},
                     {QObject::tr("Télévision EBU R128 (−23 LUFS)"), vals({{"target", -23.0}})}};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::normalizeLoudness(b, number(v, "target"));
            if (v.value("limit").toBool())
                dsp::limit(b, -1, 50);
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "fadein";
        e.name = QObject::tr("Fondu d'entrée");
        e.description = QObject::tr("Le son apparaît progressivement sur toute la sélection.");
        e.category = Category::Volume;
        e.params = {choice("curve", QObject::tr("Courbe"), curves(), 0)};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::fadeIn(b, dsp::FadeCurve(int(number(v, "curve"))));
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "fadeout";
        e.name = QObject::tr("Fondu de sortie");
        e.description = QObject::tr("Le son disparaît progressivement sur toute la sélection.");
        e.category = Category::Volume;
        e.params = {choice("curve", QObject::tr("Courbe"), curves(), 0)};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::fadeOut(b, dsp::FadeCurve(int(number(v, "curve"))));
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "adjustablefade";
        e.name = QObject::tr("Fondu réglable");
        e.description = QObject::tr("Fait varier le volume d'un pourcentage à un autre (ducking, montée partielle…).");
        e.category = Category::Volume;
        e.params = {num("start", QObject::tr("Volume au début"), 0, 400, 100, 0, QObject::tr("%")),
                    num("end", QObject::tr("Volume à la fin"), 0, 400, 30, 0, QObject::tr("%")),
                    choice("curve", QObject::tr("Courbe"), curves(), 3)};
        e.presets = {{QObject::tr("Baisser sous une voix (100 → 30 %)"), vals({{"start", 100.0}, {"end", 30.0}})},
                     {QObject::tr("Remonter (30 → 100 %)"), vals({{"start", 30.0}, {"end", 100.0}})}};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::adjustableFade(b, number(v, "start"), number(v, "end"), dsp::FadeCurve(int(number(v, "curve"))));
            return b;
        };
        all << e;
    }

    // ===================== Égaliseur et filtres =====================
    {
        Effect e;
        e.id = "graphiceq";
        e.name = QObject::tr("Égaliseur graphique");
        e.description = QObject::tr("Dix bandes de 31 Hz à 16 kHz, de −24 à +24 dB.");
        e.category = Category::Filters;
        for (int i = 0; i < dsp::kGraphicEqCount; ++i) {
            const double f = dsp::kGraphicEqBands[i];
            const QString label = f >= 1000 ? QStringLiteral("%1 kHz").arg(f / 1000) : QStringLiteral("%1 Hz").arg(std::round(f));
            e.params << num(QStringLiteral("b%1").arg(i), label, -24, 24, 0, 1, QObject::tr("dB"));
        }
        auto curve = [](std::initializer_list<double> g) {
            Values v;
            int i = 0;
            for (double x : g)
                v.insert(QStringLiteral("b%1").arg(i++), x);
            return v;
        };
        e.presets = {{QObject::tr("Plat"), curve({0, 0, 0, 0, 0, 0, 0, 0, 0, 0})},
                     {QObject::tr("Basses renforcées"), curve({6, 5, 4, 2, 0, 0, 0, 0, 0, 0})},
                     {QObject::tr("Aigus renforcés"), curve({0, 0, 0, 0, 0, 1, 2, 4, 5, 6})},
                     {QObject::tr("Voix / podcast"), curve({-12, -6, -2, 0, 1, 2, 3, 2, 1, 0})},
                     {QObject::tr("Radio / téléphone"), curve({-24, -24, -12, 0, 4, 6, 4, -12, -24, -24})},
                     {QObject::tr("Courbe en V (pop)"), curve({5, 4, 2, 0, -2, -2, 0, 2, 4, 5})},
                     {QObject::tr("Loudness"), curve({6, 4, 0, 0, -2, 0, -1, 0, 4, 2})}};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            double g[dsp::kGraphicEqCount];
            for (int i = 0; i < dsp::kGraphicEqCount; ++i)
                g[i] = number(v, QStringLiteral("b%1").arg(i));
            dsp::graphicEq(b, g);
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "basstreble";
        e.name = QObject::tr("Basses et aigus");
        e.description = QObject::tr("Réglage rapide du grave (250 Hz) et de l'aigu (4 kHz).");
        e.category = Category::Filters;
        e.params = {num("bass", QObject::tr("Basses"), -30, 30, 4, 1, QObject::tr("dB")),
                    num("treble", QObject::tr("Aigus"), -30, 30, 0, 1, QObject::tr("dB")),
                    num("volume", QObject::tr("Volume"), -30, 30, 0, 1, QObject::tr("dB"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::bassTreble(b, number(v, "bass"), number(v, "treble"), number(v, "volume"));
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "filter";
        e.name = QObject::tr("Filtre (passe-bas, passe-haut…)");
        e.description = QObject::tr("Filtre paramétrique : coupe ou accentue une zone de fréquences.");
        e.category = Category::Filters;
        e.params = {choice("type", QObject::tr("Type"),
                           {QObject::tr("Passe-bas"), QObject::tr("Passe-haut"), QObject::tr("Passe-bande"),
                            QObject::tr("Coupe-bande (notch)"), QObject::tr("Cloche (égaliseur)"),
                            QObject::tr("Plateau grave"), QObject::tr("Plateau aigu")},
                           1),
                    num("freq", QObject::tr("Fréquence"), 10, 22000, 100, 0, QObject::tr("Hz")),
                    num("q", QObject::tr("Résonance (Q)"), 0.1, 20, 0.71, 2),
                    num("gain", QObject::tr("Gain (cloche, plateaux)"), -30, 30, 6, 1, QObject::tr("dB")),
                    choice("slope", QObject::tr("Pente"), {"12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct"}, 1)};
        e.presets = {{QObject::tr("Couper les graves (rumble)"), vals({{"type", 1}, {"freq", 80.0}, {"slope", 1}})},
                     {QObject::tr("Couper les aigus (souffle)"), vals({{"type", 0}, {"freq", 8000.0}, {"slope", 1}})},
                     {QObject::tr("Présence voix (+4 dB à 3 kHz)"), vals({{"type", 4}, {"freq", 3000.0}, {"q", 1.0}, {"gain", 4.0}})}};
        e.apply = [](const B &in, const V &v, const C &) {
            static const dsp::Biquad::Type types[] = {dsp::Biquad::LowPass, dsp::Biquad::HighPass, dsp::Biquad::BandPass,
                                                      dsp::Biquad::Notch, dsp::Biquad::Peak, dsp::Biquad::LowShelf,
                                                      dsp::Biquad::HighShelf};
            const int t = std::clamp(int(number(v, "type")), 0, 6);
            const bool cascade = t <= 2; // les pentes s'appliquent aux passe-bas/haut/bande
            B b = in;
            dsp::filter(b, types[t], number(v, "freq"), number(v, "q", 0.71), number(v, "gain"),
                        cascade ? int(number(v, "slope")) + 1 : 1);
            return b;
        };
        all << e;
    }

    // ===================== Dynamique =====================
    {
        Effect e;
        e.id = "compressor";
        e.name = QObject::tr("Compresseur");
        e.description = QObject::tr("Réduit l'écart entre les passages forts et faibles.");
        e.category = Category::Dynamics;
        e.params = {num("threshold", QObject::tr("Seuil"), -60, 0, -18, 1, QObject::tr("dB")),
                    num("ratio", QObject::tr("Taux"), 1, 20, 4, 1, QObject::tr(":1")),
                    num("attack", QObject::tr("Attaque"), 0.1, 200, 10, 1, QObject::tr("ms")),
                    num("release", QObject::tr("Relâchement"), 5, 2000, 150, 0, QObject::tr("ms")),
                    num("knee", QObject::tr("Genou"), 0, 24, 6, 1, QObject::tr("dB")),
                    num("makeup", QObject::tr("Gain de compensation"), -12, 30, 0, 1, QObject::tr("dB")),
                    toggle("auto", QObject::tr("Compensation automatique"), true)};
        e.presets = {{QObject::tr("Voix douce"), vals({{"threshold", -20.0}, {"ratio", 3.0}, {"attack", 15.0}, {"release", 200.0}})},
                     {QObject::tr("Voix radio"), vals({{"threshold", -24.0}, {"ratio", 6.0}, {"attack", 5.0}, {"release", 100.0}})},
                     {QObject::tr("Batterie punchy"), vals({{"threshold", -16.0}, {"ratio", 4.0}, {"attack", 30.0}, {"release", 80.0}})},
                     {QObject::tr("Mastering léger"), vals({{"threshold", -10.0}, {"ratio", 2.0}, {"attack", 20.0}, {"release", 250.0}})}};
        e.apply = [](const B &in, const V &v, const C &) {
            dsp::Compressor c;
            c.thresholdDb = number(v, "threshold");
            c.ratio = number(v, "ratio");
            c.attackMs = number(v, "attack");
            c.releaseMs = number(v, "release");
            c.kneeDb = number(v, "knee");
            c.makeupDb = number(v, "makeup");
            c.autoMakeup = v.value("auto").toBool();
            B b = in;
            dsp::compress(b, c);
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "limiter";
        e.name = QObject::tr("Limiteur");
        e.description = QObject::tr("Empêche les crêtes de dépasser un plafond, sans écrêtage audible.");
        e.category = Category::Dynamics;
        e.params = {num("input", QObject::tr("Gain d'entrée"), 0, 24, 0, 1, QObject::tr("dB")),
                    num("ceiling", QObject::tr("Plafond"), -12, 0, -1, 1, QObject::tr("dBFS")),
                    num("release", QObject::tr("Relâchement"), 1, 1000, 50, 0, QObject::tr("ms"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::gain(b, number(v, "input"));
            dsp::limit(b, number(v, "ceiling"), number(v, "release"));
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "gate";
        e.name = QObject::tr("Porte de bruit");
        e.description = QObject::tr("Coupe le son quand il passe sous un seuil (souffle entre les phrases).");
        e.category = Category::Dynamics;
        e.params = {num("threshold", QObject::tr("Seuil"), -90, 0, -45, 1, QObject::tr("dB")),
                    num("reduction", QObject::tr("Atténuation"), 0, 100, 40, 0, QObject::tr("dB")),
                    num("attack", QObject::tr("Attaque"), 0.1, 100, 2, 1, QObject::tr("ms")),
                    num("hold", QObject::tr("Maintien"), 0, 1000, 60, 0, QObject::tr("ms")),
                    num("release", QObject::tr("Relâchement"), 5, 2000, 150, 0, QObject::tr("ms"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::noiseGate(b, number(v, "threshold"), number(v, "reduction"), number(v, "attack"), number(v, "hold"),
                           number(v, "release"));
            return b;
        };
        all << e;
    }

    // ===================== Restauration =====================
    {
        Effect e;
        e.id = "noisereduction";
        e.name = QObject::tr("Réduction de bruit");
        e.description = QObject::tr("1. Sélectionnez quelques secondes de bruit seul et cliquez « Prendre le profil ». "
                                    "2. Sélectionnez tout le passage à nettoyer et appliquez.");
        e.category = Category::Restoration;
        e.needsNoiseProfile = true;
        e.params = {num("reduction", QObject::tr("Réduction"), 0, 48, 12, 0, QObject::tr("dB")),
                    num("sensitivity", QObject::tr("Sensibilité"), 0, 24, 6, 1, QObject::tr("dB")),
                    num("smoothing", QObject::tr("Lissage des fréquences"), 0, 12, 3, 0, QObject::tr("bandes"))};
        e.apply = [](const B &in, const V &v, const C &c) {
            B b = in;
            if (c.noise)
                dsp::reduceNoise(b, *c.noise, number(v, "reduction"), number(v, "sensitivity"), int(number(v, "smoothing")));
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "hum";
        e.name = QObject::tr("Supprimer le ronflement");
        e.description = QObject::tr("Retire le bourdonnement du secteur (50 ou 60 Hz) et ses harmoniques.");
        e.category = Category::Restoration;
        e.params = {choice("mains", QObject::tr("Fréquence du secteur"), {QObject::tr("50 Hz (Europe)"), QObject::tr("60 Hz (Amérique)")}, 0),
                    num("harmonics", QObject::tr("Harmoniques"), 1, 12, 6, 0),
                    num("q", QObject::tr("Finesse (Q)"), 2, 60, 25, 0)};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            const double base = number(v, "mains") > 0.5 ? 60 : 50;
            for (int h = 1; h <= int(number(v, "harmonics")); ++h)
                if (base * h < b.rate * 0.45)
                    dsp::filter(b, dsp::Biquad::Notch, base * h, number(v, "q"));
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "deesser";
        e.name = QObject::tr("Dé-esseur");
        e.description = QObject::tr("Adoucit les sifflantes (« s », « ch ») d'une voix.");
        e.category = Category::Restoration;
        e.params = {num("freq", QObject::tr("Fréquence des sifflantes"), 3000, 12000, 6500, 0, QObject::tr("Hz")),
                    num("threshold", QObject::tr("Seuil"), -60, 0, -30, 1, QObject::tr("dB")),
                    num("reduction", QObject::tr("Réduction maximale"), 0, 24, 8, 1, QObject::tr("dB"))};
        e.apply = [](const B &in, const V &v, const C &) {
            // Bande des sifflantes compressée séparément puis remélangée.
            B high = in;
            dsp::filter(high, dsp::Biquad::HighPass, number(v, "freq"), 0.7071, 0, 2);
            B low = in;
            for (int c = 0; c < low.channels(); ++c)
                for (size_t i = 0; i < low.ch[size_t(c)].size(); ++i)
                    low.ch[size_t(c)][i] -= high.ch[size_t(c)][i];
            dsp::Compressor comp;
            comp.thresholdDb = number(v, "threshold");
            comp.ratio = 8;
            comp.attackMs = 1;
            comp.releaseMs = 60;
            comp.kneeDb = 3;
            comp.autoMakeup = false;
            B squashed = high;
            dsp::compress(squashed, comp);
            const float floorGain = float(dsp::dbToGain(-number(v, "reduction")));
            for (int c = 0; c < low.channels(); ++c)
                for (size_t i = 0; i < low.ch[size_t(c)].size(); ++i) {
                    const float h = high.ch[size_t(c)][i], s = squashed.ch[size_t(c)][i];
                    const float limited = std::abs(h) > 1e-9f && std::abs(s / h) < floorGain ? h * floorGain : s;
                    low.ch[size_t(c)][i] += limited;
                }
            return low;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "dc";
        e.name = QObject::tr("Supprimer la composante continue");
        e.description = QObject::tr("Recentre la forme d'onde autour de zéro (décalage DC).");
        e.category = Category::Restoration;
        e.apply = [](const B &in, const V &, const C &) { B b = in; dsp::removeDc(b); return b; };
        all << e;
    }
    {
        Effect e;
        e.id = "clipfix";
        e.name = QObject::tr("Adoucir l'écrêtage");
        e.description = QObject::tr("Arrondit les crêtes saturées et laisse de la marge (−1 dBFS).");
        e.category = Category::Restoration;
        e.params = {num("drive", QObject::tr("Intensité"), 0, 12, 3, 1, QObject::tr("dB"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::gain(b, -number(v, "drive"));
            dsp::distort(b, dsp::Distortion::Soft, number(v, "drive"), 1, 0);
            dsp::normalize(b, -1, false, false);
            return b;
        };
        all << e;
    }

    // ===================== Temps et hauteur =====================
    {
        Effect e;
        e.id = "speed";
        e.name = QObject::tr("Changer la vitesse");
        e.description = QObject::tr("Comme un disque : plus vite = plus aigu, plus lent = plus grave.");
        e.category = Category::TimePitch;
        e.changesLength = true;
        e.params = {num("percent", QObject::tr("Vitesse"), 10, 400, 125, 1, QObject::tr("%"))};
        e.presets = {{QObject::tr("33 → 45 tours"), vals({{"percent", 135.0}})},
                     {QObject::tr("45 → 33 tours"), vals({{"percent", 74.07}})},
                     {QObject::tr("Ralenti ×0,5"), vals({{"percent", 50.0}})}};
        e.apply = [](const B &in, const V &v, const C &) { return dsp::changeSpeed(in, number(v, "percent") / 100); };
        all << e;
    }
    {
        Effect e;
        e.id = "tempo";
        e.name = QObject::tr("Changer le tempo");
        e.description = QObject::tr("Accélère ou ralentit sans changer la hauteur.");
        e.category = Category::TimePitch;
        e.changesLength = true;
        e.params = {num("percent", QObject::tr("Tempo"), 25, 400, 110, 1, QObject::tr("%"))};
        e.apply = [](const B &in, const V &v, const C &) { return dsp::changeTempo(in, number(v, "percent") / 100); };
        all << e;
    }
    {
        Effect e;
        e.id = "pitch";
        e.name = QObject::tr("Changer la hauteur");
        e.description = QObject::tr("Transpose sans changer la durée (demi-tons et centièmes).");
        e.category = Category::TimePitch;
        e.params = {num("semitones", QObject::tr("Demi-tons"), -24, 24, 2, 0),
                    num("cents", QObject::tr("Centièmes"), -100, 100, 0, 0)};
        e.presets = {{QObject::tr("Une octave plus haut"), vals({{"semitones", 12.0}, {"cents", 0.0}})},
                     {QObject::tr("Une octave plus bas"), vals({{"semitones", -12.0}, {"cents", 0.0}})},
                     {QObject::tr("Voix « chipmunk »"), vals({{"semitones", 7.0}, {"cents", 0.0}})},
                     {QObject::tr("Voix grave"), vals({{"semitones", -5.0}, {"cents", 0.0}})}};
        e.apply = [](const B &in, const V &v, const C &) {
            return dsp::changePitch(in, number(v, "semitones") + number(v, "cents") / 100);
        };
        all << e;
    }
    {
        Effect e;
        e.id = "truncate";
        e.name = QObject::tr("Tronquer les silences");
        e.description = QObject::tr("Raccourcit automatiquement les blancs trop longs (podcasts, voix off).");
        e.category = Category::TimePitch;
        e.changesLength = true;
        e.params = {num("threshold", QObject::tr("Niveau du silence"), -80, -10, -40, 0, QObject::tr("dB")),
                    num("min", QObject::tr("Durée minimale du silence"), 0.05, 10, 0.5, 2, QObject::tr("s")),
                    num("keep", QObject::tr("Garder"), 0, 5, 0.3, 2, QObject::tr("s"))};
        e.apply = [](const B &in, const V &v, const C &) {
            return dsp::truncateSilence(in, number(v, "threshold"), number(v, "min"), number(v, "keep"));
        };
        all << e;
    }
    {
        Effect e;
        e.id = "repeat";
        e.name = QObject::tr("Répéter");
        e.description = QObject::tr("Ajoute la sélection à la suite d'elle-même (boucles).");
        e.category = Category::TimePitch;
        e.changesLength = true;
        e.params = {num("times", QObject::tr("Nombre de répétitions"), 1, 100, 1, 0)};
        e.apply = [](const B &in, const V &v, const C &) { return dsp::repeat(in, int(number(v, "times"))); };
        all << e;
    }
    {
        Effect e;
        e.id = "reverse";
        e.name = QObject::tr("Inverser (lecture à l'envers)");
        e.description = QObject::tr("Retourne la sélection dans le temps.");
        e.category = Category::TimePitch;
        e.apply = [](const B &in, const V &, const C &) { B b = in; dsp::reverse(b); return b; };
        all << e;
    }

    // ===================== Ambiance et modulation =====================
    {
        Effect e;
        e.id = "reverb";
        e.name = QObject::tr("Réverbération");
        e.description = QObject::tr("Place le son dans une pièce, une salle ou une cathédrale.");
        e.category = Category::Ambience;
        e.params = {num("room", QObject::tr("Taille de la pièce"), 0, 100, 75, 0, QObject::tr("%")),
                    num("damping", QObject::tr("Amortissement des aigus"), 0, 100, 50, 0, QObject::tr("%")),
                    num("predelay", QObject::tr("Pré-délai"), 0, 200, 10, 0, QObject::tr("ms")),
                    num("wet", QObject::tr("Niveau de l'effet"), -40, 6, -8, 1, QObject::tr("dB")),
                    num("dry", QObject::tr("Niveau du son direct"), -40, 6, 0, 1, QObject::tr("dB")),
                    num("width", QObject::tr("Largeur stéréo"), 0, 100, 100, 0, QObject::tr("%"))};
        e.presets = {{QObject::tr("Petite pièce"), vals({{"room", 35.0}, {"damping", 60.0}, {"predelay", 5.0}, {"wet", -14.0}})},
                     {QObject::tr("Studio voix"), vals({{"room", 50.0}, {"damping", 70.0}, {"predelay", 15.0}, {"wet", -16.0}})},
                     {QObject::tr("Salle de concert"), vals({{"room", 80.0}, {"damping", 40.0}, {"predelay", 25.0}, {"wet", -8.0}})},
                     {QObject::tr("Cathédrale"), vals({{"room", 98.0}, {"damping", 20.0}, {"predelay", 40.0}, {"wet", -4.0}})},
                     {QObject::tr("Effet seul (100 % mouillé)"), vals({{"room", 85.0}, {"dry", -40.0}, {"wet", 0.0}})}};
        e.apply = [](const B &in, const V &v, const C &) {
            dsp::Reverb r;
            r.roomSize = number(v, "room") / 100;
            r.damping = number(v, "damping") / 100;
            r.preDelayMs = number(v, "predelay");
            r.wetDb = number(v, "wet");
            r.dryDb = number(v, "dry");
            r.width = number(v, "width") / 100;
            B b = in;
            dsp::reverb(b, r);
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "echo";
        e.name = QObject::tr("Écho");
        e.description = QObject::tr("Répétitions du son qui s'éteignent peu à peu.");
        e.category = Category::Ambience;
        e.params = {num("delay", QObject::tr("Délai"), 10, 3000, 350, 0, QObject::tr("ms")),
                    num("feedback", QObject::tr("Réinjection"), 0, 95, 40, 0, QObject::tr("%")),
                    num("mix", QObject::tr("Niveau de l'écho"), 0, 100, 50, 0, QObject::tr("%"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::echo(b, number(v, "delay"), number(v, "feedback") / 100, number(v, "mix") / 100);
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "chorus";
        e.name = QObject::tr("Chorus");
        e.description = QObject::tr("Épaissit le son en superposant des copies légèrement désaccordées.");
        e.category = Category::Ambience;
        e.params = {num("rate", QObject::tr("Vitesse"), 0.05, 10, 0.8, 2, QObject::tr("Hz")),
                    num("depth", QObject::tr("Profondeur"), 0.1, 20, 3, 1, QObject::tr("ms")),
                    num("mix", QObject::tr("Mélange"), 0, 100, 50, 0, QObject::tr("%"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::chorus(b, number(v, "rate"), number(v, "depth"), number(v, "mix") / 100);
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "phaser";
        e.name = QObject::tr("Phaser");
        e.description = QObject::tr("Balayage tournoyant typique des années 70.");
        e.category = Category::Ambience;
        e.params = {num("rate", QObject::tr("Vitesse"), 0.05, 10, 0.5, 2, QObject::tr("Hz")),
                    num("depth", QObject::tr("Profondeur"), 0, 100, 70, 0, QObject::tr("%")),
                    num("feedback", QObject::tr("Réinjection"), 0, 95, 50, 0, QObject::tr("%")),
                    num("stages", QObject::tr("Étages"), 2, 12, 6, 0),
                    num("mix", QObject::tr("Mélange"), 0, 100, 50, 0, QObject::tr("%"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::phaser(b, number(v, "rate"), number(v, "depth") / 100, number(v, "feedback") / 100,
                        int(number(v, "stages")), number(v, "mix") / 100);
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "tremolo";
        e.name = QObject::tr("Trémolo");
        e.description = QObject::tr("Fait varier le volume en rythme.");
        e.category = Category::Ambience;
        e.params = {num("rate", QObject::tr("Vitesse"), 0.1, 40, 5, 1, QObject::tr("Hz")),
                    num("depth", QObject::tr("Profondeur"), 0, 100, 60, 0, QObject::tr("%"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::tremolo(b, number(v, "rate"), number(v, "depth"));
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "distortion";
        e.name = QObject::tr("Distorsion");
        e.description = QObject::tr("Sature le son : douce, dure, fuzz ou lampe.");
        e.category = Category::Ambience;
        e.params = {choice("type", QObject::tr("Type"), {QObject::tr("Douce (overdrive)"), QObject::tr("Dure (écrêtage)"),
                                                         QObject::tr("Fuzz"), QObject::tr("Lampe (asymétrique)")}),
                    num("drive", QObject::tr("Saturation"), 0, 48, 12, 1, QObject::tr("dB")),
                    num("mix", QObject::tr("Mélange"), 0, 100, 100, 0, QObject::tr("%")),
                    num("output", QObject::tr("Volume de sortie"), -30, 12, -6, 1, QObject::tr("dB"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::distort(b, dsp::Distortion(int(number(v, "type"))), number(v, "drive"), number(v, "mix") / 100,
                         number(v, "output"));
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "bitcrush";
        e.name = QObject::tr("Bitcrusher (lo-fi)");
        e.description = QObject::tr("Réduit la résolution pour un son de console rétro.");
        e.category = Category::Ambience;
        e.params = {num("bits", QObject::tr("Résolution"), 1, 16, 8, 0, QObject::tr("bits")),
                    num("downsample", QObject::tr("Sous-échantillonnage"), 1, 64, 4, 0, QObject::tr("×"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::bitcrush(b, int(number(v, "bits")), int(number(v, "downsample")));
            return b;
        };
        all << e;
    }

    // ===================== Canaux =====================
    {
        Effect e;
        e.id = "invert";
        e.name = QObject::tr("Inverser la polarité");
        e.description = QObject::tr("Retourne la forme d'onde (utile pour corriger un problème de phase).");
        e.category = Category::Channels;
        e.apply = [](const B &in, const V &, const C &) { B b = in; dsp::invert(b); return b; };
        all << e;
    }
    {
        Effect e;
        e.id = "swap";
        e.name = QObject::tr("Échanger gauche et droite");
        e.description = QObject::tr("Intervertit les deux canaux d'une piste stéréo.");
        e.category = Category::Channels;
        e.apply = [](const B &in, const V &, const C &) { B b = in; dsp::swapChannels(b); return b; };
        all << e;
    }
    {
        Effect e;
        e.id = "vocals";
        e.name = QObject::tr("Supprimer la voix (karaoké)");
        e.description = QObject::tr("Retire ce qui est au centre du mixage stéréo dans la bande de la voix.");
        e.category = Category::Channels;
        e.params = {num("low", QObject::tr("Fréquence basse"), 20, 1000, 120, 0, QObject::tr("Hz")),
                    num("high", QObject::tr("Fréquence haute"), 1000, 20000, 9000, 0, QObject::tr("Hz"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            dsp::removeVocals(b, number(v, "low"), number(v, "high"));
            return b;
        };
        all << e;
    }
    {
        Effect e;
        e.id = "stereowidth";
        e.name = QObject::tr("Largeur stéréo");
        e.description = QObject::tr("Élargit ou resserre l'image stéréo (0 % = mono).");
        e.category = Category::Channels;
        e.params = {num("width", QObject::tr("Largeur"), 0, 200, 140, 0, QObject::tr("%"))};
        e.apply = [](const B &in, const V &v, const C &) {
            B b = in;
            if (b.channels() < 2)
                return b;
            const float w = float(number(v, "width") / 100);
            for (size_t i = 0; i < b.ch[0].size(); ++i) {
                const float m = 0.5f * (b.ch[0][i] + b.ch[1][i]);
                const float s = 0.5f * (b.ch[0][i] - b.ch[1][i]) * w;
                b.ch[0][i] = m + s;
                b.ch[1][i] = m - s;
            }
            return b;
        };
        all << e;
    }

    // ===================== Générateurs =====================
    {
        Effect e;
        e.id = "tone";
        e.name = QObject::tr("Tonalité");
        e.description = QObject::tr("Génère un son pur : sinusoïde, carré, dent de scie ou triangle.");
        e.category = Category::Generator;
        e.generator = true;
        e.params = {choice("wave", QObject::tr("Forme d'onde"), waves()),
                    num("freq", QObject::tr("Fréquence"), 1, 20000, 440, 1, QObject::tr("Hz")),
                    num("amp", QObject::tr("Amplitude"), 0, 1, 0.8, 2), durationParam()};
        e.presets = {{QObject::tr("La 440 Hz"), vals({{"wave", 0}, {"freq", 440.0}})},
                     {QObject::tr("Bip de censure (1 kHz)"), vals({{"wave", 0}, {"freq", 1000.0}, {"amp", 0.5}})}};
        e.apply = [](const B &, const V &v, const C &c) {
            return dsp::tone(c.rate, c.channels, generatorFrames(v, c), dsp::Wave(int(number(v, "wave"))),
                             number(v, "freq"), number(v, "amp"));
        };
        all << e;
    }
    {
        Effect e;
        e.id = "chirp";
        e.name = QObject::tr("Balayage (chirp)");
        e.description = QObject::tr("Une tonalité dont la fréquence glisse d'une valeur à une autre.");
        e.category = Category::Generator;
        e.generator = true;
        e.params = {choice("wave", QObject::tr("Forme d'onde"), waves()),
                    num("from", QObject::tr("Fréquence de départ"), 1, 20000, 100, 0, QObject::tr("Hz")),
                    num("to", QObject::tr("Fréquence d'arrivée"), 1, 20000, 4000, 0, QObject::tr("Hz")),
                    num("amp", QObject::tr("Amplitude"), 0, 1, 0.8, 2), durationParam()};
        e.apply = [](const B &, const V &v, const C &c) {
            return dsp::chirp(c.rate, c.channels, generatorFrames(v, c), dsp::Wave(int(number(v, "wave"))),
                              number(v, "from"), number(v, "to"), number(v, "amp"));
        };
        all << e;
    }
    {
        Effect e;
        e.id = "noise";
        e.name = QObject::tr("Bruit");
        e.description = QObject::tr("Bruit blanc, rose ou brun (tests, ambiance, masquage).");
        e.category = Category::Generator;
        e.generator = true;
        e.params = {choice("color", QObject::tr("Couleur"), {QObject::tr("Blanc"), QObject::tr("Rose"), QObject::tr("Brun")}),
                    num("amp", QObject::tr("Amplitude"), 0, 1, 0.5, 2), durationParam()};
        e.apply = [](const B &, const V &v, const C &c) {
            return dsp::noise(c.rate, c.channels, generatorFrames(v, c), dsp::NoiseColor(int(number(v, "color"))),
                              number(v, "amp"), QRandomGenerator::global()->generate());
        };
        all << e;
    }
    {
        Effect e;
        e.id = "dtmf";
        e.name = QObject::tr("Tonalités DTMF");
        e.description = QObject::tr("Les bips d'un clavier de téléphone (0–9, *, #, A–D).");
        e.category = Category::Generator;
        e.generator = true;
        e.params = {text("digits", QObject::tr("Touches"), QStringLiteral("0123456789")),
                    num("tone", QObject::tr("Durée d'une touche"), 0.02, 2, 0.12, 2, QObject::tr("s")),
                    num("gap", QObject::tr("Silence entre les touches"), 0, 2, 0.08, 2, QObject::tr("s")),
                    num("amp", QObject::tr("Amplitude"), 0, 1, 0.8, 2)};
        e.apply = [](const B &, const V &v, const C &c) {
            return dsp::dtmf(c.rate, c.channels, v.value("digits").toString(), number(v, "tone"), number(v, "gap"),
                             number(v, "amp"));
        };
        all << e;
    }
    {
        Effect e;
        e.id = "silence";
        e.name = QObject::tr("Silence");
        e.description = QObject::tr("Insère un blanc à la position du curseur.");
        e.category = Category::Generator;
        e.generator = true;
        e.params = {durationParam()};
        e.apply = [](const B &, const V &v, const C &c) {
            return Buffer::silence(c.rate, c.channels, generatorFrames(v, c));
        };
        all << e;
    }
    return all;
}

} // namespace

QString categoryName(Category c)
{
    switch (c) {
    case Category::Volume:
        return QObject::tr("Volume et fondus");
    case Category::Filters:
        return QObject::tr("Égaliseur et filtres");
    case Category::Dynamics:
        return QObject::tr("Dynamique");
    case Category::Restoration:
        return QObject::tr("Restauration");
    case Category::TimePitch:
        return QObject::tr("Temps et hauteur");
    case Category::Ambience:
        return QObject::tr("Ambiance et modulation");
    case Category::Channels:
        return QObject::tr("Canaux et stéréo");
    case Category::Generator:
        return QObject::tr("Générer");
    }
    return {};
}

const QVector<Effect> &effects()
{
    static const QVector<Effect> all = build();
    return all;
}

const Effect *find(const QString &id)
{
    for (const Effect &e : effects())
        if (e.id == id)
            return &e;
    return nullptr;
}

Values defaults(const Effect &e)
{
    Values v;
    for (const Param &p : e.params) {
        if (p.kind == Param::Text)
            v.insert(p.key, p.defText);
        else if (p.kind == Param::Toggle)
            v.insert(p.key, p.def > 0.5);
        else if (p.kind == Param::Choice)
            v.insert(p.key, int(p.def));
        else
            v.insert(p.key, p.def);
    }
    return v;
}

double number(const Values &v, const QString &key, double fallback)
{
    bool ok = false;
    const double d = v.value(key).toDouble(&ok);
    return ok ? d : fallback;
}

Buffer run(const QString &id, const Buffer &in, const Values &values, const Context &ctx)
{
    const Effect *e = find(id);
    if (!e)
        return in;
    Values v = defaults(*e);
    for (auto it = values.begin(); it != values.end(); ++it)
        v.insert(it.key(), it.value());
    Buffer out = e->apply(in, v, ctx);
    out.rate = in.rate > 0 && !e->generator ? in.rate : ctx.rate;
    return out;
}

} // namespace mt::audio::fx
