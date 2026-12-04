#include "tools/schema/Illustrations.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace mt::schema {

// ---------------------------------------------------------------------------
// Correspondance modèle → illustration
// ---------------------------------------------------------------------------

Illustration illustrationFor(const Template &t)
{
    struct Entry
    {
        const char *id;
        Illustration ill;
    };
    using L = Look;
    using F = Front;
    static const Entry table[] = {
        // Caméras
        {"sony_hdc3500", {L::StudioCamera}}, {"grass_ldx100", {L::StudioCamera}},
        {"bmd_ursa_broadcast", {L::StudioCamera}}, {"bmd_studio_4k_pro", {L::StudioCamera}},
        {"sony_pxw_z750", {L::StudioCamera}}, {"prompter", {L::Prompter}},
        {"sony_hdcu3500", {L::Rack, 2, F::Screen}}, {"sony_cna2", {L::Rack, 1, F::Rj45}},
        // PTZ
        {"pana_ue150", {L::PtzCamera}}, {"pana_ue100", {L::PtzCamera}}, {"sony_brc_x1000", {L::PtzCamera}},
        {"sony_fr7", {L::PtzCamera}}, {"canon_crn500", {L::PtzCamera}}, {"birddog_p400", {L::PtzCamera}},
        {"pana_rp150", {L::PtzController}}, {"pana_rp60", {L::PtzController}}, {"sony_rm_ip500", {L::PtzController}},
        {"canon_rc_ip100", {L::PtzController}}, {"skaarhoj_ptz", {L::PtzController}},
        {"sony_rcp1500", {L::Rcp}}, {"sony_rcp3500", {L::Rcp}}, {"sony_msu1500", {L::PtzController}},
        // Mélangeurs
        {"sony_xvs6000", {L::Rack, 4, F::Cards}}, {"ross_carbonite", {L::Rack, 2, F::Leds}},
        {"ross_graphite", {L::Rack, 2, F::Leds}}, {"bmd_constellation", {L::Rack, 2, F::Screen}},
        {"sony_icpx7000", {L::SwitcherPanel}}, {"ross_carbonite_panel", {L::SwitcherPanel}},
        {"gv_kayenne", {L::SwitcherPanel}}, {"bmd_tvs_hd8", {L::CompactSwitcher}},
        {"bmd_mini_extreme", {L::CompactSwitcher}}, {"vmix", {L::Computer}},
        // Graphisme, ralenti
        {"ross_xpression", {L::Computer}}, {"vizrt_engine", {L::Computer}}, {"casparcg", {L::Computer}},
        {"playout_pc", {L::Computer}}, {"evs_xtvia", {L::Rack, 4, F::Drives}}, {"evs_xsvia", {L::Rack, 3, F::Drives}},
        {"evs_lsm_remote", {L::ReplayRemote}}, {"evs_ipdirector", {L::Computer}}, {"evs_xfile3", {L::Rack, 2, F::Drives}},
        {"evs_xeebra", {L::Computer}}, {"evs_xhub", {L::Rack, 1, F::Rj45}}, {"evs_cerebrum", {L::Computer}},
        {"evs_neuron", {L::Rack, 1, F::Leds}},
        // Enregistreurs
        {"bmd_hyperdeck_mini", {L::Rack, 1, F::Recorder}}, {"bmd_hyperdeck_hdplus", {L::Rack, 1, F::Recorder}},
        {"bmd_hyperdeck_4kpro", {L::Rack, 1, F::Recorder}}, {"aja_kipro_ultra", {L::Rack, 2, F::Recorder}},
        {"atomos_shogun", {L::FieldMonitor}},
        // Grilles et patchs
        {"bmd_videohub_40", {L::Rack, 2, F::Bnc}}, {"bmd_videohub_20", {L::Rack, 1, F::Bnc}},
        {"bmd_videohub_12", {L::Rack, 1, F::Bnc}}, {"ross_ultrix", {L::Rack, 2, F::Bnc}},
        {"router_generic", {L::Rack, 2, F::Bnc}}, {"bmd_videohub_ctrl", {L::Rack, 1, F::Buttons}},
        {"patch_video", {L::Rack, 2, F::Jacks}}, {"patch_audio", {L::Rack, 2, F::Jacks}},
        {"patch_fibre", {L::Rack, 1, F::Jacks}}, {"patch_rj45", {L::Rack, 1, F::Rj45}},
        // Synchro, conversion
        {"tek_spg8000a", {L::Rack, 1, F::Screen}}, {"evertz_5601", {L::Rack, 1, F::Screen}},
        {"frame_sync", {L::Rack, 1, F::Screen}}, {"da_ref", {L::Rack, 1, F::Bnc}}, {"da_sdi", {L::SmallBox}},
        {"changeover", {L::Rack, 1, F::Buttons}}, {"ross_opengear", {L::Rack, 2, F::Cards}},
        {"ross_udc", {L::SmallBox}}, {"bmd_sdi_hdmi", {L::SmallBox}}, {"bmd_hdmi_sdi", {L::SmallBox}},
        {"bmd_fiber", {L::SmallBox}}, {"bmd_teranex", {L::Rack, 1, F::Screen}}, {"embedder", {L::SmallBox}},
        {"deembedder", {L::SmallBox}}, {"ndi_encoder", {L::SmallBox}}, {"ndi_decoder", {L::SmallBox}},
        {"bmd_2110", {L::SmallBox}},
        // Monitoring
        {"sony_pvm", {L::Monitor}}, {"tv_55", {L::Monitor}}, {"bmd_multiview16", {L::Rack, 1, F::Bnc}},
        {"tag_mcm", {L::Monitor}}, {"leader_lv5600", {L::Waveform}}, {"tsl_pam", {L::Rack, 2, F::Screen}},
        // Audio
        {"mixer_12fx", {L::AnalogMixer}}, {"soundcraft_notepad12fx", {L::AnalogMixer}},
        {"yamaha_mg12xu", {L::AnalogMixer}}, {"yamaha_ql1", {L::DigitalConsole}}, {"lawo_mc236", {L::DigitalConsole}},
        {"yamaha_rio1608", {L::Rack, 3, F::Xlr}}, {"shure_ulxd4q", {L::Rack, 1, F::Wireless}}, {"mic", {L::Microphone}},
        {"speakers", {L::Speakers}}, {"audio_pc", {L::Computer}},
        // Intercom
        {"riedel_artist", {L::Rack, 2, F::Cards}}, {"riedel_bolero", {L::Antenna}}, {"riedel_panel", {L::Rack, 1, F::Buttons}},
        {"clearcom_arcadia", {L::Rack, 1, F::Rj45}}, {"tsl_tally", {L::Rack, 1, F::Leds}}, {"bmd_gpi_tally", {L::SmallBox}},
        {"tally_light", {L::TallyLight}},
        // Réseau, supervision
        {"switch24", {L::Rack, 1, F::Rj45}}, {"arista_media", {L::Rack, 1, F::Rj45}}, {"firewall", {L::SmallBox}},
        {"nas", {L::Nas}}, {"lawo_vsm_server", {L::Rack, 1, F::Drives}}, {"lawo_vsm_panel", {L::Rack, 1, F::Buttons}},
        {"lawo_vsm_gadget", {L::Rack, 1, F::Leds}}, {"lawo_vsm_studio", {L::Computer}}, {"companion", {L::Computer}},
        {"streamdeck", {L::ButtonPad}}, {"ross_dashboard", {L::Computer}}, {"bmd_web_presenter", {L::SmallBox}},
        // Diffusion
        {"liveu_lu800", {L::Backpack}}, {"haivision_makito", {L::Rack, 1, F::Leds}}, {"sat_uplink", {L::SatDish}},
        // Divers
        {"generic_video", {L::Rack, 1, F::Bnc}}, {"generic_audio", {L::Rack, 1, F::Xlr}}, {"workstation", {L::Computer}},
        // Lumière
        {"grandma3", {L::LightingConsole}}, {"chamsys_mq80", {L::LightingConsole}}, {"etc_eos", {L::LightingConsole}},
        {"dimmer12", {L::Rack, 3, F::Breakers}}, {"dmx_splitter", {L::Rack, 1, F::Xlr}}, {"artnet_node", {L::SmallBox}},
        {"power_dist", {L::PowerCabinet}},
    };
    for (const Entry &e : table)
        if (t.id == QLatin1String(e.id))
            return e.ill;
    return {Look::Rack, 1, Front::Leds};
}

