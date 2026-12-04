#include "tools/schema/Library.h"

#include <QHash>
#include <QObject>

namespace mt::schema {

// ---------------------------------------------------------------------------
// Signaux
// ---------------------------------------------------------------------------

const QVector<SignalInfo> &signalInfos()
{
    static const QVector<SignalInfo> infos = {
        {Signal::SDI, QStringLiteral("sdi"), QObject::tr("SDI (3G / 12G)"), QColor(0x3B, 0x82, 0xF6), Qt::SolidLine},
        {Signal::HDMI, QStringLiteral("hdmi"), QObject::tr("HDMI"), QColor(0xA8, 0x55, 0xF7), Qt::SolidLine},
        {Signal::Fibre, QStringLiteral("fibre"), QObject::tr("Fibre optique"), QColor(0xF9, 0x73, 0x16), Qt::SolidLine},
        {Signal::IP, QStringLiteral("ip"), QObject::tr("Vidéo IP (NDI, 2110, SRT)"), QColor(0x22, 0xC5, 0x5E), Qt::DashLine},
        {Signal::Ethernet, QStringLiteral("ethernet"), QObject::tr("Ethernet / contrôle IP"), QColor(0x06, 0xB6, 0xD4), Qt::DashLine},
        {Signal::Ref, QStringLiteral("ref"), QObject::tr("Synchro (BB, tri-level, LTC)"), QColor(0xEA, 0xB3, 0x08), Qt::DotLine},
        {Signal::Audio, QStringLiteral("audio"), QObject::tr("Audio analogique"), QColor(0xEF, 0x44, 0x44), Qt::SolidLine},
        {Signal::AES, QStringLiteral("aes"), QObject::tr("Audio numérique (AES, MADI)"), QColor(0xEC, 0x48, 0x99), Qt::SolidLine},
        {Signal::Dante, QStringLiteral("dante"), QObject::tr("Audio IP (Dante, AES67)"), QColor(0xF4, 0x3F, 0x5E), Qt::DashLine},
        {Signal::Control, QStringLiteral("control"), QObject::tr("RS-422, GPIO, tally"), QColor(0x94, 0xA3, 0xB8), Qt::DotLine},
        {Signal::DMX, QStringLiteral("dmx"), QObject::tr("DMX 512"), QColor(0xF5, 0x9E, 0x0B), Qt::SolidLine},
        {Signal::USB, QStringLiteral("usb"), QObject::tr("USB"), QColor(0x64, 0x74, 0x8B), Qt::SolidLine},
        {Signal::Power, QStringLiteral("power"), QObject::tr("Alimentation"), QColor(0xDC, 0x26, 0x26), Qt::DashDotLine},
    };
    return infos;
}

const SignalInfo &signalInfo(Signal s)
{
    const auto &all = signalInfos();
    for (const auto &i : all)
        if (i.signal == s)
            return i;
    return all.first();
}

Signal signalFromId(const QString &id, Signal fallback)
{
    for (const auto &i : signalInfos())
        if (i.id == id)
            return i.signal;
    return fallback;
}

bool signalsCompatible(Signal a, Signal b)
{
    if (a == b)
        return true;
    // Tout ce qui passe par un câble réseau se branche sur un switch.
    auto network = [](Signal s) { return s == Signal::IP || s == Signal::Ethernet || s == Signal::Dante; };
    return network(a) && network(b);
}

// ---------------------------------------------------------------------------
// Construction du catalogue
// ---------------------------------------------------------------------------

namespace {

PortGroup in(const QString &key, const QString &label, Signal s, int count = 1, int max = 0)
{
    return {key, label, s, Dir::In, Side::Left, count, qMax(count, max)};
}

PortGroup out(const QString &key, const QString &label, Signal s, int count = 1, int max = 0)
{
    return {key, label, s, Dir::Out, Side::Right, count, qMax(count, max)};
}

PortGroup io(const QString &key, const QString &label, Signal s, Side side = Side::Right, int count = 1,
             int max = 0)
{
    return {key, label, s, Dir::Bidir, side, count, qMax(count, max)};
}

QColor categoryColor(const QString &cat)
{
    static const QHash<QString, QColor> colors = {
        {QObject::tr("Caméras"), QColor(0x3B, 0x82, 0xF6)},
        {QObject::tr("Caméras PTZ & remotes"), QColor(0x0E, 0xA5, 0xE9)},
        {QObject::tr("Contrôle caméras (RCP)"), QColor(0x38, 0xBD, 0xF8)},
        {QObject::tr("Mélangeurs"), QColor(0x8B, 0x5C, 0xF6)},
        {QObject::tr("Graphisme & playout"), QColor(0xEC, 0x48, 0x99)},
        {QObject::tr("Ralenti & serveurs (EVS)"), QColor(0xF9, 0x73, 0x16)},
        {QObject::tr("Enregistreurs"), QColor(0x10, 0xB9, 0x81)},
        {QObject::tr("Grilles & patchs"), QColor(0x63, 0x66, 0xF1)},
        {QObject::tr("Synchro & distribution"), QColor(0xEA, 0xB3, 0x08)},
        {QObject::tr("Conversion & glue"), QColor(0x14, 0xB8, 0xA6)},
        {QObject::tr("Monitoring"), QColor(0x64, 0x74, 0x8B)},
        {QObject::tr("Audio"), QColor(0xEF, 0x44, 0x44)},
        {QObject::tr("Intercom & tally"), QColor(0xF5, 0x9E, 0x0B)},
        {QObject::tr("Réseau & IP"), QColor(0x22, 0xC5, 0x5E)},
        {QObject::tr("Supervision (Lawo VSM…)"), QColor(0xA8, 0x55, 0xF7)},
        {QObject::tr("Diffusion & transmission"), QColor(0x06, 0xB6, 0xD4)},
        {QObject::tr("Divers"), QColor(0x94, 0xA3, 0xB8)},
        {QObject::tr("Projecteurs traditionnels"), QColor(0xFB, 0xBF, 0x24)},
        {QObject::tr("Projecteurs LED"), QColor(0x34, 0xD3, 0x99)},
        {QObject::tr("Asservis (lyres)"), QColor(0xA7, 0x8B, 0xFA)},
        {QObject::tr("Effets"), QColor(0x60, 0xA5, 0xFA)},
        {QObject::tr("Structures & scène"), QColor(0x94, 0xA3, 0xB8)},
        {QObject::tr("Contrôle lumière"), QColor(0xF4, 0x72, 0xB6)},
    };
    return colors.value(cat, QColor(0x94, 0xA3, 0xB8));
}

struct Builder
{
    QVector<Template> list;

    Template &dev(const QString &id, const QString &name, const QString &maker, const QString &cat,
                  const QString &shortName, const QString &desc, QVector<PortGroup> ports, int width = 190,
                  Mode mode = Mode::Video)
    {
        Template t;
        t.id = id;
        t.name = name;
        t.maker = maker;
        t.category = cat;
        t.mode = mode;
        t.kind = Kind::Device;
        t.color = categoryColor(cat);
        t.description = desc;
        t.shortName = shortName;
        t.width = width;
        t.ports = std::move(ports);
        list.push_back(t);
        return list.last();
    }

    Template &fix(const QString &id, const QString &name, const QString &maker, const QString &cat, Symbol symbol,
                  int power, int dmx, const QString &shortName, const QString &desc)
    {
        Template t;
        t.id = id;
        t.name = name;
        t.maker = maker;
        t.category = cat;
        t.mode = Mode::Lighting;
        t.kind = Kind::Fixture;
        t.symbol = symbol;
        t.color = categoryColor(cat);
        t.power = power;
        t.dmxChannels = dmx;
        t.shortName = shortName;
        t.description = desc;
        list.push_back(t);
        return list.last();
    }