// ---------------------------------------------------------------------------
// Outils de dessin
// ---------------------------------------------------------------------------

namespace {

QColor rgb(int r, int g, int b, int a = 255)
{
    return QColor(r, g, b, a);
}

// Volume arrondi éclairé par le haut.
void shell(QPainter &p, const QRectF &r, const QColor &base, double radius, bool outline = true)
{
    QLinearGradient g(r.topLeft(), r.bottomLeft());
    g.setColorAt(0, base.lighter(135));
    g.setColorAt(0.5, base);
    g.setColorAt(1, base.darker(140));
    p.setPen(outline ? QPen(base.darker(220), 1) : Qt::NoPen);
    p.setBrush(g);
    p.drawRoundedRect(r, radius, radius);
}

void screen(QPainter &p, const QRectF &r, const QColor &tint = rgb(40, 110, 200))
{
    p.setPen(QPen(rgb(10, 10, 12), 1));
    QLinearGradient g(r.topLeft(), r.bottomRight());
    g.setColorAt(0, tint.lighter(150));
    g.setColorAt(1, tint.darker(170));
    p.setBrush(g);
    p.drawRoundedRect(r, 1.5, 1.5);
    // Reflet
    QPainterPath glare;
    glare.moveTo(r.topLeft());
    glare.lineTo(r.left() + r.width() * 0.55, r.top());
    glare.lineTo(r.left() + r.width() * 0.25, r.bottom());
    glare.lineTo(r.left(), r.bottom());
    glare.closeSubpath();
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 28));
    p.drawPath(glare);
}

void led(QPainter &p, const QPointF &c, double radius, const QColor &color)
{
    p.setPen(Qt::NoPen);
    QRadialGradient g(c, radius * 2);
    g.setColorAt(0, color.lighter(140));
    g.setColorAt(0.4, color);
    g.setColorAt(1, QColor(color.red(), color.green(), color.blue(), 0));
    p.setBrush(g);
    p.drawEllipse(c, radius * 2, radius * 2);
    p.setBrush(color.lighter(130));
    p.drawEllipse(c, radius, radius);
}

void knob(QPainter &p, const QPointF &c, double radius, const QColor &cap = rgb(70, 72, 78))
{
    p.setPen(QPen(rgb(15, 15, 18), 0.8));
    QRadialGradient g(c - QPointF(radius / 3, radius / 3), radius * 1.4);
    g.setColorAt(0, cap.lighter(160));
    g.setColorAt(1, cap.darker(150));
    p.setBrush(g);
    p.drawEllipse(c, radius, radius);
    p.setPen(QPen(Qt::white, std::max(0.6, radius / 4)));
    p.drawLine(c, c + QPointF(0, -radius * 0.8));
}

void button(QPainter &p, const QRectF &r, const QColor &color, bool lit = false)
{
    p.setPen(QPen(rgb(10, 10, 12), 0.6));
    p.setBrush(lit ? color : color.darker(260));
    p.drawRoundedRect(r, 1.2, 1.2);
    if (lit) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 70));
        p.drawRoundedRect(QRectF(r.left() + 0.8, r.top() + 0.8, r.width() - 1.6, r.height() * 0.4), 1, 1);
    }
}

void fader(QPainter &p, double x, double top, double bottom, double pos, const QColor &cap = rgb(220, 220, 225))
{
    p.setPen(QPen(rgb(8, 8, 10), 1.4));
    p.drawLine(QPointF(x, top), QPointF(x, bottom));
    const double y = top + (bottom - top) * pos;
    p.setPen(QPen(rgb(20, 20, 22), 0.6));
    p.setBrush(cap);
    p.drawRoundedRect(QRectF(x - 3, y - 2.2, 6, 4.4), 1, 1);
}

void bnc(QPainter &p, const QPointF &c, double r)
{
    p.setPen(QPen(rgb(60, 60, 64), 0.6));
    p.setBrush(rgb(200, 200, 205));
    p.drawEllipse(c, r, r);
    p.setBrush(rgb(30, 30, 34));
    p.drawEllipse(c, r * 0.45, r * 0.45);
}

void rackEars(QPainter &p, const QRectF &r)
{
    const double ear = r.width() * 0.045;
    for (const double x : {r.left(), r.right() - ear}) {
        const QRectF e(x, r.top(), ear, r.height());
        shell(p, e, rgb(58, 60, 66), 1);
        p.setPen(Qt::NoPen);
        p.setBrush(rgb(18, 18, 20));
        const int holes = std::max(1, int(r.height() / 22));
        for (int i = 0; i < holes; ++i) {
            const double y = r.top() + (i + 0.5) * r.height() / holes;
            p.drawRoundedRect(QRectF(e.center().x() - ear * 0.28, y - 2, ear * 0.56, 4), 1.5, 1.5);
        }
    }
}

// ---------------------------------------------------------------------------
// Familles d'appareils
// ---------------------------------------------------------------------------

void drawRack(QPainter &p, const QRectF &area, int units, Front front, const QColor &accent)
{
    units = std::clamp(units, 1, 4);
    const double w = area.width() * 0.96;
    const double uh = std::min(area.height() / 4.6, w * 0.1); // proportions réelles : 1U ≈ 48 × 4,4 cm
    const double h = std::min(area.height() * 0.92, uh * units * 1.25);
    const QRectF r(area.center().x() - w / 2, area.center().y() - h / 2, w, h);
    // Ombre au sol
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 50));
    p.drawEllipse(QRectF(r.left() + 8, r.bottom() - 2, r.width() - 16, 7));
    shell(p, r, rgb(42, 44, 50), 2);
    rackEars(p, r);
    const double ear = r.width() * 0.045;
    const QRectF face = r.adjusted(ear + 4, 4, -ear - 4, -4);
    // Bandeau de marque (couleur de la catégorie)
    p.setPen(Qt::NoPen);
    p.setBrush(accent);
    p.drawRect(QRectF(face.left(), face.top(), 3, face.height()));
    const QRectF body = face.adjusted(8, 0, 0, 0);

    auto grid = [&](int cols, int rows, const QRectF &zone, auto draw) {
        const double cw = zone.width() / cols, rh = zone.height() / rows;
        for (int row = 0; row < rows; ++row)
            for (int col = 0; col < cols; ++col)
                draw(QPointF(zone.left() + (col + 0.5) * cw, zone.top() + (row + 0.5) * rh), std::min(cw, rh));
    };

    switch (front) {
    case Front::Bnc:
        led(p, QPointF(body.left() + 6, body.top() + 6), 1.4, rgb(80, 220, 120));
        grid(units >= 2 ? 16 : 10, units >= 2 ? 4 : 2, body.adjusted(14, 3, -2, -3),
             [&](const QPointF &c, double s) { bnc(p, c, s * 0.32); });
        break;
    case Front::Jacks:
        grid(24, units >= 2 ? 4 : 2, body.adjusted(2, 4, -2, -4), [&](const QPointF &c, double s) {
            p.setPen(Qt::NoPen);
            p.setBrush(rgb(12, 12, 14));
            p.drawEllipse(c, s * 0.22, s * 0.22);
        });
        break;
    case Front::Xlr:
        grid(8, units >= 2 ? 2 * units / 2 + 1 : 1, body.adjusted(2, 3, -30, -3), [&](const QPointF &c, double s) {
            p.setPen(QPen(rgb(150, 150, 155), 0.8));
            p.setBrush(rgb(25, 25, 28));
            p.drawEllipse(c, s * 0.34, s * 0.34);
            p.setBrush(rgb(170, 170, 175));
            p.setPen(Qt::NoPen);
            for (int k = 0; k < 3; ++k)
                p.drawEllipse(c + QPointF(std::cos(k * 2.1 + 0.5) * s * 0.15, std::sin(k * 2.1 + 0.5) * s * 0.15), 0.8, 0.8);
        });
        screen(p, QRectF(body.right() - 26, body.top() + 4, 22, std::min(12.0, body.height() - 8)), rgb(30, 150, 210));
        break;
    case Front::Rj45:
        grid(units >= 2 ? 24 : 12, 2, body.adjusted(2, 4, -26, -4), [&](const QPointF &c, double s) {
            p.setPen(QPen(rgb(90, 90, 95), 0.5));
            p.setBrush(rgb(14, 14, 16));
            p.drawRect(QRectF(c.x() - s * 0.32, c.y() - s * 0.28, s * 0.64, s * 0.56));
            led(p, c + QPointF(s * 0.22, -s * 0.36), 0.6, rgb(90, 230, 110));
        });
        for (int i = 0; i < 2; ++i) // ports SFP
            p.drawRect(QRectF(body.right() - 22 + i * 11, body.center().y() - 4, 8, 8));
        break;
    case Front::Drives:
        grid(units >= 3 ? 6 : 4, std::max(1, units - 1), body.adjusted(2, 4, -36, -4), [&](const QPointF &c, double s) {
            const QRectF d(c.x() - s * 0.45, c.y() - s * 0.3, s * 0.9, s * 0.6);
            shell(p, d, rgb(70, 72, 78), 1);
            led(p, QPointF(d.right() - 3, d.center().y()), 0.7, rgb(80, 200, 255));
        });
        screen(p, QRectF(body.right() - 32, body.top() + 4, 28, std::min(16.0, body.height() - 8)), rgb(20, 90, 160));
        break;
    case Front::Screen: {
        const QRectF sc(body.left() + 4, body.top() + 4, std::min(body.width() * 0.35, body.height() * 2.2),
                        body.height() - 8);
        screen(p, sc);
        // Trace de forme d'onde ou image sur l'écran
        p.setPen(QPen(rgb(120, 255, 160, 200), 0.8));
        QPainterPath wave;
        for (int i = 0; i <= 20; ++i) {
            const double x = sc.left() + 2 + (sc.width() - 4) * i / 20.0;
            const double y = sc.center().y() + std::sin(i * 0.9) * sc.height() * 0.25;
            i == 0 ? wave.moveTo(x, y) : wave.lineTo(x, y);
        }
        p.drawPath(wave);
        const double bx = sc.right() + 8;
        for (int i = 0; i < 8; ++i)
            button(p, QRectF(bx + i * 10, body.center().y() - 4, 8, 8), i % 3 ? rgb(200, 200, 205) : accent, i == 0);
        knob(p, QPointF(body.right() - 10, body.center().y()), std::min(6.0, body.height() * 0.3));
        break;
    }
    case Front::Recorder: {
        const QRectF sc(body.left() + 4, body.top() + 3, body.height() * 1.5, body.height() - 6);
        screen(p, sc, rgb(60, 90, 140));
        // Fente pour la carte SD / SSD
        for (int i = 0; i < 2; ++i) {
            p.setPen(QPen(rgb(5, 5, 6), 1.5));
            p.drawLine(QPointF(sc.right() + 10, body.top() + 6 + i * 7), QPointF(sc.right() + 46, body.top() + 6 + i * 7));
        }
        const QColor colors[] = {rgb(220, 40, 40), rgb(200, 200, 205), rgb(200, 200, 205), rgb(200, 200, 205)};
        for (int i = 0; i < 4; ++i)
            button(p, QRectF(sc.right() + 52 + i * 10, body.center().y() - 3.5, 8, 7), colors[i], i == 0);
        knob(p, QPointF(body.right() - 11, body.center().y()), std::min(7.0, body.height() * 0.36), rgb(40, 40, 44));
        break;
    }
    case Front::Cards:
        grid(units >= 3 ? 14 : 10, 1, body.adjusted(2, 3, -2, -3), [&](const QPointF &c, double s) {
            const QRectF card(c.x() - s * 0.32, body.top() + 4, s * 0.64, body.height() - 8);
            shell(p, card, rgb(64, 66, 72), 1);
            led(p, QPointF(card.center().x(), card.top() + 4), 0.8, rgb(90, 220, 120));
        });
        break;
    case Front::Breakers:
        grid(12, 1, body.adjusted(2, 6, -2, -6), [&](const QPointF &c, double s) {
            const QRectF b(c.x() - s * 0.3, c.y() - s * 0.9, s * 0.6, s * 1.8);
            p.setPen(QPen(rgb(20, 20, 20), 0.6));
            p.setBrush(rgb(230, 230, 232));
            p.drawRoundedRect(b, 1, 1);
            p.setBrush(rgb(30, 30, 32));
            p.drawRect(QRectF(b.left() + b.width() * 0.25, b.top() + 3, b.width() * 0.5, b.height() * 0.35));
        });
        break;
    case Front::Buttons:
        grid(16, units >= 2 ? 3 : 2, body.adjusted(2, 3, -2, -3), [&](const QPointF &c, double s) {
            button(p, QRectF(c.x() - s * 0.38, c.y() - s * 0.32, s * 0.76, s * 0.64),
                   int(c.x()) % 5 == 0 ? rgb(240, 70, 60) : rgb(90, 200, 255), int(c.x() + c.y()) % 3 == 0);
        });
        break;
    case Front::Wireless: {
        for (int i = 0; i < 4; ++i) {
            const QRectF ch(body.left() + 4 + i * (body.width() - 8) / 4, body.top() + 3, (body.width() - 8) / 4 - 4,
                            body.height() - 6);
            screen(p, QRectF(ch.left(), ch.top(), ch.width() * 0.6, ch.height()), rgb(30, 120, 220));
            knob(p, QPointF(ch.right() - ch.width() * 0.18, ch.center().y()), std::min(4.5, ch.height() * 0.3));
        }
        // Antennes
        p.setPen(QPen(rgb(30, 30, 34), 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(r.left() + ear + 6, r.top()), QPointF(r.left() + ear - 2, r.top() - area.height() * 0.3));
        p.drawLine(QPointF(r.right() - ear - 6, r.top()), QPointF(r.right() - ear + 2, r.top() - area.height() * 0.3));
        break;
    }
    case Front::Leds:
        grid(12, std::max(1, units), body.adjusted(body.width() * 0.35, 4, -4, -4),
             [&](const QPointF &c, double) { led(p, c, 1.2, int(c.x()) % 3 ? rgb(80, 220, 120) : rgb(255, 170, 40)); });
        screen(p, QRectF(body.left() + 4, body.top() + 4, body.width() * 0.28, body.height() - 8), rgb(25, 70, 130));
        break;
    }
}