    Template &structure(const QString &id, const QString &name, Symbol symbol, double lengthM, double depthM,
                        const QString &shortName, const QString &desc)
    {
        Template t;
        t.id = id;
        t.name = name;
        t.category = QObject::tr("Structures & scène");
        t.mode = Mode::Lighting;
        t.kind = Kind::Structure;
        t.symbol = symbol;
        t.color = categoryColor(t.category);
        t.lengthM = lengthM;
        t.depthM = depthM;
        t.shortName = shortName;
        t.description = desc;
        list.push_back(t);
        return list.last();
    }
};

QVector<Template> buildLibrary()
{
    Builder b;
    const QString cam = QObject::tr("Caméras");
    const QString ptz = QObject::tr("Caméras PTZ & remotes");
    const QString rcp = QObject::tr("Contrôle caméras (RCP)");
    const QString mix = QObject::tr("Mélangeurs");
    const QString gfx = QObject::tr("Graphisme & playout");
    const QString evs = QObject::tr("Ralenti & serveurs (EVS)");
    const QString rec = QObject::tr("Enregistreurs");
    const QString rte = QObject::tr("Grilles & patchs");
    const QString syn = QObject::tr("Synchro & distribution");
    const QString cnv = QObject::tr("Conversion & glue");
    const QString mon = QObject::tr("Monitoring");
    const QString aud = QObject::tr("Audio");
    const QString icm = QObject::tr("Intercom & tally");
    const QString net = QObject::tr("Réseau & IP");
    const QString vsm = QObject::tr("Supervision (Lawo VSM…)");
    const QString dif = QObject::tr("Diffusion & transmission");
    const QString div = QObject::tr("Divers");

    const auto ref = [] { return in(QStringLiteral("ref"), QStringLiteral("REF IN"), Signal::Ref); };
    const auto lan = [](const QString &label = QStringLiteral("LAN")) {
        return io(QStringLiteral("lan"), label, Signal::Ethernet);
    };
    const auto rs422 = [](const QString &label = QStringLiteral("RS-422")) {
        return io(QStringLiteral("rs422"), label, Signal::Control);
    };

    // --- Caméras --------------------------------------------------------------------------
    b.dev(QStringLiteral("sony_hdc3500"), QStringLiteral("HDC-3500"), QStringLiteral("Sony"), cam,
          QStringLiteral("CAM"), QObject::tr("Caméra de plateau 4K HDR, reliée à sa CCU par fibre SMPTE."),
          {in(QStringLiteral("prompt"), QObject::tr("Prompteur IN"), Signal::SDI),
           io(QStringLiteral("smpte"), QObject::tr("Fibre SMPTE"), Signal::Fibre)});
    b.dev(QStringLiteral("sony_hdcu3500"), QStringLiteral("HDCU-3500 (CCU)"), QStringLiteral("Sony"), cam,
          QStringLiteral("CCU"), QObject::tr("Unité de contrôle caméra : fibre caméra, sorties SDI, retours et RCP."),
          {io(QStringLiteral("smpte"), QObject::tr("Fibre caméra"), Signal::Fibre, Side::Left), ref(),
           in(QStringLiteral("ret"), QObject::tr("Retour %1"), Signal::SDI, 2, 4),
           in(QStringLiteral("prompt"), QObject::tr("Prompteur IN"), Signal::SDI),
           out(QStringLiteral("sdi"), QStringLiteral("SDI OUT %1"), Signal::SDI, 4, 6),
           io(QStringLiteral("rcp"), QObject::tr("RCP / LAN"), Signal::Ethernet),
           io(QStringLiteral("intercom"), QObject::tr("Intercom"), Signal::Audio)});
    b.dev(QStringLiteral("grass_ldx100"), QStringLiteral("LDX 100 + XCU"), QStringLiteral("Grass Valley"), cam,
          QStringLiteral("CAM"), QObject::tr("Caméra native IP / fibre avec sa base XCU."),
          {ref(), in(QStringLiteral("ret"), QObject::tr("Retour %1"), Signal::SDI, 2, 4),
           out(QStringLiteral("sdi"), QStringLiteral("SDI OUT %1"), Signal::SDI, 3, 6),
           io(QStringLiteral("ip"), QObject::tr("2110 / IP"), Signal::IP), lan(QObject::tr("LAN (OCP)"))});
    b.dev(QStringLiteral("bmd_ursa_broadcast"), QStringLiteral("URSA Broadcast G2"), QStringLiteral("Blackmagic Design"),
          cam, QStringLiteral("CAM"), QObject::tr("Caméra broadcast 6K avec retour programme et contrôle par le SDI."),
          {in(QStringLiteral("ret"), QObject::tr("Retour PGM"), Signal::SDI), ref(),
           in(QStringLiteral("xlr"), QObject::tr("Micro %1"), Signal::Audio, 2),
           out(QStringLiteral("sdi"), QStringLiteral("12G-SDI OUT"), Signal::SDI),
           out(QStringLiteral("sdi3g"), QStringLiteral("3G-SDI OUT"), Signal::SDI)});
    b.dev(QStringLiteral("bmd_studio_4k_pro"), QStringLiteral("Studio Camera 4K Pro G2"),
          QStringLiteral("Blackmagic Design"), cam, QStringLiteral("CAM"),
          QObject::tr("Caméra de studio avec tally, intercom et retour par le SDI."),
          {in(QStringLiteral("ret"), QObject::tr("Retour PGM"), Signal::SDI),
           in(QStringLiteral("xlr"), QObject::tr("Micro %1"), Signal::Audio, 2),
           out(QStringLiteral("sdi"), QStringLiteral("12G-SDI OUT"), Signal::SDI),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI), lan(QObject::tr("Ethernet (IP)"))});
    b.dev(QStringLiteral("sony_pxw_z750"), QStringLiteral("PXW-Z750"), QStringLiteral("Sony"), cam, QStringLiteral("ENG"),
          QObject::tr("Caméscope d'épaule 4K pour l'ENG et le direct."),
          {ref(), in(QStringLiteral("xlr"), QObject::tr("Audio %1"), Signal::Audio, 2),
           out(QStringLiteral("sdi"), QStringLiteral("SDI OUT %1"), Signal::SDI, 2), lan()});
    b.dev(QStringLiteral("prompter"), QObject::tr("Prompteur"), QStringLiteral("Autoscript"), cam, QStringLiteral("PROMPT"),
          QObject::tr("Écran de prompteur monté sur la caméra."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN"), Signal::SDI), lan()}, 160);

    // --- PTZ et remotes ---------------------------------------------------------------------
    b.dev(QStringLiteral("pana_ue150"), QStringLiteral("AW-UE150"), QStringLiteral("Panasonic"), ptz,
          QStringLiteral("PTZ"), QObject::tr("Caméra PTZ 4K 60p : 12G-SDI, HDMI, NDI / SRT, genlock."),
          {ref(), out(QStringLiteral("sdi12"), QStringLiteral("12G-SDI OUT"), Signal::SDI),
           out(QStringLiteral("sdi3"), QStringLiteral("3G-SDI OUT"), Signal::SDI),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI),
           io(QStringLiteral("ip"), QObject::tr("LAN (NDI, contrôle)"), Signal::IP),
           io(QStringLiteral("serial"), QStringLiteral("RS-422"), Signal::Control)});
    b.dev(QStringLiteral("pana_ue100"), QStringLiteral("AW-UE100"), QStringLiteral("Panasonic"), ptz,
          QStringLiteral("PTZ"), QObject::tr("Caméra PTZ 4K, NDI et SRT."),
          {ref(), out(QStringLiteral("sdi"), QStringLiteral("12G-SDI OUT"), Signal::SDI),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI),
           io(QStringLiteral("ip"), QObject::tr("LAN (NDI, contrôle)"), Signal::IP)});
    b.dev(QStringLiteral("sony_brc_x1000"), QStringLiteral("BRC-X1000"), QStringLiteral("Sony"), ptz, QStringLiteral("PTZ"),
          QObject::tr("Caméra PTZ 4K pour le broadcast."),
          {ref(), out(QStringLiteral("sdi"), QStringLiteral("SDI OUT"), Signal::SDI),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI), lan(QObject::tr("LAN (VISCA IP)")),
           rs422(QStringLiteral("RS-422 VISCA"))});
    b.dev(QStringLiteral("sony_fr7"), QStringLiteral("FR7"), QStringLiteral("Sony"), ptz, QStringLiteral("PTZ"),
          QObject::tr("Caméra cinéma plein format à tourelle PTZ, objectifs interchangeables."),
          {ref(), out(QStringLiteral("sdi"), QStringLiteral("12G-SDI OUT %1"), Signal::SDI, 2),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI), lan()});
    b.dev(QStringLiteral("canon_crn500"), QStringLiteral("CR-N500"), QStringLiteral("Canon"), ptz, QStringLiteral("PTZ"),
          QObject::tr("Caméra PTZ 4K, NDI|HX, contrôle XC et IP."),
          {ref(), out(QStringLiteral("sdi"), QStringLiteral("SDI OUT"), Signal::SDI),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI),
           io(QStringLiteral("ip"), QObject::tr("LAN (NDI, contrôle)"), Signal::IP)});
    b.dev(QStringLiteral("birddog_p400"), QStringLiteral("P400"), QStringLiteral("BirdDog"), ptz, QStringLiteral("PTZ"),
          QObject::tr("Caméra PTZ 4K NDI à pleine bande passante."),
          {ref(), out(QStringLiteral("sdi"), QStringLiteral("SDI OUT"), Signal::SDI),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI),
           io(QStringLiteral("ip"), QObject::tr("NDI (PoE++)"), Signal::IP)});
    b.dev(QStringLiteral("pana_rp150"), QStringLiteral("AW-RP150"), QStringLiteral("Panasonic"), ptz,
          QStringLiteral("REMOTE"), QObject::tr("Pupitre de télécommande PTZ (joystick, jusqu'à 200 caméras en IP)."),
          {lan(QObject::tr("LAN (caméras)")), io(QStringLiteral("serial"), QObject::tr("Série %1"), Signal::Control,
                                                Side::Right, 1, 5),
           in(QStringLiteral("tally"), QObject::tr("Tally / GPI"), Signal::Control),
           in(QStringLiteral("sdi"), QObject::tr("Retour SDI"), Signal::SDI)});
    b.dev(QStringLiteral("pana_rp60"), QStringLiteral("AW-RP60"), QStringLiteral("Panasonic"), ptz,
          QStringLiteral("REMOTE"), QObject::tr("Pupitre PTZ compact."),
          {lan(QObject::tr("LAN (caméras)")), in(QStringLiteral("tally"), QObject::tr("Tally / GPI"), Signal::Control)},
          170);
    b.dev(QStringLiteral("sony_rm_ip500"), QStringLiteral("RM-IP500"), QStringLiteral("Sony"), ptz,
          QStringLiteral("REMOTE"), QObject::tr("Télécommande IP pour 100 caméras PTZ Sony."),
          {lan(QObject::tr("LAN (caméras)")), rs422()}, 170);
    b.dev(QStringLiteral("canon_rc_ip100"), QStringLiteral("RC-IP100"), QStringLiteral("Canon"), ptz,
          QStringLiteral("REMOTE"), QObject::tr("Télécommande IP / série pour PTZ Canon."),
          {lan(QObject::tr("LAN (caméras)")), rs422(QObject::tr("Série XC")),
           in(QStringLiteral("sdi"), QObject::tr("Retour SDI"), Signal::SDI)}, 170);
    b.dev(QStringLiteral("skaarhoj_ptz"), QStringLiteral("PTZ Extreme"), QStringLiteral("SKAARHOJ"), ptz,
          QStringLiteral("REMOTE"), QObject::tr("Panneau de contrôle PTZ multi-marques."),
          {lan(QObject::tr("LAN (caméras)"))}, 170);

    // --- Contrôle caméras -------------------------------------------------------------------
    b.dev(QStringLiteral("sony_rcp1500"), QStringLiteral("RCP-1500"), QStringLiteral("Sony"), rcp, QStringLiteral("RCP"),
          QObject::tr("Panneau de contrôle à distance (iris, noir, couleurs) pour caméras de plateau."),
          {io(QStringLiteral("rcp"), QObject::tr("CCU / LAN"), Signal::Ethernet)}, 160);
    b.dev(QStringLiteral("sony_rcp3500"), QStringLiteral("RCP-3500"), QStringLiteral("Sony"), rcp, QStringLiteral("RCP"),
          QObject::tr("Panneau de contrôle caméra avec écran tactile."),
          {io(QStringLiteral("rcp"), QObject::tr("CCU / LAN"), Signal::Ethernet)}, 160);
    b.dev(QStringLiteral("sony_msu1500"), QStringLiteral("MSU-1500"), QStringLiteral("Sony"), rcp, QStringLiteral("MSU"),
          QObject::tr("Unité de réglage maître : pilote tous les réglages caméras."),
          {lan()}, 160);
    b.dev(QStringLiteral("sony_cna2"), QStringLiteral("CNA-2"), QStringLiteral("Sony"), rcp, QStringLiteral("CNA"),
          QObject::tr("Adaptateur réseau caméras : relie RCP, MSU et CCU sur un même réseau."),
          {io(QStringLiteral("cam"), QObject::tr("CCU %1"), Signal::Ethernet, Side::Left, 6, 12),
           io(QStringLiteral("rcp"), QObject::tr("RCP %1"), Signal::Ethernet, Side::Right, 6, 12)});

    // --- Mélangeurs -------------------------------------------------------------------------
    b.dev(QStringLiteral("sony_xvs6000"), QStringLiteral("XVS-6000"), QStringLiteral("Sony"), mix, QStringLiteral("MÉLANGEUR"),
          QObject::tr("Mélangeur de production 4K / IP, jusqu'à 5 M/E."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 20, 80), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 12, 48),
           io(QStringLiteral("panel"), QObject::tr("LAN panneau ICP"), Signal::Ethernet),
           io(QStringLiteral("lan"), QObject::tr("LAN contrôle"), Signal::Ethernet),
           io(QStringLiteral("editor"), QObject::tr("RS-422 éditeur %1"), Signal::Control, Side::Right, 2, 8),
           out(QStringLiteral("gpi"), QObject::tr("GPI / tally"), Signal::Control)},
          220);
    b.dev(QStringLiteral("sony_icpx7000"), QStringLiteral("ICP-X7000"), QStringLiteral("Sony"), mix, QStringLiteral("PUPITRE"),
          QObject::tr("Pupitre de commande du XVS (jusqu'à 4 M/E)."),
          {io(QStringLiteral("lan"), QObject::tr("LAN (mélangeur)"), Signal::Ethernet)}, 170);
    b.dev(QStringLiteral("ross_carbonite"), QStringLiteral("Carbonite Black"), QStringLiteral("Ross Video"), mix,
          QStringLiteral("MÉLANGEUR"), QObject::tr("Mélangeur de production 3 M/E avec MiniME et multiviewers."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 16, 36), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 8, 20),
           io(QStringLiteral("panel"), QObject::tr("LAN panneau"), Signal::Ethernet),
           io(QStringLiteral("lan"), QObject::tr("LAN (DashBoard)"), Signal::Ethernet),
           io(QStringLiteral("rs422"), QObject::tr("RS-422 %1"), Signal::Control, Side::Right, 1, 4),
           out(QStringLiteral("gpi"), QObject::tr("GPI / tally"), Signal::Control)},
          210);
    b.dev(QStringLiteral("ross_carbonite_panel"), QObject::tr("Panneau Carbonite 3S"), QStringLiteral("Ross Video"), mix,
          QStringLiteral("PUPITRE"), QObject::tr("Pupitre du Carbonite."),
          {io(QStringLiteral("lan"), QObject::tr("LAN (châssis)"), Signal::Ethernet)}, 170);
    b.dev(QStringLiteral("ross_graphite"), QStringLiteral("Graphite"), QStringLiteral("Ross Video"), mix,
          QStringLiteral("GRAPHITE"),
          QObject::tr("Système de production tout-en-un : mélangeur Carbonite, XPression, audio et serveur de clips."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 12, 16), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 6, 8),
           io(QStringLiteral("aes"), QStringLiteral("AES / MADI"), Signal::AES),
           io(QStringLiteral("lan"), QObject::tr("LAN (panneau, DashBoard)"), Signal::Ethernet)},
          210);
    b.dev(QStringLiteral("bmd_constellation"), QStringLiteral("ATEM 4 M/E Constellation 4K"),
          QStringLiteral("Blackmagic Design"), mix, QStringLiteral("ATEM"),
          QObject::tr("Mélangeur 4 M/E, 40 entrées 12G-SDI, 24 sorties, multiviewers."),
          {in(QStringLiteral("in"), QStringLiteral("12G-SDI IN %1"), Signal::SDI, 16, 40), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 8, 24),
           io(QStringLiteral("madi"), QStringLiteral("MADI"), Signal::AES), lan(QObject::tr("Ethernet (panneau)"))},
          220);
    b.dev(QStringLiteral("bmd_tvs_hd8"), QStringLiteral("ATEM Television Studio HD8 ISO"),
          QStringLiteral("Blackmagic Design"), mix, QStringLiteral("ATEM"),
          QObject::tr("Mélangeur 8 entrées avec enregistrement ISO et talkback."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 8), ref(),
           in(QStringLiteral("xlr"), QObject::tr("Audio %1"), Signal::Audio, 2),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 4, 10),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI Multiview"), Signal::HDMI), lan()},
          220);
    b.dev(QStringLiteral("bmd_mini_extreme"), QStringLiteral("ATEM Mini Extreme ISO"), QStringLiteral("Blackmagic Design"),
          mix, QStringLiteral("ATEM"), QObject::tr("Mélangeur HDMI 8 entrées avec diffusion et enregistrement."),
          {in(QStringLiteral("in"), QStringLiteral("HDMI IN %1"), Signal::HDMI, 8),
           in(QStringLiteral("mic"), QObject::tr("Micro %1"), Signal::Audio, 2),
           out(QStringLiteral("out"), QStringLiteral("HDMI OUT %1"), Signal::HDMI, 2),
           io(QStringLiteral("usb"), QStringLiteral("USB-C (webcam, disque)"), Signal::USB),
           io(QStringLiteral("lan"), QObject::tr("Ethernet (stream)"), Signal::Ethernet)},
          200);
    b.dev(QStringLiteral("vmix"), QObject::tr("vMix (PC de production)"), QStringLiteral("StudioCoast"), mix,
          QStringLiteral("VMIX"), QObject::tr("Mélangeur logiciel : entrées DeckLink, NDI, SRT, multiview, diffusion."),
          {in(QStringLiteral("in"), QObject::tr("SDI IN %1 (DeckLink)"), Signal::SDI, 4, 16),
           in(QStringLiteral("hdmi_in"), QObject::tr("HDMI IN %1"), Signal::HDMI, 0, 4),
           in(QStringLiteral("audio"), QObject::tr("Audio IN %1"), Signal::Audio, 0, 8),
           out(QStringLiteral("out"), QObject::tr("SDI OUT %1 (DeckLink)"), Signal::SDI, 2, 8),
           out(QStringLiteral("mv"), QObject::tr("HDMI Multiview %1"), Signal::HDMI, 1, 3),
           io(QStringLiteral("ndi"), QObject::tr("NDI / SRT"), Signal::IP),
           io(QStringLiteral("usb"), QObject::tr("USB (Stream Deck, panneau)"), Signal::USB)},
          220);
    b.dev(QStringLiteral("gv_kayenne"), QStringLiteral("K-Frame / Kayenne"), QStringLiteral("Grass Valley"), mix,
          QStringLiteral("MÉLANGEUR"), QObject::tr("Mélangeur de production haut de gamme, châssis K-Frame."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 24, 192), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 12, 96),
           io(QStringLiteral("lan"), QObject::tr("LAN (panneau)"), Signal::Ethernet),
           io(QStringLiteral("editor"), QObject::tr("RS-422 %1"), Signal::Control, Side::Right, 2, 8)},
          220);

    // --- Graphisme & playout ----------------------------------------------------------------
    b.dev(QStringLiteral("ross_xpression"), QStringLiteral("XPression"), QStringLiteral("Ross Video"), gfx,
          QStringLiteral("GFX"), QObject::tr("Moteur de graphisme temps réel : habillage, scores, synthés (fill + key)."),
          {in(QStringLiteral("live"), QObject::tr("Entrée live %1"), Signal::SDI, 1, 4), ref(),
           out(QStringLiteral("fill"), QStringLiteral("FILL %1"), Signal::SDI, 2, 4),
           out(QStringLiteral("key"), QStringLiteral("KEY %1"), Signal::SDI, 2, 4),
           io(QStringLiteral("lan"), QObject::tr("LAN (DataLinq)"), Signal::Ethernet),
           io(QStringLiteral("gpi"), QStringLiteral("GPI"), Signal::Control)});
    b.dev(QStringLiteral("vizrt_engine"), QStringLiteral("Viz Engine"), QStringLiteral("Vizrt"), gfx, QStringLiteral("GFX"),
          QObject::tr("Moteur de rendu graphique et de plateau virtuel."),
          {in(QStringLiteral("live"), QObject::tr("Entrée live %1"), Signal::SDI, 2, 4), ref(),
           out(QStringLiteral("fill"), QStringLiteral("FILL %1"), Signal::SDI, 1, 4),
           out(QStringLiteral("key"), QStringLiteral("KEY %1"), Signal::SDI, 1, 4),
           io(QStringLiteral("ndi"), QStringLiteral("NDI / 2110"), Signal::IP), lan()});
    b.dev(QStringLiteral("casparcg"), QObject::tr("Serveur CasparCG"), QStringLiteral("SVT (open source)"), gfx,
          QStringLiteral("CASPAR"), QObject::tr("Serveur de playout et d'habillage open source."),
          {ref(), out(QStringLiteral("fill"), QStringLiteral("FILL %1"), Signal::SDI, 1, 4),
           out(QStringLiteral("key"), QStringLiteral("KEY %1"), Signal::SDI, 1, 4),
           io(QStringLiteral("ndi"), QStringLiteral("NDI"), Signal::IP), lan(QObject::tr("LAN (AMCP)"))});
    b.dev(QStringLiteral("playout_pc"), QObject::tr("Playout / lecteur de clips"), QStringLiteral("Generic"), gfx,
          QStringLiteral("PLAYOUT"), QObject::tr("Ordinateur de lecture de clips et de jingles."),
          {ref(), out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 2, 8),
           out(QStringLiteral("audio"), QObject::tr("Audio %1"), Signal::Audio, 0, 8), lan()});

    // --- EVS --------------------------------------------------------------------------------
    b.dev(QStringLiteral("evs_xtvia"), QStringLiteral("XT-VIA"), QStringLiteral("EVS"), evs, QStringLiteral("EVS"),
          QObject::tr("Serveur de production live : enregistrement multicanal, ralentis et replays."),
          {in(QStringLiteral("rec"), QObject::tr("REC %1"), Signal::SDI, 6, 16), ref(),
           in(QStringLiteral("ltc"), QStringLiteral("LTC IN"), Signal::Ref),
           in(QStringLiteral("aes"), QObject::tr("AES IN %1"), Signal::AES, 0, 8),
           out(QStringLiteral("play"), QObject::tr("PLAY %1"), Signal::SDI, 4, 16),
           out(QStringLiteral("mv"), QObject::tr("Multiviewer"), Signal::SDI),
           io(QStringLiteral("xnet"), QStringLiteral("XNet-VIA"), Signal::Ethernet),
           io(QStringLiteral("gbe"), QObject::tr("Gigabit (IPDirector)"), Signal::Ethernet),
           io(QStringLiteral("rs422"), QObject::tr("RS-422 remote %1"), Signal::Control, Side::Right, 2, 6),
           io(QStringLiteral("gpio"), QStringLiteral("GPIO"), Signal::Control)},
          210);
    b.dev(QStringLiteral("evs_xsvia"), QStringLiteral("XS-VIA"), QStringLiteral("EVS"), evs, QStringLiteral("EVS"),
          QObject::tr("Serveur de studio : ingest, playout et montage rapide."),
          {in(QStringLiteral("rec"), QObject::tr("REC %1"), Signal::SDI, 4, 12), ref(),
           out(QStringLiteral("play"), QObject::tr("PLAY %1"), Signal::SDI, 4, 12),
           io(QStringLiteral("xnet"), QStringLiteral("XNet-VIA"), Signal::Ethernet),
           io(QStringLiteral("rs422"), QObject::tr("RS-422 %1"), Signal::Control, Side::Right, 2, 6)},
          200);
    b.dev(QStringLiteral("evs_lsm_remote"), QStringLiteral("LSM-VIA Remote"), QStringLiteral("EVS"), evs,
          QStringLiteral("LSM"), QObject::tr("Télécommande de ralenti (T-bar, jog) pour les serveurs XT."),
          {io(QStringLiteral("rs422"), QObject::tr("RS-422 serveur"), Signal::Control, Side::Left),
           io(QStringLiteral("lan"), QObject::tr("LAN"), Signal::Ethernet, Side::Left),
           out(QStringLiteral("touch"), QObject::tr("Écran tactile"), Signal::HDMI)},
          170);
    b.dev(QStringLiteral("evs_ipdirector"), QStringLiteral("IPDirector"), QStringLiteral("EVS"), evs, QStringLiteral("IPD"),
          QObject::tr("Poste de gestion des médias : log, playlists, clips."),
          {io(QStringLiteral("lan"), QObject::tr("LAN (XNet, Gigabit)"), Signal::Ethernet, Side::Left),
           out(QStringLiteral("screen"), QObject::tr("Écran %1"), Signal::HDMI, 2)},
          170);
    b.dev(QStringLiteral("evs_xfile3"), QStringLiteral("XFile3"), QStringLiteral("EVS"), evs, QStringLiteral("XFILE"),
          QObject::tr("Archivage et transfert de fichiers depuis les serveurs XT."),
          {io(QStringLiteral("gbe"), QObject::tr("Gigabit %1"), Signal::Ethernet, Side::Left, 2)}, 170);
    b.dev(QStringLiteral("evs_xeebra"), QStringLiteral("Xeebra"), QStringLiteral("EVS"), evs, QStringLiteral("VAR"),
          QObject::tr("Système d'arbitrage vidéo multi-angles (VAR)."),
          {in(QStringLiteral("in"), QObject::tr("Caméra %1"), Signal::SDI, 4, 12), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 2, 4),
           out(QStringLiteral("touch"), QObject::tr("Écran tactile"), Signal::HDMI), lan()});
    b.dev(QStringLiteral("evs_xhub"), QStringLiteral("XHub-VIA"), QStringLiteral("EVS"), evs, QStringLiteral("XHUB"),
          QObject::tr("Switch réseau XNet-VIA qui partage les médias entre serveurs."),
          {io(QStringLiteral("a"), QStringLiteral("A%1"), Signal::Ethernet, Side::Left, 6, 12),
           io(QStringLiteral("b"), QStringLiteral("B%1"), Signal::Ethernet, Side::Right, 6, 12)});
    b.dev(QStringLiteral("evs_cerebrum"), QStringLiteral("Cerebrum"), QStringLiteral("EVS"), evs, QStringLiteral("CEREBRUM"),
          QObject::tr("Système de contrôle et de supervision broadcast (grilles, mélangeurs, tally)."),
          {io(QStringLiteral("lan"), QObject::tr("LAN %1"), Signal::Ethernet, Side::Right, 2)}, 170);
    b.dev(QStringLiteral("evs_neuron"), QStringLiteral("Neuron"), QStringLiteral("EVS"), evs, QStringLiteral("NEURON"),
          QObject::tr("Traitement de signal : conversion, frame sync, passerelle SDI ↔ IP."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 4, 16), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 4, 16),
           io(QStringLiteral("ip"), QStringLiteral("2110 / IP"), Signal::IP), lan()});

    // --- Enregistreurs ----------------------------------------------------------------------
    b.dev(QStringLiteral("bmd_hyperdeck_mini"), QStringLiteral("HyperDeck Studio Mini"), QStringLiteral("Blackmagic Design"),
          rec, QStringLiteral("HYPERDECK"),
          QObject::tr("Enregistreur / lecteur compact sur cartes SD, contrôle RS-422 et Ethernet."),
          {in(QStringLiteral("sdi"), QStringLiteral("6G-SDI IN"), Signal::SDI), ref(),
           out(QStringLiteral("out"), QStringLiteral("6G-SDI OUT %1"), Signal::SDI, 2),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI), rs422(), lan()});
    b.dev(QStringLiteral("bmd_hyperdeck_hdplus"), QStringLiteral("HyperDeck Studio HD Plus"),
          QStringLiteral("Blackmagic Design"), rec, QStringLiteral("HYPERDECK"),
          QObject::tr("Enregistreur / lecteur HD avec entrée HDMI."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN"), Signal::SDI),
           in(QStringLiteral("hdmi_in"), QStringLiteral("HDMI IN"), Signal::HDMI), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT"), Signal::SDI),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI), rs422(), lan()});
    b.dev(QStringLiteral("bmd_hyperdeck_4kpro"), QStringLiteral("HyperDeck Studio 4K Pro"),
          QStringLiteral("Blackmagic Design"), rec, QStringLiteral("HYPERDECK"),
          QObject::tr("Enregistreur 4K, 12G-SDI, deux cartes SD et disque USB."),
          {in(QStringLiteral("sdi"), QStringLiteral("12G-SDI IN"), Signal::SDI),
           in(QStringLiteral("hdmi_in"), QStringLiteral("HDMI IN"), Signal::HDMI), ref(),
           in(QStringLiteral("xlr"), QObject::tr("Audio %1"), Signal::Audio, 2),
           out(QStringLiteral("out"), QStringLiteral("12G-SDI OUT %1"), Signal::SDI, 2),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI), rs422(), lan()});
    b.dev(QStringLiteral("aja_kipro_ultra"), QStringLiteral("Ki Pro Ultra 12G"), QStringLiteral("AJA"), rec,
          QStringLiteral("KIPRO"), QObject::tr("Enregistreur 4 canaux ProRes / DNx."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN %1"), Signal::SDI, 4), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 4),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI), lan()});
    b.dev(QStringLiteral("atomos_shogun"), QStringLiteral("Shogun Connect"), QStringLiteral("Atomos"), rec,
          QStringLiteral("REC"), QObject::tr("Moniteur-enregistreur 7\" SDI / HDMI."),
          {in(QStringLiteral("sdi"), QStringLiteral("12G-SDI IN"), Signal::SDI),
           in(QStringLiteral("hdmi"), QStringLiteral("HDMI IN"), Signal::HDMI),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT"), Signal::SDI),
           out(QStringLiteral("hdmi_out"), QStringLiteral("HDMI OUT"), Signal::HDMI)},
          170);

    // --- Grilles et patchs ------------------------------------------------------------------
    b.dev(QStringLiteral("bmd_videohub_40"), QStringLiteral("Smart Videohub 40×40 12G"), QStringLiteral("Blackmagic Design"),
          rte, QStringLiteral("GRILLE"), QObject::tr("Grille vidéo 40 entrées × 40 sorties 12G-SDI."),
          {in(QStringLiteral("in"), QStringLiteral("IN %1"), Signal::SDI, 40, 40), ref(),
           out(QStringLiteral("out"), QStringLiteral("OUT %1"), Signal::SDI, 40, 40), lan()},
          200);
    b.dev(QStringLiteral("bmd_videohub_20"), QStringLiteral("Smart Videohub 20×20 12G"), QStringLiteral("Blackmagic Design"),
          rte, QStringLiteral("GRILLE"), QObject::tr("Grille vidéo 20 × 20 12G-SDI."),
          {in(QStringLiteral("in"), QStringLiteral("IN %1"), Signal::SDI, 20, 20), ref(),
           out(QStringLiteral("out"), QStringLiteral("OUT %1"), Signal::SDI, 20, 20), lan()},
          200);
    b.dev(QStringLiteral("bmd_videohub_12"), QStringLiteral("Videohub 12×12 12G"), QStringLiteral("Blackmagic Design"), rte,
          QStringLiteral("GRILLE"), QObject::tr("Petite grille 12 × 12 12G-SDI."),
          {in(QStringLiteral("in"), QStringLiteral("IN %1"), Signal::SDI, 12, 12), ref(),
           out(QStringLiteral("out"), QStringLiteral("OUT %1"), Signal::SDI, 12, 12), lan()},
          190);
    b.dev(QStringLiteral("ross_ultrix"), QStringLiteral("Ultrix"), QStringLiteral("Ross Video"), rte,
          QStringLiteral("GRILLE"), QObject::tr("Plateforme de routage modulaire (jusqu'à 144 × 144 en 1RU-5RU)."),
          {in(QStringLiteral("in"), QStringLiteral("IN %1"), Signal::SDI, 32, 144), ref(),
           out(QStringLiteral("out"), QStringLiteral("OUT %1"), Signal::SDI, 32, 144),
           io(QStringLiteral("ip"), QStringLiteral("2110 / IP"), Signal::IP), lan()},
          200);
    b.dev(QStringLiteral("router_generic"), QObject::tr("Grille vidéo (générique)"), QStringLiteral("Generic"), rte,
          QStringLiteral("GRILLE"), QObject::tr("Grille SDI à nombre d'entrées et de sorties réglable."),
          {in(QStringLiteral("in"), QStringLiteral("IN %1"), Signal::SDI, 16, 288), ref(),
           out(QStringLiteral("out"), QStringLiteral("OUT %1"), Signal::SDI, 16, 288), lan()},
          190);
    b.dev(QStringLiteral("bmd_videohub_ctrl"), QStringLiteral("Videohub Smart Control Pro"),
          QStringLiteral("Blackmagic Design"), rte, QStringLiteral("CTRL"),
          QObject::tr("Panneau de commutation de la grille."), {lan()}, 170);
    b.dev(QStringLiteral("patch_video"), QObject::tr("Patch vidéo à coupure"), QStringLiteral("Canare / ADC"), rte,
          QStringLiteral("PATCH"),
          QObject::tr("Jackfield normalisé : chaque entrée ressort sur la sortie de même numéro tant qu'aucun "
                      "cordon n'est inséré (coupure)."),
          {in(QStringLiteral("in"), QObject::tr("Arrière %1"), Signal::SDI, 12, 48),
           out(QStringLiteral("out"), QObject::tr("Normal %1"), Signal::SDI, 12, 48)},
          180);
    b.dev(QStringLiteral("patch_audio"), QObject::tr("Patch audio à coupure (bantam)"), QStringLiteral("Neutrik / ADC"),
          rte, QStringLiteral("PATCH"), QObject::tr("Jackfield audio normalisé (TT / bantam)."),
          {in(QStringLiteral("in"), QObject::tr("Arrière %1"), Signal::Audio, 12, 96),
           out(QStringLiteral("out"), QObject::tr("Normal %1"), Signal::Audio, 12, 96)},
          180);
    b.dev(QStringLiteral("patch_fibre"), QObject::tr("Tiroir optique (patch fibre)"), QStringLiteral("Generic"), rte,
          QStringLiteral("FIBRE"), QObject::tr("Panneau de raccordement fibre (LC / SMPTE)."),
          {io(QStringLiteral("rear"), QObject::tr("Arrière %1"), Signal::Fibre, Side::Left, 6, 24),
           io(QStringLiteral("front"), QObject::tr("Avant %1"), Signal::Fibre, Side::Right, 6, 24)},
          180);
    b.dev(QStringLiteral("patch_rj45"), QObject::tr("Panneau de brassage RJ45"), QStringLiteral("Generic"), rte,
          QStringLiteral("BRASSAGE"), QObject::tr("Panneau de brassage réseau."),
          {io(QStringLiteral("rear"), QObject::tr("Arrière %1"), Signal::Ethernet, Side::Left, 8, 48),
           io(QStringLiteral("front"), QObject::tr("Avant %1"), Signal::Ethernet, Side::Right, 8, 48)},
          180);

    // --- Synchro & distribution -------------------------------------------------------------
    b.dev(QStringLiteral("tek_spg8000a"), QStringLiteral("SPG8000A"), QStringLiteral("Telestream / Tektronix"), syn,
          QStringLiteral("SYNC"),
          QObject::tr("Générateur de synchro maître : black burst, tri-level, LTC, PTP, verrouillage GPS."),
          {in(QStringLiteral("gps"), QObject::tr("Antenne GPS"), Signal::Ref),
           in(QStringLiteral("genlock"), QObject::tr("Genlock IN"), Signal::Ref),
           out(QStringLiteral("bb"), QStringLiteral("BB %1"), Signal::Ref, 2, 4),
           out(QStringLiteral("tri"), QStringLiteral("Tri-level %1"), Signal::Ref, 3, 6),
           out(QStringLiteral("ltc"), QStringLiteral("LTC OUT"), Signal::Ref),
           io(QStringLiteral("ptp"), QStringLiteral("PTP"), Signal::IP), lan()},
          200);
    b.dev(QStringLiteral("evertz_5601"), QStringLiteral("5601MSC"), QStringLiteral("Evertz"), syn, QStringLiteral("SYNC"),
          QObject::tr("Horloge maître et générateur de synchro."),
          {in(QStringLiteral("gps"), QObject::tr("Antenne GPS"), Signal::Ref),
           out(QStringLiteral("ref"), QStringLiteral("REF %1"), Signal::Ref, 4, 8),
           out(QStringLiteral("ltc"), QStringLiteral("LTC OUT"), Signal::Ref),
           io(QStringLiteral("ptp"), QStringLiteral("PTP / NTP"), Signal::IP)});
    b.dev(QStringLiteral("frame_sync"), QObject::tr("Synchroniseur d'images (frame sync)"), QStringLiteral("AJA FS-HDR"), syn,
          QStringLiteral("FS"), QObject::tr("Resynchronise une source externe sur la synchro de la régie."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 1, 4), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 2, 4), lan()});
    b.dev(QStringLiteral("da_ref"), QObject::tr("Distributeur de synchro 1→8"), QStringLiteral("Generic"), syn,
          QStringLiteral("DA REF"), QObject::tr("Distribue la référence vers les appareils."),
          {in(QStringLiteral("in"), QStringLiteral("REF IN"), Signal::Ref),
           out(QStringLiteral("out"), QStringLiteral("REF %1"), Signal::Ref, 8, 16)},
          170);
    b.dev(QStringLiteral("da_sdi"), QObject::tr("Distributeur SDI 1→8"), QStringLiteral("Blackmagic Design"), syn,
          QStringLiteral("DA SDI"), QObject::tr("Mini Converter SDI Distribution : une entrée, huit sorties reclockées."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN"), Signal::SDI),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 8, 8)},
          170);
    b.dev(QStringLiteral("changeover"), QObject::tr("Commutateur de secours"), QStringLiteral("Generic"), syn,
          QStringLiteral("SECOURS"), QObject::tr("Bascule automatique principal / secours en cas de perte du signal."),
          {in(QStringLiteral("main"), QObject::tr("Principal"), Signal::SDI),
           in(QStringLiteral("backup"), QObject::tr("Secours"), Signal::SDI), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 2)},
          180);

    // --- Conversion & glue ------------------------------------------------------------------
    b.dev(QStringLiteral("ross_opengear"), QObject::tr("openGear OG3 (châssis de glue)"), QStringLiteral("Ross Video"), cnv,
          QStringLiteral("GLUE"),
          QObject::tr("Châssis 2RU pour 20 cartes de traitement (« glue ») : convertisseurs, DA, frame syncs, "
                      "embedders."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 8, 40),
           in(QStringLiteral("ref"), QStringLiteral("REF %1"), Signal::Ref, 2),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 8, 40),
           io(QStringLiteral("lan"), QObject::tr("LAN (DashBoard)"), Signal::Ethernet)},
          200);
    b.dev(QStringLiteral("ross_udc"), QObject::tr("Carte UDC-8625A (conversion)"), QStringLiteral("Ross Video"), cnv,
          QStringLiteral("UDC"), QObject::tr("Carte openGear de conversion montante / descendante et de cadence."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN"), Signal::SDI), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 2, 4)},
          180);
    b.dev(QStringLiteral("bmd_sdi_hdmi"), QStringLiteral("Micro Converter SDI→HDMI"), QStringLiteral("Blackmagic Design"),
          cnv, QStringLiteral("CONV"), QObject::tr("Convertit un signal SDI en HDMI (avec bouclage SDI)."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN"), Signal::SDI),
           out(QStringLiteral("loop"), QStringLiteral("SDI LOOP"), Signal::SDI),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI)},
          180);
    b.dev(QStringLiteral("bmd_hdmi_sdi"), QStringLiteral("Micro Converter HDMI→SDI"), QStringLiteral("Blackmagic Design"),
          cnv, QStringLiteral("CONV"), QObject::tr("Convertit un signal HDMI en SDI."),
          {in(QStringLiteral("in"), QStringLiteral("HDMI IN"), Signal::HDMI),
           out(QStringLiteral("sdi"), QStringLiteral("SDI OUT"), Signal::SDI),
           out(QStringLiteral("loop"), QStringLiteral("HDMI LOOP"), Signal::HDMI)},
          180);
    b.dev(QStringLiteral("bmd_fiber"), QStringLiteral("Mini Converter Optical Fiber 12G"),
          QStringLiteral("Blackmagic Design"), cnv, QStringLiteral("FIBRE"),
          QObject::tr("Transporte le SDI sur fibre (émission et réception)."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN"), Signal::SDI),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 2),
           io(QStringLiteral("fibre"), QStringLiteral("Fibre LC"), Signal::Fibre)},
          200);
    b.dev(QStringLiteral("bmd_teranex"), QStringLiteral("Teranex AV"), QStringLiteral("Blackmagic Design"), cnv,
          QStringLiteral("CONV"), QObject::tr("Conversion de formats et de cadences, frame sync."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN"), Signal::SDI),
           in(QStringLiteral("hdmi"), QStringLiteral("HDMI IN"), Signal::HDMI), ref(),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 2),
           out(QStringLiteral("hdmi_out"), QStringLiteral("HDMI OUT"), Signal::HDMI), lan()});
    b.dev(QStringLiteral("embedder"), QObject::tr("Embedder audio"), QStringLiteral("Blackmagic Design"), cnv,
          QStringLiteral("EMB"), QObject::tr("Insère de l'audio analogique ou AES dans le SDI."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN"), Signal::SDI),
           in(QStringLiteral("aes"), QObject::tr("AES IN %1"), Signal::AES, 2, 4),
           in(QStringLiteral("ana"), QObject::tr("Audio IN %1"), Signal::Audio, 2, 4),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT"), Signal::SDI)});
    b.dev(QStringLiteral("deembedder"), QObject::tr("Désembedder audio"), QStringLiteral("Blackmagic Design"), cnv,
          QStringLiteral("DEMB"), QObject::tr("Extrait l'audio du SDI en AES ou en analogique."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN"), Signal::SDI),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT"), Signal::SDI),
           out(QStringLiteral("aes"), QObject::tr("AES OUT %1"), Signal::AES, 2, 4),
           out(QStringLiteral("ana"), QObject::tr("Audio OUT %1"), Signal::Audio, 2, 4)});
    b.dev(QStringLiteral("ndi_encoder"), QObject::tr("Encodeur NDI (SDI → NDI)"), QStringLiteral("Kiloview / BirdDog"),
          cnv, QStringLiteral("NDI"), QObject::tr("Transforme une source SDI ou HDMI en flux NDI."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN"), Signal::SDI),
           in(QStringLiteral("hdmi"), QStringLiteral("HDMI IN"), Signal::HDMI, 0, 1),
           out(QStringLiteral("loop"), QStringLiteral("SDI LOOP"), Signal::SDI),
           io(QStringLiteral("ndi"), QStringLiteral("NDI"), Signal::IP)});
    b.dev(QStringLiteral("ndi_decoder"), QObject::tr("Décodeur NDI (NDI → SDI)"), QStringLiteral("Kiloview / BirdDog"),
          cnv, QStringLiteral("NDI"), QObject::tr("Sort un flux NDI en SDI et HDMI."),
          {io(QStringLiteral("ndi"), QStringLiteral("NDI"), Signal::IP, Side::Left),
           out(QStringLiteral("sdi"), QStringLiteral("SDI OUT"), Signal::SDI),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI)});
    b.dev(QStringLiteral("bmd_2110"), QStringLiteral("2110 IP Converter"), QStringLiteral("Blackmagic Design"), cnv,
          QStringLiteral("2110"), QObject::tr("Passerelle SDI ↔ SMPTE 2110."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN %1"), Signal::SDI, 1, 4),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 1, 4),
           io(QStringLiteral("ip"), QStringLiteral("2110 (10G)"), Signal::IP)});

    // --- Monitoring -------------------------------------------------------------------------
    b.dev(QStringLiteral("sony_pvm"), QStringLiteral("PVM-X2400"), QStringLiteral("Sony"), mon, QStringLiteral("MONITEUR"),
          QObject::tr("Moniteur de contrôle 24\" 4K HDR."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN %1"), Signal::SDI, 2, 4),
           in(QStringLiteral("hdmi"), QStringLiteral("HDMI IN"), Signal::HDMI),
           out(QStringLiteral("loop"), QStringLiteral("SDI LOOP"), Signal::SDI, 0, 1), lan()},
          180);
    b.dev(QStringLiteral("tv_55"), QObject::tr("Écran 55\" (multiview)"), QStringLiteral("Generic"), mon,
          QStringLiteral("ÉCRAN"), QObject::tr("Grand écran de régie pour les multiviews."),
          {in(QStringLiteral("hdmi"), QStringLiteral("HDMI IN %1"), Signal::HDMI, 1, 4),
           in(QStringLiteral("sdi"), QStringLiteral("SDI IN"), Signal::SDI, 0, 2)},
          170);
    b.dev(QStringLiteral("bmd_multiview16"), QStringLiteral("MultiView 16"), QStringLiteral("Blackmagic Design"), mon,
          QStringLiteral("MV"), QObject::tr("Multiviewer 16 sources SDI."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 16, 16),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT"), Signal::SDI),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI), lan()},
          180);
    b.dev(QStringLiteral("tag_mcm"), QObject::tr("Multiviewer IP (TAG MCS)"), QStringLiteral("TAG Video Systems"), mon,
          QStringLiteral("MV"), QObject::tr("Multiviewer logiciel SDI / IP avec analyse et alarmes."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 8, 64),
           io(QStringLiteral("ip"), QObject::tr("IP (2110, NDI, SRT)"), Signal::IP),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT %1"), Signal::HDMI, 2, 4),
           out(QStringLiteral("sdi"), QStringLiteral("SDI OUT %1"), Signal::SDI, 0, 4)});
    b.dev(QStringLiteral("leader_lv5600"), QStringLiteral("LV5600"), QStringLiteral("Leader"), mon, QStringLiteral("SCOPE"),
          QObject::tr("Moniteur de forme d'onde / vecteurscope."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN %1"), Signal::SDI, 2, 4), ref(),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT"), Signal::HDMI), lan()},
          180);
    b.dev(QStringLiteral("tsl_pam"), QStringLiteral("PAM2-IP"), QStringLiteral("TSL"), mon, QStringLiteral("PAM"),
          QObject::tr("Moniteur audio de contrôle (SDI, AES, Dante)."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN"), Signal::SDI),
           in(QStringLiteral("aes"), QStringLiteral("AES IN"), Signal::AES),
           io(QStringLiteral("dante"), QStringLiteral("Dante"), Signal::Dante),
           out(QStringLiteral("out"), QObject::tr("Sortie casque / ligne"), Signal::Audio)},
          180);

    // --- Audio ------------------------------------------------------------------------------
    b.dev(QStringLiteral("mixer_12fx"), QStringLiteral("Mixer 12FX"), QStringLiteral("Allen & Heath (ZED-12FX)"), aud,
          QStringLiteral("MIX"),
          QObject::tr("Console de mixage analogique 12 voies avec effets intégrés et interface USB."),
          {in(QStringLiteral("mic"), QObject::tr("Micro %1"), Signal::Audio, 6),
           in(QStringLiteral("st"), QObject::tr("Stéréo %1"), Signal::Audio, 3),
           out(QStringLiteral("mainl"), QStringLiteral("Main L"), Signal::Audio),
           out(QStringLiteral("mainr"), QStringLiteral("Main R"), Signal::Audio),
           out(QStringLiteral("aux"), QStringLiteral("Aux %1"), Signal::Audio, 2),
           out(QStringLiteral("mon"), QObject::tr("Monitor / casque"), Signal::Audio),
           io(QStringLiteral("usb"), QStringLiteral("USB"), Signal::USB)});
    b.dev(QStringLiteral("soundcraft_notepad12fx"), QStringLiteral("Notepad-12FX"), QStringLiteral("Soundcraft"), aud,
          QStringLiteral("MIX"), QObject::tr("Console compacte 12 entrées avec effets Lexicon et USB."),
          {in(QStringLiteral("mic"), QObject::tr("Micro %1"), Signal::Audio, 4),
           in(QStringLiteral("st"), QObject::tr("Stéréo %1"), Signal::Audio, 4),
           out(QStringLiteral("mainl"), QStringLiteral("Main L"), Signal::Audio),
           out(QStringLiteral("mainr"), QStringLiteral("Main R"), Signal::Audio),
           out(QStringLiteral("aux"), QStringLiteral("Aux %1"), Signal::Audio, 2),
           io(QStringLiteral("usb"), QStringLiteral("USB"), Signal::USB)});
    b.dev(QStringLiteral("yamaha_mg12xu"), QStringLiteral("MG12XU"), QStringLiteral("Yamaha"), aud, QStringLiteral("MIX"),
          QObject::tr("Console 12 entrées avec effets SPX et USB."),
          {in(QStringLiteral("mic"), QObject::tr("Micro %1"), Signal::Audio, 6),
           in(QStringLiteral("st"), QObject::tr("Stéréo %1"), Signal::Audio, 3),
           out(QStringLiteral("mainl"), QStringLiteral("Stereo L"), Signal::Audio),
           out(QStringLiteral("mainr"), QStringLiteral("Stereo R"), Signal::Audio),
           out(QStringLiteral("aux"), QStringLiteral("Aux %1"), Signal::Audio, 2),
           io(QStringLiteral("usb"), QStringLiteral("USB"), Signal::USB)});
    b.dev(QStringLiteral("yamaha_ql1"), QStringLiteral("QL1"), QStringLiteral("Yamaha"), aud, QStringLiteral("CONSOLE"),
          QObject::tr("Console numérique 32 voies avec Dante intégré."),
          {in(QStringLiteral("in"), QObject::tr("Entrée %1"), Signal::Audio, 16, 32),
           in(QStringLiteral("aes_in"), QStringLiteral("AES IN"), Signal::AES, 0, 1),
           out(QStringLiteral("out"), QObject::tr("Sortie %1"), Signal::Audio, 8, 16),
           out(QStringLiteral("aes"), QStringLiteral("AES OUT"), Signal::AES),
           io(QStringLiteral("dante"), QObject::tr("Dante %1"), Signal::Dante, Side::Right, 2), lan()});
    b.dev(QStringLiteral("lawo_mc236"), QStringLiteral("mc²36"), QStringLiteral("Lawo"), aud, QStringLiteral("CONSOLE"),
          QObject::tr("Console audio broadcast IP (Ravenna / AES67, MADI)."),
          {in(QStringLiteral("in"), QObject::tr("Micro %1"), Signal::Audio, 8, 64), ref(),
           out(QStringLiteral("out"), QObject::tr("Sortie %1"), Signal::Audio, 8, 64),
           io(QStringLiteral("madi"), QStringLiteral("MADI %1"), Signal::AES, Side::Right, 1, 4),
           io(QStringLiteral("ravenna"), QStringLiteral("Ravenna / AES67"), Signal::Dante),
           io(QStringLiteral("sdi"), QObject::tr("SDI (de-/embed)"), Signal::SDI)},
          200);
    b.dev(QStringLiteral("yamaha_rio1608"), QStringLiteral("Rio1608-D2"), QStringLiteral("Yamaha"), aud,
          QStringLiteral("STAGEBOX"), QObject::tr("Stagebox Dante 16 entrées / 8 sorties."),
          {in(QStringLiteral("in"), QObject::tr("Entrée %1"), Signal::Audio, 16, 16),
           out(QStringLiteral("out"), QObject::tr("Sortie %1"), Signal::Audio, 8, 8),
           io(QStringLiteral("dante"), QObject::tr("Dante %1"), Signal::Dante, Side::Right, 2)});
    b.dev(QStringLiteral("shure_ulxd4q"), QStringLiteral("ULXD4Q"), QStringLiteral("Shure"), aud, QStringLiteral("HF"),
          QObject::tr("Récepteur HF numérique 4 canaux."),
          {out(QStringLiteral("out"), QObject::tr("Sortie %1"), Signal::Audio, 4),
           io(QStringLiteral("dante"), QStringLiteral("Dante"), Signal::Dante)},
          170);
    b.dev(QStringLiteral("mic"), QObject::tr("Micro"), QStringLiteral("Generic"), aud, QStringLiteral("MIC"),
          QObject::tr("Microphone (filaire)."), {out(QStringLiteral("out"), QStringLiteral("XLR"), Signal::Audio)}, 130);
    b.dev(QStringLiteral("speakers"), QObject::tr("Enceintes de contrôle"), QStringLiteral("Genelec"), aud,
          QStringLiteral("ÉCOUTE"), QObject::tr("Paire d'enceintes actives."),
          {in(QStringLiteral("in"), QStringLiteral("IN %1"), Signal::Audio, 2)}, 160);
    b.dev(QStringLiteral("audio_pc"), QObject::tr("Lecteur de sons (QLab)"), QStringLiteral("Generic"), aud,
          QStringLiteral("SONS"), QObject::tr("Ordinateur de diffusion de sons et de jingles."),
          {out(QStringLiteral("out"), QObject::tr("Sortie %1"), Signal::Audio, 2, 16),
           io(QStringLiteral("dante"), QStringLiteral("Dante"), Signal::Dante),
           io(QStringLiteral("usb"), QStringLiteral("USB"), Signal::USB)},
          170);

    // --- Intercom & tally -------------------------------------------------------------------
    b.dev(QStringLiteral("riedel_artist"), QStringLiteral("Artist"), QStringLiteral("Riedel"), icm, QStringLiteral("INTERCOM"),
          QObject::tr("Matrice d'intercom numérique."),
          {io(QStringLiteral("port"), QObject::tr("Port %1"), Signal::Audio, Side::Left, 8, 64),
           io(QStringLiteral("aes67"), QStringLiteral("AES67"), Signal::Dante), lan()},
          190);
    b.dev(QStringLiteral("riedel_bolero"), QStringLiteral("Bolero (antenne)"), QStringLiteral("Riedel"), icm,
          QStringLiteral("BOLERO"), QObject::tr("Antenne d'intercom sans fil DECT."),
          {io(QStringLiteral("lan"), QStringLiteral("AES67 / PoE"), Signal::Dante, Side::Left)}, 160);
    b.dev(QStringLiteral("riedel_panel"), QObject::tr("Poste d'intercom (SmartPanel)"), QStringLiteral("Riedel"), icm,
          QStringLiteral("POSTE"), QObject::tr("Poste d'ordre de régie."),
          {io(QStringLiteral("lan"), QStringLiteral("AES67"), Signal::Dante, Side::Left)}, 170);
    b.dev(QStringLiteral("clearcom_arcadia"), QStringLiteral("Arcadia"), QStringLiteral("Clear-Com"), icm,
          QStringLiteral("INTERCOM"), QObject::tr("Plateforme d'intercom IP (FreeSpeak, partyline)."),
          {io(QStringLiteral("pl"), QObject::tr("Partyline %1"), Signal::Audio, Side::Left, 2, 4),
           io(QStringLiteral("lan"), QObject::tr("LAN %1"), Signal::Ethernet, Side::Right, 2)});
    b.dev(QStringLiteral("tsl_tally"), QObject::tr("Interface tally TSL"), QStringLiteral("TSL"), icm,
          QStringLiteral("TALLY"), QObject::tr("Distribue le tally du mélangeur aux caméras et aux UMD."),
          {in(QStringLiteral("gpi"), QObject::tr("GPI %1"), Signal::Control, 8, 32),
           out(QStringLiteral("tally"), QObject::tr("Tally %1"), Signal::Control, 8, 32), lan()});
    b.dev(QStringLiteral("bmd_gpi_tally"), QStringLiteral("GPI and Tally Interface"), QStringLiteral("Blackmagic Design"),
          icm, QStringLiteral("TALLY"), QObject::tr("Extrait le tally de l'ATEM pour 8 caméras."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN"), Signal::SDI),
           out(QStringLiteral("loop"), QStringLiteral("SDI LOOP"), Signal::SDI),
           out(QStringLiteral("tally"), QObject::tr("Tally %1"), Signal::Control, 8, 8), lan()});
    b.dev(QStringLiteral("tally_light"), QObject::tr("Lampe de tally / UMD"), QStringLiteral("Generic"), icm,
          QStringLiteral("TALLY"), QObject::tr("Voyant rouge / vert ou afficheur sous moniteur."),
          {in(QStringLiteral("in"), QStringLiteral("Tally"), Signal::Control)}, 150);

    // --- Réseau & IP ------------------------------------------------------------------------
    b.dev(QStringLiteral("switch24"), QObject::tr("Switch réseau 24 ports"), QStringLiteral("Netgear M4250"), net,
          QStringLiteral("SWITCH"), QObject::tr("Switch AV over IP (NDI, Dante, contrôle) avec PoE."),
          {io(QStringLiteral("a"), QStringLiteral("A%1"), Signal::Ethernet, Side::Left, 8, 12),
           io(QStringLiteral("b"), QStringLiteral("B%1"), Signal::Ethernet, Side::Right, 8, 12)},
          180);
    b.dev(QStringLiteral("arista_media"), QObject::tr("Switch média 2110"), QStringLiteral("Arista"), net,
          QStringLiteral("SWITCH"), QObject::tr("Cœur de réseau média SMPTE 2110 / PTP."),
          {io(QStringLiteral("a"), QObject::tr("Port A%1"), Signal::IP, Side::Left, 8, 32),
           io(QStringLiteral("b"), QObject::tr("Port B%1"), Signal::IP, Side::Right, 8, 32)},
          180);
    b.dev(QStringLiteral("firewall"), QObject::tr("Routeur / pare-feu"), QStringLiteral("Generic"), net,
          QStringLiteral("ROUTEUR"), QObject::tr("Accès Internet de la régie."),
          {io(QStringLiteral("wan"), QStringLiteral("WAN"), Signal::Ethernet, Side::Left),
           io(QStringLiteral("lan"), QObject::tr("LAN %1"), Signal::Ethernet, Side::Right, 2, 8)},
          170);
    b.dev(QStringLiteral("nas"), QObject::tr("Stockage partagé (NAS)"), QStringLiteral("Generic"), net, QStringLiteral("NAS"),
          QObject::tr("Stockage des médias et des projets."),
          {io(QStringLiteral("lan"), QObject::tr("10 GbE %1"), Signal::Ethernet, Side::Left, 2)}, 170);

    // --- Supervision (Lawo VSM) et contrôle -------------------------------------------------
    b.dev(QStringLiteral("lawo_vsm_server"), QStringLiteral("VSM Server"), QStringLiteral("Lawo"), vsm,
          QStringLiteral("VSM"),
          QObject::tr("Système de contrôle broadcast : pilote grilles, mélangeurs, multiviewers et tally."),
          {io(QStringLiteral("lan"), QStringLiteral("LAN %1"), Signal::Ethernet, Side::Right, 2, 4)}, 180);
    b.dev(QStringLiteral("lawo_vsm_panel"), QObject::tr("Panneau VSM (vsmLBP)"), QStringLiteral("Lawo"), vsm,
          QStringLiteral("PANNEAU"), QObject::tr("Panneau matériel à touches LCD du VSM."),
          {io(QStringLiteral("lan"), QStringLiteral("LAN"), Signal::Ethernet, Side::Left)}, 170);
    b.dev(QStringLiteral("lawo_vsm_gadget"), QStringLiteral("VSM GadgetServer"), QStringLiteral("Lawo"), vsm,
          QStringLiteral("GADGET"), QObject::tr("Passerelle de protocoles du VSM (série, GPIO, IP)."),
          {io(QStringLiteral("lan"), QStringLiteral("LAN %1"), Signal::Ethernet, Side::Left, 2),
           io(QStringLiteral("serial"), QObject::tr("Série %1"), Signal::Control, Side::Right, 2, 8),
           io(QStringLiteral("gpio"), QStringLiteral("GPIO"), Signal::Control)});
    b.dev(QStringLiteral("lawo_vsm_studio"), QStringLiteral("VSM Studio (poste)"), QStringLiteral("Lawo"), vsm,
          QStringLiteral("VSM"), QObject::tr("Poste opérateur VSM (écran tactile)."),
          {io(QStringLiteral("lan"), QStringLiteral("LAN"), Signal::Ethernet, Side::Left),
           out(QStringLiteral("screen"), QObject::tr("Écran"), Signal::HDMI)},
          170);
    b.dev(QStringLiteral("companion"), QStringLiteral("Bitfocus Companion"), QStringLiteral("Bitfocus"), vsm,
          QStringLiteral("COMPANION"), QObject::tr("Ordinateur de contrôle universel (Stream Deck, raccourcis)."),
          {io(QStringLiteral("lan"), QStringLiteral("LAN"), Signal::Ethernet),
           io(QStringLiteral("usb"), QObject::tr("USB %1"), Signal::USB, Side::Left, 1, 4)},
          170);
    b.dev(QStringLiteral("streamdeck"), QStringLiteral("Stream Deck XL"), QStringLiteral("Elgato"), vsm,
          QStringLiteral("DECK"), QObject::tr("Clavier de raccourcis à touches LCD."),
          {io(QStringLiteral("usb"), QStringLiteral("USB"), Signal::USB)}, 150);
    b.dev(QStringLiteral("ross_dashboard"), QObject::tr("Poste DashBoard"), QStringLiteral("Ross Video"), vsm,
          QStringLiteral("DASHBOARD"), QObject::tr("Interface de contrôle des équipements openGear et Ross."),
          {io(QStringLiteral("lan"), QStringLiteral("LAN"), Signal::Ethernet)}, 160);

    // --- Diffusion & transmission -----------------------------------------------------------
    b.dev(QStringLiteral("bmd_web_presenter"), QStringLiteral("Web Presenter 4K"), QStringLiteral("Blackmagic Design"),
          dif, QStringLiteral("STREAM"), QObject::tr("Encodeur de diffusion (YouTube, Twitch, SRT)."),
          {in(QStringLiteral("sdi"), QStringLiteral("12G-SDI IN"), Signal::SDI),
           out(QStringLiteral("loop"), QStringLiteral("SDI LOOP"), Signal::SDI),
           io(QStringLiteral("ip"), QObject::tr("Ethernet (RTMP / SRT)"), Signal::IP),
           io(QStringLiteral("usb"), QStringLiteral("USB (webcam)"), Signal::USB)});
    b.dev(QStringLiteral("liveu_lu800"), QStringLiteral("LU800"), QStringLiteral("LiveU"), dif, QStringLiteral("LIVEU"),
          QObject::tr("Transmetteur cellulaire 5G multi-caméras."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN %1"), Signal::SDI, 1, 4),
           in(QStringLiteral("hdmi"), QStringLiteral("HDMI IN"), Signal::HDMI, 0, 1),
           out(QStringLiteral("ret"), QObject::tr("Retour SDI"), Signal::SDI),
           io(QStringLiteral("ip"), QObject::tr("5G / IP"), Signal::IP)});
    b.dev(QStringLiteral("haivision_makito"), QStringLiteral("Makito X4"), QStringLiteral("Haivision"), dif,
          QStringLiteral("SRT"), QObject::tr("Encodeur / décodeur de contribution SRT."),
          {in(QStringLiteral("sdi"), QStringLiteral("SDI IN %1"), Signal::SDI, 1, 4),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 0, 4),
           io(QStringLiteral("ip"), QObject::tr("SRT / IP"), Signal::IP)});
    b.dev(QStringLiteral("sat_uplink"), QObject::tr("Car satellite / liaison"), QStringLiteral("Generic"), dif,
          QStringLiteral("SNG"), QObject::tr("Départ de la régie vers la diffusion."),
          {in(QStringLiteral("sdi"), QObject::tr("PGM %1"), Signal::SDI, 2, 4),
           in(QStringLiteral("aes"), QStringLiteral("AES"), Signal::AES, 0, 2), ref()},
          170);

    // --- Divers -----------------------------------------------------------------------------
    b.dev(QStringLiteral("generic_video"), QObject::tr("Appareil vidéo (générique)"), QStringLiteral("Generic"), div,
          QStringLiteral("APPAREIL"), QObject::tr("Boîtier à ports réglables pour tout ce qui manque à la bibliothèque."),
          {in(QStringLiteral("in"), QStringLiteral("SDI IN %1"), Signal::SDI, 2, 64),
           in(QStringLiteral("hdmi_in"), QStringLiteral("HDMI IN %1"), Signal::HDMI, 0, 16),
           in(QStringLiteral("ref"), QStringLiteral("REF IN"), Signal::Ref, 0, 1),
           out(QStringLiteral("out"), QStringLiteral("SDI OUT %1"), Signal::SDI, 2, 64),
           out(QStringLiteral("hdmi"), QStringLiteral("HDMI OUT %1"), Signal::HDMI, 0, 16),
           io(QStringLiteral("lan"), QStringLiteral("LAN %1"), Signal::Ethernet, Side::Right, 0, 8)});
    b.dev(QStringLiteral("generic_audio"), QObject::tr("Appareil audio (générique)"), QStringLiteral("Generic"), div,
          QStringLiteral("APPAREIL"), QObject::tr("Boîtier audio à ports réglables."),
          {in(QStringLiteral("in"), QObject::tr("Entrée %1"), Signal::Audio, 2, 64),
           in(QStringLiteral("aes_in"), QStringLiteral("AES IN %1"), Signal::AES, 0, 16),
           out(QStringLiteral("out"), QObject::tr("Sortie %1"), Signal::Audio, 2, 64),
           out(QStringLiteral("aes"), QStringLiteral("AES OUT %1"), Signal::AES, 0, 16),
           io(QStringLiteral("dante"), QStringLiteral("Dante %1"), Signal::Dante, Side::Right, 0, 2)});
    b.dev(QStringLiteral("workstation"), QObject::tr("Poste de travail (PC)"), QStringLiteral("Generic"), div,
          QStringLiteral("PC"), QObject::tr("Ordinateur de régie."),
          {out(QStringLiteral("hdmi"), QObject::tr("Écran %1"), Signal::HDMI, 2, 4), lan(),
           io(QStringLiteral("usb"), QObject::tr("USB %1"), Signal::USB, Side::Left, 0, 4)},
          170);

    // =======================================================================================
    // Plan de feu
    // =======================================================================================
    const QString trad = QObject::tr("Projecteurs traditionnels");
    const QString led = QObject::tr("Projecteurs LED");
    const QString mov = QObject::tr("Asservis (lyres)");
    const QString fx = QObject::tr("Effets");
    const QString ctl = QObject::tr("Contrôle lumière");

    b.fix(QStringLiteral("pc_1k"), QStringLiteral("PC 1 kW"), QStringLiteral("Robert Juliat 310 HPC"), trad, Symbol::PC, 1000,
          1, QStringLiteral("PC"), QObject::tr("Plan-convexe 1 kW, faisceau doux à bord net."));
    b.fix(QStringLiteral("pc_2k"), QStringLiteral("PC 2 kW"), QStringLiteral("Robert Juliat 329 HPC"), trad, Symbol::PC, 2000,
          1, QStringLiteral("PC"), QObject::tr("Plan-convexe 2 kW."));
    b.fix(QStringLiteral("fresnel_1k"), QStringLiteral("Fresnel 1 kW"), QStringLiteral("ARRI 1000"), trad, Symbol::Fresnel,
          1000, 1, QStringLiteral("FR"), QObject::tr("Fresnel 1 kW, lumière douce et homogène."));
    b.fix(QStringLiteral("fresnel_2k"), QStringLiteral("Fresnel 2 kW"), QStringLiteral("ARRI T2"), trad, Symbol::Fresnel,
          2000, 1, QStringLiteral("FR"), QObject::tr("Fresnel 2 kW pour le studio et le théâtre."));
    b.fix(QStringLiteral("decoupe_614"), QObject::tr("Découpe 614 SX"), QStringLiteral("Robert Juliat"), trad, Symbol::Profile,
          1000, 1, QStringLiteral("DEC"), QObject::tr("Découpe 1 kW 16-35° à couteaux."));
    b.fix(QStringLiteral("decoupe_s4"), QObject::tr("Découpe Source Four 750 W"), QStringLiteral("ETC"), trad,
          Symbol::Profile, 750, 1, QStringLiteral("DEC"), QObject::tr("Découpe 750 W, optique 26° ou 36°."));
    b.fix(QStringLiteral("par64"), QStringLiteral("PAR 64 (CP62)"), QStringLiteral("Generic"), trad, Symbol::Par, 1000, 1,
          QStringLiteral("PAR"), QObject::tr("PAR 64 1 kW, lampe CP62 (medium)."));
    b.fix(QStringLiteral("cyclo_1k"), QObject::tr("Horiziode / cycliode 1 kW"), QStringLiteral("ADB ACP"), trad,
          Symbol::Cyclo, 1000, 1, QStringLiteral("CYC"), QObject::tr("Éclairage asymétrique pour cyclo et toile de fond."));
    b.fix(QStringLiteral("followspot"), QObject::tr("Poursuite 1200 W"), QStringLiteral("Robert Juliat Topaze"), trad,
          Symbol::FollowSpot, 1200, 0, QStringLiteral("POURS"), QObject::tr("Poursuite HMI manipulée par un opérateur."));
    b.fix(QStringLiteral("sunstrip"), QObject::tr("Sunstrip (rampe 10 lampes)"), QStringLiteral("Showtec"), trad,
          Symbol::Sunstrip, 750, 10, QStringLiteral("SUN"), QObject::tr("Rampe de 10 lampes au tungstène pilotables."));

    b.fix(QStringLiteral("par_led"), QObject::tr("PAR LED RGBW"), QStringLiteral("Chauvet SlimPAR"), led, Symbol::ParLed,
          150, 8, QStringLiteral("LED"), QObject::tr("PAR LED RGBW 8 canaux."));
    b.fix(QStringLiteral("led_bar"), QObject::tr("Barre LED RGBW"), QStringLiteral("Chauvet COLORado Batten"), led,
          Symbol::LedBar, 200, 14, QStringLiteral("BAR"), QObject::tr("Barre LED 1 m pour les douches et les contre-jours."));
    b.fix(QStringLiteral("skypanel"), QStringLiteral("SkyPanel S60-C"), QStringLiteral("ARRI"), led, Symbol::LedPanel, 450,
          10, QStringLiteral("SKY"), QObject::tr("Panneau LED couleur pour la lumière douce de studio TV."));
    b.fix(QStringLiteral("fresnel_led"), QStringLiteral("L7-C"), QStringLiteral("ARRI"), led, Symbol::Fresnel, 220, 8,
          QStringLiteral("FR LED"), QObject::tr("Fresnel LED couleur."));
    b.fix(QStringLiteral("decoupe_led"), QObject::tr("Découpe LED Series 3"), QStringLiteral("ETC Source Four"), led,
          Symbol::Profile, 250, 8, QStringLiteral("DEC LED"), QObject::tr("Découpe LED Lustr X8."));
    b.fix(QStringLiteral("blinder2"), QObject::tr("Blinder 2 lampes"), QStringLiteral("DWE"), led, Symbol::Blinder2, 1300,
          2, QStringLiteral("BLIND"), QObject::tr("Éblouissant 2 × 650 W vers le public."));
    b.fix(QStringLiteral("blinder4"), QObject::tr("Blinder 4 lampes"), QStringLiteral("DWE"), led, Symbol::Blinder4, 2600,
          4, QStringLiteral("BLIND"), QObject::tr("Éblouissant 4 × 650 W."));

    b.fix(QStringLiteral("lyre_spot"), QObject::tr("Lyre spot"), QStringLiteral("Robe MegaPointe"), mov,
          Symbol::MovingSpot, 670, 39, QStringLiteral("SPOT"), QObject::tr("Lyre spot / beam avec gobos et prisme."));
    b.fix(QStringLiteral("lyre_esprite"), QObject::tr("Lyre spot à couteaux"), QStringLiteral("Robe Esprite"), mov,
          Symbol::MovingSpot, 850, 49, QStringLiteral("SPOT"), QObject::tr("Lyre à découpe LED."));
    b.fix(QStringLiteral("lyre_wash"), QObject::tr("Lyre wash"), QStringLiteral("Martin MAC Aura XB"), mov,
          Symbol::MovingWash, 520, 14, QStringLiteral("WASH"), QObject::tr("Lyre wash LED à zoom."));
    b.fix(QStringLiteral("lyre_beam"), QObject::tr("Lyre beam"), QStringLiteral("Clay Paky Sharpy"), mov,
          Symbol::MovingBeam, 330, 16, QStringLiteral("BEAM"), QObject::tr("Faisceau très serré pour les effets aériens."));

    b.fix(QStringLiteral("strobe"), QObject::tr("Stroboscope"), QStringLiteral("Martin Atomic 3000 LED"), fx, Symbol::Strobe,
          800, 4, QStringLiteral("STROB"), QObject::tr("Stroboscope LED à aura colorée."));
    b.fix(QStringLiteral("fog"), QObject::tr("Machine à fumée"), QStringLiteral("Look Solutions Viper"), fx, Symbol::Fog,
          1500, 2, QStringLiteral("FUMÉE"), QObject::tr("Fumée dense."));
    b.fix(QStringLiteral("hazer"), QObject::tr("Machine à brouillard (hazer)"), QStringLiteral("MDG ATMe"), fx, Symbol::Hazer,
          1300, 2, QStringLiteral("HAZE"), QObject::tr("Brouillard fin pour rendre les faisceaux visibles."));

    b.structure(QStringLiteral("pipe"), QObject::tr("Perche / porteuse"), Symbol::Pipe, 10, 0, QObject::tr("Perche"),
                QObject::tr("Perche de cintre (tube Ø 50)."));
    b.structure(QStringLiteral("truss"), QObject::tr("Pont (structure alu)"), Symbol::Truss, 6, 0, QObject::tr("Pont"),
                QObject::tr("Pont triangulaire ou carré 30 cm."));
    b.structure(QStringLiteral("tower"), QObject::tr("Pied de levage / tour"), Symbol::Tower, 0.5, 0.5, QObject::tr("Pied"),
                QObject::tr("Pied de levage ou tour de pont."));
    b.structure(QStringLiteral("stage"), QObject::tr("Scène (plateau)"), Symbol::Stage, 12, 8, QObject::tr("Scène"),
                QObject::tr("Plateau avec cour, jardin, lointain et face."));
    b.structure(QStringLiteral("screen"), QObject::tr("Écran / cyclorama"), Symbol::Screen, 10, 0, QObject::tr("Cyclo"),
                QObject::tr("Toile de fond, cyclo ou écran de projection."));
    b.structure(QStringLiteral("audience"), QObject::tr("Zone public"), Symbol::Audience, 12, 6, QObject::tr("Public"),
                QObject::tr("Emplacement du public (gradins, parterre)."));

    b.dev(QStringLiteral("grandma3"), QStringLiteral("grandMA3 light"), QStringLiteral("MA Lighting"), ctl,
          QStringLiteral("CONSOLE"), QObject::tr("Console lumière."),
          {out(QStringLiteral("dmx"), QStringLiteral("DMX %1"), Signal::DMX, 4, 8),
           io(QStringLiteral("net"), QObject::tr("MA-Net / sACN %1"), Signal::Ethernet, Side::Right, 2)},
          190, Mode::Lighting);
    b.dev(QStringLiteral("chamsys_mq80"), QStringLiteral("MagicQ MQ80"), QStringLiteral("ChamSys"), ctl,
          QStringLiteral("CONSOLE"), QObject::tr("Console lumière compacte."),
          {out(QStringLiteral("dmx"), QStringLiteral("DMX %1"), Signal::DMX, 4),
           io(QStringLiteral("net"), QStringLiteral("Art-Net / sACN"), Signal::Ethernet)},
          180, Mode::Lighting);
    b.dev(QStringLiteral("etc_eos"), QStringLiteral("Eos Apex 5"), QStringLiteral("ETC"), ctl, QStringLiteral("CONSOLE"),
          QObject::tr("Console de théâtre."),
          {out(QStringLiteral("dmx"), QStringLiteral("DMX %1"), Signal::DMX, 4),
           io(QStringLiteral("net"), QStringLiteral("sACN %1"), Signal::Ethernet, Side::Right, 2)},
          180, Mode::Lighting);
    b.dev(QStringLiteral("dimmer12"), QObject::tr("Gradateur 12 × 2 kW"), QStringLiteral("ADB / Digital Dimmer"), ctl,
          QStringLiteral("GRADA"), QObject::tr("Bloc de puissance 12 circuits pilotés en DMX."),
          {in(QStringLiteral("dmx"), QStringLiteral("DMX IN"), Signal::DMX),
           in(QStringLiteral("power"), QObject::tr("Arrivée P17"), Signal::Power),
           out(QStringLiteral("thru"), QStringLiteral("DMX THRU"), Signal::DMX),
           out(QStringLiteral("circ"), QObject::tr("Circuit %1"), Signal::Power, 12, 24)},
          180, Mode::Lighting);
    b.dev(QStringLiteral("dmx_splitter"), QObject::tr("Splitter DMX 1→6"), QStringLiteral("Swisson"), ctl,
          QStringLiteral("SPLIT"), QObject::tr("Distribue et isole une ligne DMX."),
          {in(QStringLiteral("in"), QStringLiteral("DMX IN"), Signal::DMX),
           out(QStringLiteral("out"), QStringLiteral("DMX %1"), Signal::DMX, 6, 10)},
          170, Mode::Lighting);
    b.dev(QStringLiteral("artnet_node"), QObject::tr("Node Art-Net / sACN"), QStringLiteral("Luminex"), ctl,
          QStringLiteral("NODE"), QObject::tr("Convertit le réseau en lignes DMX."),
          {io(QStringLiteral("net"), QStringLiteral("Ethernet"), Signal::Ethernet, Side::Left),
           out(QStringLiteral("dmx"), QStringLiteral("DMX %1"), Signal::DMX, 4, 8)},
          170, Mode::Lighting);
    b.dev(QStringLiteral("power_dist"), QObject::tr("Armoire électrique"), QStringLiteral("Generic"), ctl,
          QStringLiteral("ÉLEC"), QObject::tr("Distribution électrique (P17 / P19)."),
          {in(QStringLiteral("in"), QObject::tr("Arrivée"), Signal::Power),
           out(QStringLiteral("out"), QObject::tr("Départ %1"), Signal::Power, 6, 24)},
          170, Mode::Lighting);

    return b.list;
}

} // namespace