void drawStudioCamera(QPainter &p, const QRectF &a, const QColor &accent)
{
    const double s = std::min(a.width() / 150, a.height() / 100);
    auto R = [&](double x, double y, double w, double h) {
        return QRectF(a.center().x() + (x - 75) * s, a.center().y() + (y - 50) * s, w * s, h * s);
    };
    // Trépied (tête)
    p.setPen(QPen(rgb(25, 25, 28), 3 * s));
    p.drawLine(R(70, 78, 0, 0).topLeft(), R(55, 98, 0, 0).topLeft());
    p.drawLine(R(80, 78, 0, 0).topLeft(), R(95, 98, 0, 0).topLeft());
    shell(p, R(58, 70, 40, 10), rgb(40, 40, 44), 2 * s);
    // Corps
    shell(p, R(52, 36, 62, 36), rgb(52, 54, 60), 5 * s);
    // Objectif (zoom broadcast)
    shell(p, R(12, 40, 44, 26), rgb(28, 28, 30), 4 * s);
    shell(p, R(4, 37, 12, 32), rgb(20, 20, 22), 3 * s);
    p.setPen(Qt::NoPen);
    p.setBrush(rgb(230, 230, 230));
    p.drawRect(R(22, 40, 3, 26));
    p.setBrush(accent);
    p.drawRect(R(32, 40, 2, 26));
    QRadialGradient glass(R(8, 53, 0, 0).topLeft(), 9 * s);
    glass.setColorAt(0, rgb(120, 160, 255));
    glass.setColorAt(1, rgb(10, 20, 50));
    p.setBrush(glass);
    p.drawEllipse(R(3, 44, 6, 18));
    // Viseur
    shell(p, R(76, 14, 40, 20), rgb(36, 36, 40), 3 * s);
    screen(p, R(80, 17, 30, 14), rgb(50, 80, 120));
    shell(p, R(70, 30, 12, 7), rgb(30, 30, 32), 2 * s);
    // Poignée
    p.setPen(QPen(rgb(30, 30, 33), 3.5 * s, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(R(60, 36, 0, 0).topLeft(), R(64, 28, 0, 0).topLeft());
    p.drawLine(R(64, 28, 0, 0).topLeft(), R(100, 28, 0, 0).topLeft());
    // Tally
    led(p, R(108, 40, 0, 0).topLeft(), 2 * s, rgb(240, 40, 40));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 140));
    p.drawRect(R(86, 52, 22, 2));
}

void drawPtzCamera(QPainter &p, const QRectF &a)
{
    const double s = std::min(a.width() / 150, a.height() / 100);
    auto R = [&](double x, double y, double w, double h) {
        return QRectF(a.center().x() + (x - 75) * s, a.center().y() + (y - 50) * s, w * s, h * s);
    };
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 50));
    p.drawEllipse(R(40, 90, 70, 8));
    const QColor body = rgb(228, 230, 234);
    shell(p, R(42, 72, 66, 20), body, 6 * s);
    // Bras en U
    shell(p, R(44, 30, 10, 46), body.darker(110), 4 * s);
    shell(p, R(96, 30, 10, 46), body.darker(110), 4 * s);
    // Tête
    shell(p, R(50, 18, 50, 46), body, 12 * s);
    // Objectif
    p.setPen(QPen(rgb(20, 20, 22), 1));
    QRadialGradient glass(R(75, 41, 0, 0).topLeft(), 16 * s);
    glass.setColorAt(0, rgb(110, 150, 240));
    glass.setColorAt(0.5, rgb(20, 30, 60));
    glass.setColorAt(1, rgb(5, 5, 8));
    p.setBrush(rgb(30, 30, 34));
    p.drawEllipse(R(58, 25, 34, 34));
    p.setBrush(glass);
    p.drawEllipse(R(63, 30, 24, 24));
    led(p, R(97, 22, 0, 0).topLeft(), 1.8 * s, rgb(240, 40, 40));
}

void drawPanel(QPainter &p, const QRectF &a, const QColor &accent, int rows, bool tbar, bool joystick, bool screenTop)
{
    // Pupitre vu de trois quarts : plateau incliné.
    const double w = a.width() * 0.96, h = a.height() * 0.66;
    const QRectF top(a.center().x() - w / 2, a.center().y() - h / 2 - 4, w, h);
    QPolygonF deck;
    deck << QPointF(top.left() + w * 0.06, top.top()) << QPointF(top.right() - w * 0.06, top.top())
         << QPointF(top.right(), top.bottom()) << QPointF(top.left(), top.bottom());
    p.setPen(QPen(rgb(10, 10, 12), 1));
    QLinearGradient g(top.topLeft(), top.bottomLeft());
    g.setColorAt(0, rgb(70, 72, 80));
    g.setColorAt(1, rgb(38, 40, 46));
    p.setBrush(g);
    p.drawPolygon(deck);
    // Face avant
    p.setBrush(rgb(24, 25, 28));
    p.drawRect(QRectF(top.left(), top.bottom(), top.width(), a.height() * 0.1));
    const QRectF zone = top.adjusted(w * 0.1, h * 0.1, -w * 0.1, -h * 0.08);
    double left = zone.left(), right = zone.right();
    if (screenTop) {
        screen(p, QRectF(zone.left(), zone.top() - h * 0.02, zone.width() * 0.45, zone.height() * 0.28));
        screen(p, QRectF(zone.left() + zone.width() * 0.5, zone.top() - h * 0.02, zone.width() * 0.45, zone.height() * 0.28),
               rgb(60, 140, 90));
    }
    if (tbar) {
        right -= zone.width() * 0.14;
        const QRectF slot(right + zone.width() * 0.05, zone.top() + zone.height() * 0.3, 6, zone.height() * 0.65);
        p.setBrush(rgb(10, 10, 12));
        p.drawRect(slot);
        shell(p, QRectF(slot.center().x() - 9, slot.top() + slot.height() * 0.3, 18, 5), rgb(200, 200, 205), 1.5);
    }
    if (joystick) {
        right -= zone.width() * 0.25;
        const QPointF c(zone.right() - zone.width() * 0.12, zone.center().y() + 4);
        p.setPen(Qt::NoPen);
        p.setBrush(rgb(15, 15, 18));
        p.drawEllipse(c, 12, 6);
        p.setPen(QPen(rgb(30, 30, 34), 5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(c, c + QPointF(0, -18));
        knob(p, c + QPointF(0, -20), 6, rgb(40, 40, 44));
    }
    const double startY = screenTop ? zone.top() + zone.height() * 0.35 : zone.top();
    const double rh = (zone.bottom() - startY) / std::max(1, rows);
    const int cols = std::max(6, int((right - left) / 9));
    const QColor palette[] = {rgb(240, 60, 50), rgb(60, 210, 90), rgb(255, 200, 40), rgb(210, 210, 215)};
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < cols; ++col) {
            const double cw = (right - left) / cols;
            const QRectF b(left + col * cw + 1, startY + row * rh + 1, cw - 2, rh - 2.5);
            const QColor c = palette[std::min(row, 3)];
            button(p, b, row == rows - 1 ? accent : c, (col + row) % 4 == 0);
        }
    }
}

void drawComputer(QPainter &p, const QRectF &a, const QColor &accent)
{
    const double s = std::min(a.width() / 150, a.height() / 100);
    auto R = [&](double x, double y, double w, double h) {
        return QRectF(a.center().x() + (x - 75) * s, a.center().y() + (y - 50) * s, w * s, h * s);
    };
    // Écran
    shell(p, R(18, 6, 114, 66), rgb(22, 22, 26), 3 * s);
    const QRectF sc = R(22, 10, 106, 58);
    screen(p, sc, rgb(30, 40, 60));
    // Interface type « logiciel de production » : vignettes et barre
    p.setPen(Qt::NoPen);
    for (int i = 0; i < 4; ++i) {
        p.setBrush(i == 0 ? rgb(220, 60, 50) : rgb(70, 90, 120));
        p.drawRect(QRectF(sc.left() + 4 * s + i * 25 * s, sc.top() + 5 * s, 22 * s, 13 * s));
    }
    p.setBrush(rgb(40, 140, 80));
    p.drawRect(QRectF(sc.left() + 4 * s, sc.top() + 22 * s, 48 * s, 28 * s));
    p.setBrush(rgb(200, 50, 50));
    p.drawRect(QRectF(sc.left() + 54 * s, sc.top() + 22 * s, 48 * s, 28 * s));
    p.setBrush(accent);
    p.drawRect(QRectF(sc.left(), sc.bottom() - 4 * s, sc.width(), 4 * s));
    // Pied
    shell(p, R(68, 72, 14, 12), rgb(50, 50, 55), 1);
    shell(p, R(52, 83, 46, 5), rgb(60, 60, 66), 2 * s);
    // Clavier
    QPolygonF kb;
    kb << R(30, 90, 0, 0).topLeft() << R(120, 90, 0, 0).topLeft() << R(126, 99, 0, 0).topLeft() << R(24, 99, 0, 0).topLeft();
    p.setPen(QPen(rgb(15, 15, 18), 0.8));
    p.setBrush(rgb(45, 46, 52));
    p.drawPolygon(kb);
}

void drawMonitor(QPainter &p, const QRectF &a, bool multiview, bool waveform)
{
    const double s = std::min(a.width() / 150, a.height() / 100);
    auto R = [&](double x, double y, double w, double h) {
        return QRectF(a.center().x() + (x - 75) * s, a.center().y() + (y - 50) * s, w * s, h * s);
    };
    if (waveform) {
        shell(p, R(14, 14, 122, 76), rgb(60, 62, 68), 3 * s);
        const QRectF sc = R(20, 20, 78, 64);
        screen(p, sc, rgb(10, 14, 20));
        p.setPen(QPen(rgb(90, 255, 140, 170), 0.8));
        for (int k = 0; k < 60; ++k) {
            const double x = sc.left() + 3 + (sc.width() - 6) * k / 60.0;
            const double y1 = sc.center().y() + std::sin(k * 0.35) * sc.height() * 0.22;
            p.drawLine(QPointF(x, y1 - 3), QPointF(x, y1 + 4));
        }
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 4; ++j)
                button(p, R(104 + i * 10, 24 + j * 14, 8, 9), rgb(200, 200, 205), i == 0 && j == 0);
        return;
    }
    shell(p, R(8, 8, 134, 78), rgb(20, 20, 24), 3 * s);
    const QRectF sc = R(12, 12, 126, 70);
    screen(p, sc, rgb(30, 40, 60));
    if (multiview) {
        const QColor tiles[] = {rgb(200, 50, 50), rgb(50, 170, 80), rgb(70, 100, 150), rgb(90, 80, 140)};
        p.setPen(QPen(rgb(5, 5, 8), 1));
        for (int i = 0; i < 2; ++i) {
            p.setBrush(tiles[i]);
            p.drawRect(QRectF(sc.left() + i * sc.width() / 2, sc.top(), sc.width() / 2, sc.height() / 2));
        }
        for (int i = 0; i < 8; ++i) {
            p.setBrush(tiles[2 + i % 2].darker(100 + (i % 3) * 15));
            p.drawRect(QRectF(sc.left() + (i % 4) * sc.width() / 4, sc.top() + sc.height() / 2 + (i / 4) * sc.height() / 4,
                              sc.width() / 4, sc.height() / 4));
        }
    } else {
        // Image de mire colorée
        const QColor bars[] = {rgb(192, 192, 192), rgb(192, 192, 0), rgb(0, 192, 192), rgb(0, 192, 0),
                               rgb(192, 0, 192), rgb(192, 0, 0),    rgb(0, 0, 192)};
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 7; ++i) {
            p.setBrush(bars[i]);
            p.drawRect(QRectF(sc.left() + i * sc.width() / 7, sc.top(), sc.width() / 7 + 0.5, sc.height() * 0.7));
        }
        p.setBrush(rgb(20, 20, 30));
        p.drawRect(QRectF(sc.left(), sc.top() + sc.height() * 0.7, sc.width(), sc.height() * 0.3));
    }
    shell(p, R(66, 86, 18, 6), rgb(40, 40, 44), 1);
    shell(p, R(50, 92, 50, 5), rgb(50, 50, 55), 2 * s);
}