const QVector<Template> &Library::all()
{
    static const QVector<Template> lib = buildLibrary();
    return lib;
}

const Template *Library::find(const QString &id)
{
    static const QHash<QString, int> index = [] {
        QHash<QString, int> h;
        const auto &lib = all();
        for (int i = 0; i < lib.size(); ++i)
            h.insert(lib[i].id, i);
        return h;
    }();
    const auto it = index.find(id);
    return it == index.end() ? nullptr : &all()[*it];
}

QStringList Library::categories(Mode mode)
{
    QStringList cats;
    for (const auto &t : all())
        if (t.mode == mode && !cats.contains(t.category))
            cats << t.category;
    return cats;
}

QVector<const Template *> Library::inCategory(const QString &category)
{
    QVector<const Template *> out;
    for (const auto &t : all())
        if (t.category == category)
            out << &t;
    return out;
}

QVector<Port> expandPorts(const Template &t, const QHash<QString, int> &counts)
{
    QVector<Port> ports;
    int rows[2] = {0, 0};
    for (const auto &g : t.ports) {
        const int n = qBound(0, counts.value(g.key, g.count), g.maxCount);
        for (int i = 1; i <= n; ++i) {
            Port p;
            const bool single = g.maxCount == 1;
            p.id = single ? g.key : g.key + QString::number(i);
            p.label = g.label.contains(QLatin1String("%1")) ? QString(g.label).arg(i) : g.label;
            p.signal = g.signal;
            p.dir = g.dir;
            p.side = g.side;
            p.row = rows[g.side == Side::Left ? 0 : 1]++;
            ports << p;
        }
    }
    return ports;
}

} // namespace mt::schema