void drawMixer(QPainter &p, const QRectF &a, bool digital, bool lighting)
{
    const double w = a.width() * 0.98, h = a.height() * 0.78;
    const QRectF r(a.center().x() - w / 2, a.center().y() - h / 2, w, h);
    QPolygonF deck;
    deck << QPointF(r.left() + w * 0.05, r.top()) << QPointF(r.right() - w * 0.05, r.top()) << r.bottomRight()
         << r.bottomLeft();
    p.setPen(QPen(rgb(10, 10, 12), 1));
    QLinearGradient g(r.topLeft(), r.bottomLeft());
    const QColor base = lighting ? rgb(40, 42, 48) : digital ? rgb(52, 54, 60) : rgb(70, 72, 78);
    g.setColorAt(0, base.lighter(130));
    g.setColorAt(1, base.darker(120));
    p.setBrush(g);
    p.drawPolygon(deck);
    p.setBrush(rgb(20, 20, 24));
    p.drawRect(QRectF(r.left(), r.bottom(), r.width(), a.height() * 0.08));
    const QRectF zone = r.adjusted(w * 0.07, h * 0.06, -w * 0.05, -h * 0.06);
    if (digital || lighting) {
        // Écrans tactiles et faders motorisés
        const int screens = lighting ? 2 : 1;
        for (int i = 0; i < screens; ++i)
            screen(p, QRectF(zone.left() + i * zone.width() / screens + 2, zone.top(), zone.width() / screens - 4,
                             zone.height() * 0.36),
                   lighting ? rgb(30, 50, 80) : rgb(40, 90, 150));
        const int n = lighting ? 10 : 16;
        const double fy0 = zone.top() + zone.height() * 0.5, fy1 = zone.bottom() - 2;
        for (int i = 0; i < n; ++i) {
            const double x = zone.left() + (i + 0.5) * zone.width() * (lighting ? 0.7 : 1.0) / n;
            fader(p, x, fy0, fy1, 0.25 + 0.5 * ((i * 37) % 10) / 10.0);
            led(p, QPointF(x, fy0 - 5), 1.1, i % 4 == 0 ? rgb(255, 80, 60) : rgb(90, 220, 255));
        }
        if (lighting) {
            for (int i = 0; i < 4; ++i)
                knob(p, QPointF(zone.left() + zone.width() * (0.76 + 0.06 * i), fy0 + 6), 4.5);
            for (int i = 0; i < 9; ++i)
                button(p, QRectF(zone.left() + zone.width() * 0.75 + (i % 3) * 11, fy0 + 16 + (i / 3) * 9, 9, 7),
                       rgb(210, 210, 215), i == 4);
        }
        return;
    }
    // Analogique : tranches avec potentiomètres et faders
    const int n = 12;
    const double cw = zone.width() * 0.78 / n;
    for (int i = 0; i < n; ++i) {
        const double x = zone.left() + (i + 0.5) * cw;
        const QColor caps[] = {rgb(220, 60, 50), rgb(60, 160, 230), rgb(60, 200, 110), rgb(240, 240, 240)};
        for (int k = 0; k < 5; ++k)
            knob(p, QPointF(x, zone.top() + 4 + k * zone.height() * 0.11), std::min(cw * 0.32, 3.6), caps[k % 4]);
        fader(p, x, zone.top() + zone.height() * 0.62, zone.bottom() - 2, 0.3 + 0.4 * ((i * 7) % 5) / 5.0);
    }
    // Section master et vu-mètres
    const double mx = zone.left() + zone.width() * 0.84;
    for (int k = 0; k < 10; ++k) {
        led(p, QPointF(mx, zone.top() + 4 + k * 4), 1.1, k < 2 ? rgb(255, 60, 50) : k < 4 ? rgb(255, 200, 40) : rgb(90, 230, 110));
        led(p, QPointF(mx + 6, zone.top() + 4 + k * 4), 1.1, k < 2 ? rgb(255, 60, 50) : k < 4 ? rgb(255, 200, 40) : rgb(90, 230, 110));
    }
    fader(p, mx + 14, zone.top() + zone.height() * 0.62, zone.bottom() - 2, 0.35, rgb(240, 60, 50));
}

void drawMicrophone(QPainter &p, const QRectF &a)
{
    const double s = std::min(a.width() / 150, a.height() / 100);
    auto P = [&](double x, double y) { return QPointF(a.center().x() + (x - 75) * s, a.center().y() + (y - 50) * s); };
    p.save();
    p.translate(P(75, 50));
    p.rotate(-35);
    p.translate(-P(75, 50));
    shell(p, QRectF(P(68, 40), P(82, 92)), rgb(40, 40, 44), 4 * s);
    QRadialGradient g(P(75, 26), 16 * s);
    g.setColorAt(0, rgb(220, 220, 225));
    g.setColorAt(1, rgb(110, 110, 118));
    p.setBrush(g);
    p.setPen(QPen(rgb(60, 60, 64), 1));
    p.drawEllipse(P(75, 26), 14 * s, 15 * s);
    p.setPen(QPen(rgb(90, 90, 96), 0.6));
    for (int i = -3; i <= 3; ++i) {
        p.drawLine(P(75 + i * 4, 12), P(75 + i * 4, 40));
        p.drawLine(P(62, 26 + i * 4), P(88, 26 + i * 4));
    }
    p.restore();
}

void drawSpeakers(QPainter &p, const QRectF &a)
{
    const double s = std::min(a.width() / 150, a.height() / 100);
    for (const double cx : {42.0, 108.0}) {
        const QRectF box(a.center().x() + (cx - 22 - 75) * s, a.center().y() + (12 - 50) * s, 44 * s, 76 * s);
        shell(p, box, rgb(48, 50, 56), 6 * s);
        for (const auto &[y, r] : {std::pair{0.32, 9.0}, std::pair{0.7, 15.0}}) {
            const QPointF c(box.center().x(), box.top() + box.height() * y);
            p.setPen(QPen(rgb(15, 15, 18), 1));
            p.setBrush(rgb(25, 25, 28));
            p.drawEllipse(c, r * s, r * s);
            QRadialGradient g(c, r * s * 0.7);
            g.setColorAt(0, rgb(110, 110, 120));
            g.setColorAt(1, rgb(30, 30, 34));
            p.setBrush(g);
            p.drawEllipse(c, r * s * 0.6, r * s * 0.6);
        }
    }
}

void drawSmallBox(QPainter &p, const QRectF &a, const QColor &accent)
{
    const double w = a.width() * 0.6, h = a.height() * 0.42;
    const QRectF top(a.center().x() - w / 2, a.center().y() - h / 2 - 6, w, h * 0.35);
    const QRectF front(top.left(), top.bottom(), w, h * 0.65);
    p.setPen(QPen(rgb(15, 15, 18), 1));
    p.setBrush(rgb(105, 108, 116));
    QPolygonF lid;
    lid << QPointF(top.left() + 8, top.top()) << QPointF(top.right() - 8, top.top()) << top.bottomRight() << top.bottomLeft();
    p.drawPolygon(lid);
    shell(p, front, rgb(62, 64, 70), 2);
    p.setPen(Qt::NoPen);
    p.setBrush(accent);
    p.drawRect(QRectF(front.left() + 6, front.top() + 5, 18, 3));
    for (int i = 0; i < 3; ++i)
        bnc(p, QPointF(front.left() + w * (0.45 + i * 0.16), front.center().y() + 1), std::min(5.0, front.height() * 0.28));
    led(p, QPointF(front.left() + 10, front.bottom() - 6), 1.2, rgb(80, 220, 120));
}

void drawSimple(QPainter &p, const QRectF &a, Look look, const QColor &accent)
{
    const double s = std::min(a.width() / 150, a.height() / 100);
    auto R = [&](double x, double y, double w, double h) {
        return QRectF(a.center().x() + (x - 75) * s, a.center().y() + (y - 50) * s, w * s, h * s);
    };
    switch (look) {
    case Look::Rcp: {
        QPolygonF body;
        body << R(52, 6, 0, 0).topLeft() << R(98, 6, 0, 0).topLeft() << R(104, 94, 0, 0).topLeft() << R(46, 94, 0, 0).topLeft();
        p.setPen(QPen(rgb(10, 10, 12), 1));
        p.setBrush(rgb(58, 60, 66));
        p.drawPolygon(body);
        screen(p, R(58, 12, 34, 18), rgb(40, 100, 170));
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 2; ++j)
                knob(p, R(62 + i * 13, 38 + j * 12, 0, 0).topLeft(), 4 * s, j ? rgb(220, 60, 50) : rgb(60, 140, 230));
        p.setPen(QPen(rgb(10, 10, 10), 3 * s));
        p.drawLine(R(75, 64, 0, 0).topLeft(), R(75, 88, 0, 0).topLeft());
        knob(p, R(75, 72, 0, 0).topLeft(), 6 * s, rgb(40, 40, 44));
        led(p, R(92, 88, 0, 0).topLeft(), 1.5 * s, rgb(240, 50, 40));
        break;
    }
    case Look::Prompter: {
        // Moniteur posé à plat et vitre semi-réfléchissante à 45°.
        shell(p, R(30, 62, 90, 14), rgb(30, 30, 34), 2 * s);
        p.setPen(QPen(rgb(120, 160, 200), 1.2));
        p.setBrush(QColor(140, 190, 240, 70));
        QPolygonF glass;
        glass << R(34, 60, 0, 0).topLeft() << R(116, 60, 0, 0).topLeft() << R(104, 14, 0, 0).topLeft() << R(46, 14, 0, 0).topLeft();
        p.drawPolygon(glass);
        p.setPen(QPen(QColor(255, 255, 255, 170), 1.4 * s));
        for (int i = 0; i < 4; ++i)
            p.drawLine(R(56, 24 + i * 8, 0, 0).topLeft(), R(94 - i * 4, 24 + i * 8, 0, 0).topLeft());
        shell(p, R(66, 76, 18, 18), rgb(22, 22, 24), 3 * s); // objectif de la caméra derrière
        break;
    }
    case Look::FieldMonitor:
        shell(p, R(20, 20, 110, 64), rgb(36, 38, 42), 6 * s);
        screen(p, R(26, 26, 84, 52), rgb(50, 90, 140));
        for (int i = 0; i < 3; ++i)
            button(p, R(114, 30 + i * 14, 10, 9), i == 0 ? rgb(240, 50, 40) : rgb(200, 200, 205), i == 0);
        break;
    case Look::Antenna:
        shell(p, R(54, 40, 42, 50), rgb(230, 232, 236), 6 * s);
        for (const double x : {60.0, 90.0}) {
            p.setPen(QPen(rgb(40, 40, 44), 4 * s, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(R(x, 40, 0, 0).topLeft(), R(x + (x < 75 ? -10 : 10), 8, 0, 0).topLeft());
        }
        led(p, R(75, 54, 0, 0).topLeft(), 2 * s, rgb(80, 220, 120));
        led(p, R(75, 64, 0, 0).topLeft(), 2 * s, rgb(240, 60, 40));
        break;
    case Look::TallyLight:
        shell(p, R(52, 30, 46, 40), rgb(30, 30, 34), 6 * s);
        led(p, R(75, 50, 0, 0).topLeft(), 12 * s, rgb(255, 40, 30));
        p.setPen(QPen(rgb(40, 40, 44), 4 * s));
        p.drawLine(R(75, 70, 0, 0).topLeft(), R(75, 92, 0, 0).topLeft());
        break;
    case Look::Nas:
        shell(p, R(46, 8, 58, 86), rgb(30, 30, 34), 4 * s);
        for (int i = 0; i < 4; ++i) {
            shell(p, R(52, 16 + i * 16, 46, 12), rgb(60, 62, 68), 1);
            led(p, R(92, 22 + i * 16, 0, 0).topLeft(), 1.2 * s, rgb(80, 200, 255));
        }
        led(p, R(75, 86, 0, 0).topLeft(), 1.8 * s, rgb(80, 200, 255));
        break;
    case Look::ButtonPad: {
        shell(p, R(28, 26, 94, 56), rgb(25, 25, 28), 5 * s);
        const QColor colors[] = {rgb(240, 70, 60), rgb(60, 200, 110), rgb(60, 140, 240), rgb(250, 190, 40),
                                 rgb(170, 90, 230), rgb(240, 240, 240)};
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 4; ++j)
                button(p, R(33 + i * 11, 31 + j * 12, 9, 9.5), colors[(i + j * 3) % 6], true);
        shell(p, R(66, 82, 18, 10), rgb(30, 30, 34), 1);
        break;
    }
    case Look::Backpack:
        shell(p, R(46, 10, 58, 84), rgb(40, 42, 46), 10 * s);
        shell(p, R(52, 46, 46, 40), rgb(55, 58, 64), 6 * s);
        screen(p, R(60, 20, 30, 16), rgb(40, 110, 200));
        for (int i = 0; i < 4; ++i) {
            p.setPen(QPen(rgb(30, 30, 32), 2.5 * s, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(R(54 + i * 14, 10, 0, 0).topLeft(), R(54 + i * 14, 0, 0, 0).topLeft());
        }
        break;
    case Look::SatDish: {
        p.setPen(QPen(rgb(80, 80, 86), 3 * s));
        p.drawLine(R(75, 60, 0, 0).topLeft(), R(75, 94, 0, 0).topLeft());
        p.drawLine(R(60, 94, 0, 0).topLeft(), R(90, 94, 0, 0).topLeft());
        QPainterPath dish;
        dish.moveTo(R(36, 20, 0, 0).topLeft());
        dish.quadTo(R(70, 90, 0, 0).topLeft(), R(118, 40, 0, 0).topLeft());
        dish.closeSubpath();
        QLinearGradient g(R(36, 20, 0, 0).topLeft(), R(118, 60, 0, 0).topLeft());
        g.setColorAt(0, rgb(245, 245, 248));
        g.setColorAt(1, rgb(170, 172, 180));
        p.setPen(QPen(rgb(100, 100, 108), 1));
        p.setBrush(g);
        p.drawPath(dish);
        p.drawLine(R(70, 46, 0, 0).topLeft(), R(96, 20, 0, 0).topLeft());
        shell(p, R(92, 14, 10, 10), rgb(60, 60, 66), 2 * s);
        break;
    }
    case Look::PowerCabinet:
        shell(p, R(40, 4, 70, 92), rgb(205, 208, 214), 3 * s);
        p.setPen(QPen(rgb(120, 122, 130), 1));
        p.drawLine(R(75, 6, 0, 0).topLeft(), R(75, 94, 0, 0).topLeft());
        for (int i = 0; i < 3; ++i) {
            p.setBrush(rgb(30, 90, 200));
            p.drawEllipse(R(48 + i * 9, 72, 7, 7));
            p.setBrush(rgb(220, 50, 40));
            p.drawEllipse(R(80 + i * 9, 72, 7, 7));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(rgb(250, 200, 0));
        {
            QPolygonF warn;
            warn << R(75, 20, 0, 0).topLeft() << R(87, 40, 0, 0).topLeft() << R(63, 40, 0, 0).topLeft();
            p.drawPolygon(warn);
        }
        break;
    default:
        drawRack(p, a, 1, Front::Leds, accent);
        break;
    }
}

} // namespace

void drawIllustration(QPainter &p, const Template &t, const QRectF &r)
{
    const Illustration ill = illustrationFor(t);
    const QColor accent = t.color.isValid() ? t.color : rgb(59, 130, 246);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    switch (ill.look) {
    case Look::StudioCamera: drawStudioCamera(p, r, accent); break;
    case Look::PtzCamera: drawPtzCamera(p, r); break;
    case Look::PtzController: drawPanel(p, r, accent, 3, false, true, true); break;
    case Look::ReplayRemote: {
        drawPanel(p, r, accent, 3, true, false, false);
        const QPointF c(r.center().x() + r.width() * 0.12, r.center().y() + r.height() * 0.12);
        p.setPen(QPen(rgb(10, 10, 12), 1));
        p.setBrush(rgb(40, 40, 44));
        p.drawEllipse(c, r.height() * 0.13, r.height() * 0.08);
        break;
    }
    case Look::Rack: drawRack(p, r, ill.units, ill.front, accent); break;
    case Look::SwitcherPanel: drawPanel(p, r, accent, 4, true, false, true); break;
    case Look::CompactSwitcher: drawPanel(p, r, accent, 3, true, false, false); break;
    case Look::Computer: drawComputer(p, r, accent); break;
    case Look::Monitor:
        drawMonitor(p, r, t.id.contains(QLatin1String("tv")) || t.id.contains(QLatin1String("tag")), false);
        break;
    case Look::Waveform: drawMonitor(p, r, false, true); break;
    case Look::AnalogMixer: drawMixer(p, r, false, false); break;
    case Look::DigitalConsole: drawMixer(p, r, true, false); break;
    case Look::LightingConsole: drawMixer(p, r, false, true); break;
    case Look::Microphone: drawMicrophone(p, r); break;
    case Look::Speakers: drawSpeakers(p, r); break;
    case Look::SmallBox: drawSmallBox(p, r, accent); break;
    default: drawSimple(p, r, ill.look, accent); break;
    }
    p.restore();
}

// ---------------------------------------------------------------------------
// Photos
// ---------------------------------------------------------------------------

QImage photoImage(const QByteArray &data)
{
    if (data.isEmpty())
        return {};
    static QHash<QByteArray, QImage> cache;
    const QByteArray key = QCryptographicHash::hash(data, QCryptographicHash::Md5);
    auto it = cache.constFind(key);
    if (it != cache.constEnd())
        return it.value();
    QImage img;
    img.loadFromData(data);
    if (cache.size() > 64)
        cache.clear();
    cache.insert(key, img);
    return img;
}

QByteArray encodePhoto(const QImage &source)
{
    if (source.isNull())
        return {};
    QImage img = source;
    const int maxSide = 640;
    if (img.width() > maxSide || img.height() > maxSide)
        img = img.scaled(maxSide, maxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    // Détourage conservé (PNG) si l'image a de la transparence, sinon JPEG plus léger.
    if (img.hasAlphaChannel())
        img.convertToFormat(QImage::Format_ARGB32).save(&buf, "PNG");
    else
        img.convertToFormat(QImage::Format_RGB32).save(&buf, "JPG", 86);
    return out;
}

namespace {

QString libraryDir()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("schema-photos"));
}

} // namespace

QByteArray libraryPhoto(const QString &templateId)
{
    QFile f(QDir(libraryDir()).filePath(templateId + QStringLiteral(".img")));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

void setLibraryPhoto(const QString &templateId, const QByteArray &data)
{
    QDir().mkpath(libraryDir());
    const QString path = QDir(libraryDir()).filePath(templateId + QStringLiteral(".img"));
    if (data.isEmpty()) {
        QFile::remove(path);
        return;
    }
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(data);
}

} // namespace mt::schema
