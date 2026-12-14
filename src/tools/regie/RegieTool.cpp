#include "tools/regie/RegieTool.h"

#include "core/Platform.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "tools/regie/ImportDialog.h"

#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHelpEvent>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTabWidget>
#include <QToolTip>
#include <QUrl>

namespace mt {

using namespace regie;

namespace {

const QColor kAccent(0xE6, 0x7E, 0x22);   // orange LEE du site
const QColor kInStock(0x27, 0xAE, 0x60);
const QColor kMissing(0xC0, 0x39, 0x2B);

const char *const kMonthNames[] = {"Janvier", "Février", "Mars",      "Avril",   "Mai",      "Juin",
                                   "Juillet", "Août",    "Septembre", "Octobre", "Novembre", "Décembre"};
const char *const kDayNames[] = {"Lun", "Mar", "Mer", "Jeu", "Ven", "Sam", "Dim"};

QString monthName(int month)
{
    return QString::fromUtf8(kMonthNames[qBound(1, month, 12) - 1]);
}

QString longDate(const QDate &d)
{
    // « vendredi 16 janvier 2026 », quel que soit la langue du système.
    return QLocale(QLocale::French, QLocale::France).toString(d, QStringLiteral("dddd d MMMM yyyy"));
}

QString shortDate(const QDate &d)
{
    return QLocale(QLocale::French, QLocale::France).toString(d, QStringLiteral("ddd d MMM"));
}

QIcon dotIcon(const QColor &c)
{
    QPixmap pm(QSize(14, 14) * qApp->devicePixelRatio());
    pm.setDevicePixelRatio(qApp->devicePixelRatio());
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawEllipse(QRectF(1, 1, 12, 12));
    return QIcon(pm);
}

// Gris équivalent (comme le « grayscale » du site pour les gélatines manquantes).
QColor desaturate(const QColor &c, double amount)
{
    const int g = qGray(c.rgb());
    return QColor(int(c.red() + (g - c.red()) * amount), int(c.green() + (g - c.green()) * amount),
                  int(c.blue() + (g - c.blue()) * amount));
}

QString localDir()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
        .filePath(QStringLiteral("regie-chauny"));
}

QLabel *statValue(const QString &text = {})
{
    auto *l = new QLabel(text);
    l->setStyleSheet(QStringLiteral("font-size: %1pt; font-weight: 800; color: %2;")
                         .arg(platform::isMobile() ? 17 : 20)
                         .arg(theme::text.name()));
    return l;
}

// Carte du tableau de bord : un bouton plat qui contient une icône, un titre et un texte.
QPushButton *menuCard(const QString &icon, const QString &title, const QString &text, bool enabled)
{
    auto *b = new QPushButton;
    b->setObjectName(QStringLiteral("RegieMenuCard"));
    b->setCursor(enabled ? Qt::PointingHandCursor : Qt::ForbiddenCursor);
    b->setEnabled(enabled);
    b->setStyleSheet(QStringLiteral(
        "#RegieMenuCard { background: %1; border: 1px solid %2; border-radius: 14px; text-align: left; }"
        "#RegieMenuCard:hover { border-color: %3; }"
        "#RegieMenuCard:disabled { background: transparent; border-style: dashed; }")
                         .arg(theme::surface.name(), theme::border.name(), kAccent.name()));
    auto *v = new QVBoxLayout(b);
    v->setContentsMargins(18, 16, 18, 16);
    v->setSpacing(6);
    auto *ic = new QLabel;
    ic->setPixmap(icons::pixmap(icon, enabled ? kAccent : theme::textMuted, 28));
    v->addWidget(ic);
    auto *t = new QLabel(title);
    t->setStyleSheet(QStringLiteral("font-size: 12pt; font-weight: 700; color: %1;")
                         .arg((enabled ? theme::text : theme::textMuted).name()));
    v->addWidget(t);
    auto *d = ui::label(text, "Muted");
    d->setWordWrap(true);
    v->addWidget(d);
    v->addStretch(1);
    for (QLabel *l : {ic, t, d})
        l->setAttribute(Qt::WA_TransparentForMouseEvents);
    b->setMinimumHeight(platform::isMobile() ? 120 : 150);
    return b;
}

} // namespace

// ---------------------------------------------------------------------------
// Outil
// ---------------------------------------------------------------------------
QString RegieTool::name() const
{
    return QObject::tr("Régie Chauny");
}

QString RegieTool::description() const
{
    return QObject::tr("Régie technique de la salle de Chauny : stock de gélatines LEE et planning de la saison.");
}

ToolPage *RegieTool::createPage(QWidget *parent)
{
    return new RegiePage(parent);
}

// ---------------------------------------------------------------------------
// Modèle et filtre du stock
// ---------------------------------------------------------------------------
GelModel::GelModel(const Database *db, Stock *stock, QObject *parent)
    : QAbstractListModel(parent)
    , m_db(db)
    , m_stock(stock)
{
}

int GelModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_db->gels.size());
}

QVariant GelModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_db->gels.size())
        return {};
    const Gel &g = m_db->gels.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return QStringLiteral("%1 %2").arg(g.ref, g.name);
    case Qt::ToolTipRole: {
        QString tip = QStringLiteral("LEE %1 — %2\n").arg(g.ref, g.name);
        tip += m_stock->inStock(g.ref) ? QObject::tr("En stock") : QObject::tr("Manquant");
        if (m_stock->isModified(g.ref))
            tip += QObject::tr(" (modifié sur cet appareil)");
        tip += QObject::tr("\nClic droit ou double-clic : changer l'état du stock");
        return tip;
    }
    case RefRole:
        return g.ref;
    case NameRole:
        return g.name;
    case ColorRole:
        return g.color;
    case InStockRole:
        return m_stock->inStock(g.ref);
    case ModifiedRole:
        return m_stock->isModified(g.ref);
    default:
        return {};
    }
}

void GelModel::stockChanged()
{
    if (!m_db->gels.isEmpty())
        emit dataChanged(index(0), index(int(m_db->gels.size()) - 1));
}

void GelFilter::setSearch(const QString &text)
{
    m_search = text.trimmed().toLower();
    invalidateFilter();
}

void GelFilter::setStockOnly(bool on)
{
    m_stockOnly = on;
    invalidateFilter();
}

bool GelFilter::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const QModelIndex i = sourceModel()->index(row, 0, parent);
    if (m_stockOnly && !i.data(GelModel::InStockRole).toBool())
        return false;
    if (m_search.isEmpty())
        return true;
    // Comme le site : la référence contient le texte (« 20 » trouve 020, 201…) ou le nom le contient.
    return i.data(GelModel::RefRole).toString().contains(m_search)
        || i.data(GelModel::NameRole).toString().toLower().contains(m_search);
}

// ---------------------------------------------------------------------------
// Carte d'une gélatine
// ---------------------------------------------------------------------------
GelDelegate::GelDelegate(bool compact, QObject *parent)
    : QStyledItemDelegate(parent)
    , m_compact(compact)
{
}

QSize GelDelegate::cardSize() const
{
    return m_compact ? QSize(104, 138) : QSize(150, 172);
}

QSize GelDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    return cardSize();
}

void GelDelegate::paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const
{
    const bool inStock = index.data(GelModel::InStockRole).toBool();
    const bool modified = index.data(GelModel::ModifiedRole).toBool();
    const QColor color = index.data(GelModel::ColorRole).value<QColor>();
    const QString ref = index.data(GelModel::RefRole).toString();
    const QString name = index.data(GelModel::NameRole).toString();

    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const QRectF card = QRectF(opt.rect).adjusted(4, 4, -4, -4);
    const bool hover = opt.state & QStyle::State_MouseOver;
    const bool selected = opt.state & QStyle::State_Selected;
    p->setPen(QPen(selected ? kAccent : inStock ? kInStock : (hover ? theme::textMuted : theme::border),
                   inStock || selected ? 2.0 : 1.0));
    p->setBrush(hover ? theme::surfaceRaised : theme::surface);
    p->drawRoundedRect(card, 10, 10);

    // Gélatine manquante : estompée et presque grise (comme sur le site).
    if (!inStock)
        p->setOpacity(0.6);
    const int sw = m_compact ? 42 : 56;
    const QRectF swatch(card.center().x() - sw / 2.0, card.top() + (m_compact ? 10 : 14), sw, sw);
    p->setPen(QPen(QColor(0x55, 0x55, 0x55), 3));
    p->setBrush(inStock ? color : desaturate(color, 0.8));
    p->drawEllipse(swatch);

    QFont f = opt.font;
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * (m_compact ? 1.05 : 1.25));
    p->setFont(f);
    p->setPen(theme::text);
    QRectF line(card.left() + 6, swatch.bottom() + 6, card.width() - 12, QFontMetricsF(f).height());
    p->drawText(line, Qt::AlignCenter, ref);

    QFont nf = opt.font;
    nf.setPointSizeF(nf.pointSizeF() * (m_compact ? 0.85 : 0.95));
    p->setFont(nf);
    p->setPen(theme::textMuted);
    line = QRectF(line.left(), line.bottom() + 2, line.width(), QFontMetricsF(nf).height());
    p->drawText(line, Qt::AlignCenter, QFontMetricsF(nf).elidedText(name, Qt::ElideRight, line.width()));

    // État : « EN STOCK » / « MANQUANT ».
    p->setOpacity(1.0);
    QFont sf = opt.font;
    sf.setBold(true);
    sf.setPointSizeF(sf.pointSizeF() * 0.78);
    p->setFont(sf);
    const QString status = inStock ? QObject::tr("EN STOCK") : QObject::tr("MANQUANT");
    const qreal pw = QFontMetricsF(sf).horizontalAdvance(status) + 16;
    const qreal ph = QFontMetricsF(sf).height() + 6;
    const QRectF pill(card.center().x() - pw / 2, card.bottom() - ph - (m_compact ? 8 : 12), pw, ph);
    QColor bg = inStock ? kInStock : kMissing;
    bg.setAlpha(inStock ? 60 : 50);
    p->setPen(Qt::NoPen);
    p->setBrush(bg);
    p->drawRoundedRect(pill, ph / 2, ph / 2);
    p->setPen(inStock ? kInStock.lighter(130) : kMissing.lighter(150));
    p->drawText(pill, Qt::AlignCenter, status);

    // Modifié sur cet appareil : petit point orange dans le coin.
    if (modified) {
        p->setPen(Qt::NoPen);
        p->setBrush(kAccent);
        p->drawEllipse(QRectF(card.right() - 14, card.top() + 6, 8, 8));
    }
    p->restore();
}

// ---------------------------------------------------------------------------
// Calendrier
// ---------------------------------------------------------------------------
SeasonCalendar::SeasonCalendar(const Database *db, QWidget *parent)
    : QWidget(parent)
    , m_db(db)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void SeasonCalendar::setMonth(int year, int month)
{
    m_year = year;
    m_month = month;
    update();
    updateGeometry();
}

int SeasonCalendar::firstOffset() const
{
    return QDate(m_year, m_month, 1).dayOfWeek() - 1; // lundi = 0
}

int SeasonCalendar::rows() const
{
    return (firstOffset() + QDate(m_year, m_month, 1).daysInMonth() + 6) / 7;
}

int SeasonCalendar::headerHeight() const
{
    return fontMetrics().height() + 10;
}

QSize SeasonCalendar::sizeHint() const
{
    return platform::isMobile() ? QSize(360, 380) : QSize(7 * 120, headerHeight() + 6 * 96);
}

QSize SeasonCalendar::minimumSizeHint() const
{
    return QSize(7 * 40, headerHeight() + rows() * 48);
}

QRect SeasonCalendar::cellRect(int index) const
{
    const int col = index % 7;
    const int row = index / 7;
    const double w = width() / 7.0;
    const double h = (height() - headerHeight()) / double(rows());
    return QRectF(col * w, headerHeight() + row * h, w, h).toAlignedRect().adjusted(2, 2, -2, -2);
}

QDate SeasonCalendar::dateAt(const QPoint &pos) const
{
    const int days = QDate(m_year, m_month, 1).daysInMonth();
    for (int d = 1; d <= days; ++d)
        if (cellRect(firstOffset() + d - 1).contains(pos))
            return QDate(m_year, m_month, d);
    return {};
}

void SeasonCalendar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool compact = width() < 7 * 80;
    const double w = width() / 7.0;

    QFont hf = font();
    hf.setBold(true);
    p.setFont(hf);
    p.setPen(theme::textMuted);
    for (int i = 0; i < 7; ++i)
        p.drawText(QRectF(i * w, 0, w, headerHeight()), Qt::AlignCenter, QString::fromUtf8(kDayNames[i]));

    const QDate today = QDate::currentDate();
    const int days = QDate(m_year, m_month, 1).daysInMonth();
    const int offset = firstOffset();
    QFont chipFont = font();
    chipFont.setPointSizeF(chipFont.pointSizeF() * (compact ? 0.72 : 0.85));
    chipFont.setBold(true);
    const QFontMetricsF cfm(chipFont);

    for (int i = 0; i < rows() * 7; ++i) {
        const QRect r = cellRect(i);
        const int day = i - offset + 1;
        if (day < 1 || day > days) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(theme::surface.red(), theme::surface.green(), theme::surface.blue(), 90));
            p.drawRoundedRect(r, 6, 6);
            continue;
        }
        const QDate date(m_year, m_month, day);
        const bool isToday = date == today;
        p.setPen(QPen(isToday ? kAccent : theme::border, isToday ? 2 : 1));
        p.setBrush(theme::surface);
        p.drawRoundedRect(r, 6, 6);

        p.setFont(hf);
        const QRectF num(r.left() + 6, r.top() + 3, r.width() - 12, fontMetrics().height() + 2);
        if (isToday) {
            const double s = num.height();
            p.setPen(Qt::NoPen);
            p.setBrush(kAccent);
            p.drawEllipse(QRectF(num.left() - 3, num.top(), s, s));
            p.setPen(Qt::white);
            p.drawText(QRectF(num.left() - 3, num.top(), s, s), Qt::AlignCenter, QString::number(day));
        } else {
            p.setPen(theme::text);
            p.drawText(num, Qt::AlignLeft | Qt::AlignVCenter, QString::number(day));
        }

        // Pastilles des événements : couleur du type, titre tronqué.
        const QList<Event> evs = m_db->eventsOn(date);
        double y = num.bottom() + 3;
        const double chipH = cfm.height() + (compact ? 2 : 4);
        p.setFont(chipFont);
        for (int k = 0; k < evs.size(); ++k) {
            const QRectF chip(r.left() + 3, y, r.width() - 6, chipH);
            if (chip.bottom() > r.bottom() - 2) {
                // Plus de place : « +2 ».
                p.setPen(theme::textMuted);
                p.drawText(QRectF(r.left(), r.bottom() - chipH, r.width() - 6, chipH), Qt::AlignRight | Qt::AlignVCenter,
                           QStringLiteral("+%1").arg(evs.size() - k));
                break;
            }
            const EventType t = m_db->type(evs.at(k).type);
            p.setPen(Qt::NoPen);
            p.setBrush(t.color.isValid() ? t.color : theme::textMuted);
            p.drawRoundedRect(chip, 4, 4);
            p.setPen(Qt::white);
            const QRectF tr = chip.adjusted(compact ? 2 : 5, 0, compact ? -2 : -5, 0);
            p.drawText(tr, Qt::AlignLeft | Qt::AlignVCenter,
                       cfm.elidedText(evs.at(k).title, compact ? Qt::ElideNone : Qt::ElideRight, tr.width()));
            y += chipH + 2;
        }
    }
}

bool SeasonCalendar::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        auto *he = static_cast<QHelpEvent *>(e);
        const QDate d = dateAt(he->pos());
        QStringList lines;
        if (d.isValid()) {
            for (const Event &ev : m_db->eventsOn(d))
                lines << QStringLiteral("• %1 (%2)").arg(ev.title, m_db->type(ev.type).name);
        }
        if (lines.isEmpty())
            QToolTip::hideText();
        else
            QToolTip::showText(he->globalPos(), longDate(d) + QLatin1Char('\n') + lines.join(QLatin1Char('\n')), this);
        return true;
    }
    return QWidget::event(e);
}

void SeasonCalendar::mouseReleaseEvent(QMouseEvent *e)
{
    const QDate d = dateAt(e->position().toPoint());
    if (d.isValid())
        emit dayClicked(d);
    QWidget::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------------------
// Page
// ---------------------------------------------------------------------------
RegiePage::RegiePage(QWidget *parent, bool showHeader)
    : ToolPage(parent)
{
    setObjectName(QStringLiteral("PageRoot"));
    m_base = Database::load(Database::resourcePath(), &m_loadError);
    m_db = std::make_unique<Database>(m_base);
    m_user = std::make_unique<UserEvents>();
    m_db->addEvents(m_user->events());
    m_stock = std::make_unique<Stock>(m_db.get());

    const bool mobile = platform::isMobile();
    auto *root = new QVBoxLayout(this);
    if (mobile)
        root->setContentsMargins(10, 10, 10, 8);
    else
        root->setContentsMargins(28, 24, 28, 20);
    root->setSpacing(mobile ? 10 : 16);
    if (!mobile && showHeader)
        root->addLayout(ui::pageHeader(QStringLiteral("regie/spot"), kAccent, tr("Régie Chauny"),
                                       tr("Régie technique de la salle de spectacle de Chauny : stock de gélatines "
                                          "LEE et planning de la saison. Même base de données que le site.")));
    if (!m_loadError.isEmpty()) {
        auto *warn = ui::label(m_loadError, "WarningBox");
        warn->setWordWrap(true);
        root->addWidget(warn);
    }

    m_tabs = new QTabWidget;
    m_tabs->setDocumentMode(true);
    m_tabs->addTab(buildDashboard(), icons::icon(QStringLiteral("home"), theme::text),
                   mobile ? tr("Accueil") : tr("Tableau de bord"));
    m_tabs->addTab(buildStock(), icons::icon(QStringLiteral("palette"), theme::text),
                   mobile ? tr("Stock") : tr("Stock gélatines"));
    m_tabs->addTab(buildPlanning(), icons::icon(QStringLiteral("regie/calendar"), theme::text),
                   mobile ? tr("Planning") : tr("Planning saison"));
    root->addWidget(m_tabs, 1);

    refreshStock();
    refreshDashboard();
    const QDate start = defaultMonth(*m_db, QDate::currentDate());
    showMonth(start.year(), start.month());
}

RegiePage::~RegiePage() = default;

QDate RegiePage::defaultMonth(const Database &db, const QDate &today)
{
    if (db.inSeason(today))
        return QDate(today.year(), today.month(), 1);
    for (const Event &e : db.events)
        if (db.inSeason(e.date) && e.date >= today)
            return QDate(e.date.year(), e.date.month(), 1);
    for (const Event &e : db.events)
        if (db.inSeason(e.date))
            return QDate(e.date.year(), e.date.month(), 1);
    return db.seasonStart();
}

// --- Tableau de bord --------------------------------------------------------
QWidget *RegiePage::buildDashboard()
{
    const bool mobile = platform::isMobile();
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    platform::enableTouchScrolling(scroll);
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("PageRoot"));
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, mobile ? 8 : 16, 0, 8);
    v->setSpacing(mobile ? 12 : 18);

    // Bandeau d'accueil (la « hero section » du site).
    auto *hero = new QFrame;
    hero->setObjectName(QStringLiteral("RegieHero"));
    hero->setStyleSheet(QStringLiteral("#RegieHero { border-radius: 16px; border: 1px solid %1;"
                                       " background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #000000, stop:1 #2c3e50); }"
                                       "#RegieHero QLabel { background: transparent; }")
                            .arg(theme::border.name()));
    auto *hv = new QVBoxLayout(hero);
    hv->setContentsMargins(mobile ? 16 : 32, mobile ? 18 : 30, mobile ? 16 : 32, mobile ? 18 : 30);
    hv->setSpacing(10);
    auto *logo = new QLabel;
    logo->setPixmap(QIcon(QStringLiteral(":/web/regie-chauny/chauny.png")).pixmap(mobile ? 56 : 72, mobile ? 56 : 72));
    logo->setAlignment(Qt::AlignCenter);
    hv->addWidget(logo);
    auto *title = new QLabel(tr("Gestion du parc lumière"));
    title->setAlignment(Qt::AlignCenter);
    title->setWordWrap(true);
    title->setStyleSheet(QStringLiteral("font-size: %1pt; font-weight: 800; color: #ffffff;").arg(mobile ? 18 : 24));
    hv->addWidget(title);
    auto *sub = new QLabel(tr("Bienvenue sur l'outil technique de la salle de spectacle de Chauny. Gérez vos "
                              "consommables et préparez vos plans de feux."));
    sub->setAlignment(Qt::AlignCenter);
    sub->setWordWrap(true);
    sub->setStyleSheet(QStringLiteral("color: #bdc3c7;"));
    hv->addWidget(sub);
    auto *heroButtons = new QHBoxLayout;
    heroButtons->addStretch(1);
    auto *toStock = ui::button(tr("Accéder au stock"), QStringLiteral("palette"), true);
    connect(toStock, &QPushButton::clicked, this, [this] { showStock(false); });
    heroButtons->addWidget(toStock);
    if (!mobile) {
        auto *site = ui::button(tr("Ouvrir le site web"), QStringLiteral("external"));
        site->setToolTip(tr("Ouvre la version web (mêmes pages, même base de données) dans le navigateur"));
        connect(site, &QPushButton::clicked, this, &RegiePage::openWebSite);
        heroButtons->addWidget(site);
    }
    heroButtons->addStretch(1);
    hv->addLayout(heroButtons);
    v->addWidget(hero);

    // Chiffres clés.
    auto *stats = new QGridLayout;
    stats->setSpacing(mobile ? 8 : 14);
    auto statCard = [&](const QString &caption, QLabel *value, QLabel *extra) {
        auto *c = new QFrame;
        c->setObjectName(QStringLiteral("Card"));
        auto *cv = new QVBoxLayout(c);
        cv->setContentsMargins(16, 12, 16, 12);
        cv->setSpacing(2);
        cv->addWidget(ui::label(caption, "Muted"));
        value->setWordWrap(true);
        cv->addWidget(value);
        if (extra)
            cv->addWidget(extra);
        cv->addStretch(1);
        return c;
    };
    m_statStock = statValue();
    m_statEvents = statValue();
    m_statNext = statValue();
    m_statNextDate = ui::label(QString(), "Muted");
    m_statNextDate->setWordWrap(true);
    QFrame *cStock = statCard(tr("Gélatines en stock"), m_statStock, nullptr);
    QFrame *cEvents = statCard(tr("Événements de la saison %1").arg(m_db->seasonLabel()), m_statEvents, nullptr);
    QFrame *cNext = statCard(tr("Prochain événement"), m_statNext, m_statNextDate);
    if (mobile) {
        stats->addWidget(cStock, 0, 0);
        stats->addWidget(cEvents, 0, 1);
        stats->addWidget(cNext, 1, 0, 1, 2);
    } else {
        stats->addWidget(cStock, 0, 0);
        stats->addWidget(cEvents, 0, 1);
        stats->addWidget(cNext, 0, 2);
    }
    v->addLayout(stats);

    // Les trois cartes du site.
    auto *cards = new QGridLayout;
    cards->setSpacing(mobile ? 8 : 14);
    auto *cardStock = menuCard(QStringLiteral("palette"), tr("Stock gélatines"),
                               tr("Inventaire complet des filtres LEE. Vérifiez les disponibilités pour vos projecteurs."),
                               true);
    auto *cardLamps = menuCard(QStringLiteral("regie/bulb"), tr("Inventaire lampes"),
                               tr("Gestion des ampoules HMI, tungstène et LED. (Module en construction)"), false);
    auto *cardPlanning = menuCard(QStringLiteral("regie/calendar"), tr("Planning salle"),
                                  tr("Disponibilité du plateau et calendrier des maintenances techniques."), true);
    connect(cardStock, &QPushButton::clicked, this, [this] { showStock(false); });
    connect(cardPlanning, &QPushButton::clicked, this, [this] { m_tabs->setCurrentIndex(2); });
    if (mobile) {
        cards->addWidget(cardStock, 0, 0);
        cards->addWidget(cardPlanning, 0, 1);
        cards->addWidget(cardLamps, 1, 0, 1, 2);
    } else {
        cards->addWidget(cardStock, 0, 0);
        cards->addWidget(cardLamps, 0, 1);
        cards->addWidget(cardPlanning, 0, 2);
    }
    v->addLayout(cards);

    // Prochains événements.
    v->addWidget(ui::label(tr("PROCHAINS ÉVÉNEMENTS"), "SectionTitle"));
    m_upcoming = new QListWidget;
    m_upcoming->setFrameShape(QFrame::NoFrame);
    m_upcoming->setObjectName(QStringLiteral("Card"));
    m_upcoming->setMinimumHeight(mobile ? 150 : 180);
    m_upcoming->setFocusPolicy(Qt::NoFocus);
    m_upcoming->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_upcoming->setTextElideMode(Qt::ElideRight);
    connect(m_upcoming, &QListWidget::itemActivated, this, [this](QListWidgetItem *it) {
        const QDate d = it->data(Qt::UserRole).toDate();
        if (d.isValid()) {
            showMonth(d.year(), d.month());
            m_tabs->setCurrentIndex(2);
        }
    });
    v->addWidget(m_upcoming);

    auto *footer = ui::label(tr("Service technique — Salle de spectacle de Chauny"), "Muted");
    footer->setAlignment(Qt::AlignCenter);
    v->addWidget(footer);
    v->addStretch(1);

    scroll->setWidget(page);
    return scroll;
}

void RegiePage::refreshDashboard()
{
    m_statStock->setText(QStringLiteral("%1 / %2").arg(m_stock->count()).arg(m_db->gels.size()));
    m_statEvents->setText(QString::number(m_db->events.size()));
    const QDate today = QDate::currentDate();
    const QList<Event> next = m_db->upcoming(today, 6);
    if (next.isEmpty()) {
        m_statNext->setText(tr("Aucun"));
        m_statNextDate->setText(m_db->events.isEmpty() || today < m_db->seasonStart()
                                    ? tr("Le planning est vide.")
                                    : tr("La saison %1 est terminée.").arg(m_db->seasonLabel()));
    } else {
        m_statNext->setText(next.first().title);
        const qint64 days = today.daysTo(next.first().date);
        m_statNextDate->setText(longDate(next.first().date)
                                + (days == 0   ? tr(" — aujourd'hui")
                                   : days == 1 ? tr(" — demain")
                                               : tr(" — dans %1 jours").arg(days)));
    }
    m_upcoming->clear();
    if (next.isEmpty()) {
        // Saison passée : on montre les derniers événements de la base.
        auto *it = new QListWidgetItem(tr("Plus d'événement à venir. Derniers événements de la saison :"));
        it->setFlags(Qt::NoItemFlags);
        m_upcoming->addItem(it);
    }
    const QList<Event> list = next.isEmpty() ? m_db->events.mid(qMax<qsizetype>(0, m_db->events.size() - 5)) : next;
    for (const Event &e : list) {
        const EventType t = m_db->type(e.type);
        auto *it = new QListWidgetItem(dotIcon(t.color.isValid() ? t.color : theme::textMuted),
                                       QStringLiteral("%1   ·   %2   (%3)").arg(longDate(e.date), e.title, t.name));
        it->setData(Qt::UserRole, e.date);
        m_upcoming->addItem(it);
    }
}

// --- Stock ------------------------------------------------------------------
QWidget *RegiePage::buildStock()
{
    const bool mobile = platform::isMobile();
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, mobile ? 8 : 14, 0, 0);
    v->setSpacing(10);

    auto *filters = new QHBoxLayout;
    filters->setSpacing(8);
    m_search = new QLineEdit;
    m_search->setObjectName(QStringLiteral("SearchField"));
    m_search->setPlaceholderText(tr("Rechercher (ex : 204, Blue)…"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(icons::icon(QStringLiteral("search"), theme::textMuted), QLineEdit::LeadingPosition);
    filters->addWidget(m_search, 1);
    m_btnAll = ui::button(mobile ? tr("Tout") : tr("Tout voir"));
    m_btnStock = ui::button(mobile ? tr("En stock") : tr("En stock uniquement"));
    auto *group = new QButtonGroup(page);
    for (QPushButton *b : {m_btnAll, m_btnStock}) {
        b->setCheckable(true);
        // Filtre actif en orange, comme le bouton « active » du site.
        b->setStyleSheet(QStringLiteral("QPushButton:checked { background: rgba(230,126,34,0.22); border-color: %1; color: %2; }")
                             .arg(kAccent.name(), theme::text.name()));
        group->addButton(b);
        filters->addWidget(b);
    }
    m_btnAll->setChecked(true);
    v->addLayout(filters);

    auto *infoRow = new QHBoxLayout;
    m_count = new QLabel;
    m_count->setStyleSheet(QStringLiteral("color: %1; font-weight: 700;").arg(theme::textMuted.name()));
    infoRow->addWidget(m_count);
    infoRow->addStretch(1);
    m_localInfo = ui::label(QString(), "Muted");
    infoRow->addWidget(m_localInfo);
    m_resetStock = ui::button(tr("Rétablir"), QStringLiteral("undo"));
    m_resetStock->setToolTip(tr("Revenir au stock de la base de données (annule les changements faits ici)"));
    infoRow->addWidget(m_resetStock);
    auto *copy = ui::iconButton(QStringLiteral("copy"), tr("Copier la liste du stock (à recopier dans data.js)"));
    infoRow->addWidget(copy);
    v->addLayout(infoRow);

    m_model = new GelModel(m_db.get(), m_stock.get(), this);
    m_filter = new GelFilter(this);
    m_filter->setSourceModel(m_model);
    m_gelView = new QListView;
    auto *delegate = new GelDelegate(mobile, m_gelView);
    m_gelView->setItemDelegate(delegate);
    m_gelView->setModel(m_filter);
    m_gelView->setViewMode(QListView::IconMode);
    m_gelView->setResizeMode(QListView::Adjust);
    m_gelView->setMovement(QListView::Static);
    m_gelView->setUniformItemSizes(true);
    m_gelView->setGridSize(delegate->cardSize() + QSize(6, 6));
    m_gelView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_gelView->setMouseTracking(true);
    m_gelView->setFrameShape(QFrame::NoFrame);
    m_gelView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_gelView->setStyleSheet(QStringLiteral("QListView { background: transparent; }"));
    platform::enableTouchScrolling(m_gelView);
    v->addWidget(m_gelView, 1);

    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &t) {
        m_filter->setSearch(t);
        refreshStock();
    });
    connect(m_btnAll, &QPushButton::clicked, this, [this] { setStockOnly(false); });
    connect(m_btnStock, &QPushButton::clicked, this, [this] { setStockOnly(true); });
    connect(m_gelView, &QListView::customContextMenuRequested, this, &RegiePage::stockMenu);
    connect(m_gelView, &QListView::doubleClicked, this,
            [this](const QModelIndex &i) { toggleStock(i.data(GelModel::RefRole).toString()); });
    connect(m_resetStock, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Rétablir le stock"),
                                  tr("Annuler les changements de stock faits sur cet appareil et revenir à la base ?"))
            != QMessageBox::Yes)
            return;
        m_stock->resetLocalChanges();
        m_model->stockChanged();
        refreshStock();
        refreshDashboard();
    });
    connect(copy, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(m_stock->exportList());
        m_localInfo->setText(tr("Liste copiée ✓"));
    });
    return page;
}

void RegiePage::setStockOnly(bool on)
{
    (on ? m_btnStock : m_btnAll)->setChecked(true);
    m_filter->setStockOnly(on);
    refreshStock();
}

void RegiePage::showStock(bool stockOnly)
{
    setStockOnly(stockOnly);
    m_tabs->setCurrentIndex(1);
    if (!platform::isMobile())
        m_search->setFocus();
}

void RegiePage::toggleStock(const QString &ref)
{
    if (ref.isEmpty())
        return;
    m_stock->setInStock(ref, !m_stock->inStock(ref));
    m_model->stockChanged();
    m_filter->invalidate();
    refreshStock();
    refreshDashboard();
}

void RegiePage::stockMenu(const QPoint &pos)
{
    const QModelIndex i = m_gelView->indexAt(pos);
    if (!i.isValid())
        return;
    const QString ref = i.data(GelModel::RefRole).toString();
    const bool in = i.data(GelModel::InStockRole).toBool();
    QMenu menu(this);
    menu.addAction(in ? tr("Marquer « manquant »") : tr("Marquer « en stock »"), this, [this, ref] { toggleStock(ref); });
    if (m_stock->isModified(ref))
        menu.addAction(tr("Revenir à l'état de la base"), this, [this, ref] {
            m_stock->setInStock(ref, m_db->inBaseStock(ref));
            m_model->stockChanged();
            m_filter->invalidate();
            refreshStock();
            refreshDashboard();
        });
    menu.addSeparator();
    menu.addAction(tr("Copier « LEE %1 »").arg(ref), this,
                   [ref] { QApplication::clipboard()->setText(QStringLiteral("LEE %1").arg(ref)); });
    menu.exec(m_gelView->viewport()->mapToGlobal(pos));
}

void RegiePage::refreshStock()
{
    const int n = m_filter->rowCount();
    m_count->setText(tr("%1 gélatine(s) trouvée(s)").arg(n));
    const bool local = m_stock->hasLocalChanges();
    m_resetStock->setVisible(local);
    m_localInfo->setText(local ? tr("● Stock modifié sur cet appareil") : QString());
    m_localInfo->setStyleSheet(local ? QStringLiteral("color: %1;").arg(kAccent.name()) : QString());
}

// --- Planning ---------------------------------------------------------------
QWidget *RegiePage::buildPlanning()
{
    const bool mobile = platform::isMobile();
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, mobile ? 8 : 14, 0, 0);
    v->setSpacing(10);

    auto *top = new QHBoxLayout;
    top->setSpacing(6);
    auto *prev = ui::iconButton(QStringLiteral("skip-back"), tr("Mois précédent"));
    auto *next = ui::iconButton(QStringLiteral("skip-forward"), tr("Mois suivant"));
    m_monthCombo = new QComboBox;
    for (int i = 0; i < 12; ++i)
        m_monthCombo->addItem(QString(), m_db->seasonStart().addMonths(i));
    refreshMonthCombo();
    top->addWidget(prev);
    top->addWidget(m_monthCombo, mobile ? 1 : 0);
    top->addWidget(next);
    if (!mobile) {
        auto *title = ui::label(tr("Planning saison %1").arg(m_db->seasonLabel()), "SectionTitle");
        top->addSpacing(12);
        top->addWidget(title);
    }
    top->addStretch(mobile ? 0 : 1);
    // Import d'un emploi du temps (PDF) : lu automatiquement, vérifié dans un aperçu.
    m_importBtn = mobile ? ui::iconButton(QStringLiteral("upload"), tr("Importer un emploi du temps (PDF)"))
                         : ui::button(tr("Importer un PDF"), QStringLiteral("upload"), true);
    m_importBtn->setToolTip(tr("Envoyer un emploi du temps en PDF : les dates et les titres sont lus "
                               "automatiquement et ajoutés au planning après vérification"));
    connect(m_importBtn, &QPushButton::clicked, this, &RegiePage::importSchedule);
    m_importedBtn = mobile ? ui::iconButton(QStringLiteral("undo"), tr("Événements importés"))
                           : ui::button(tr("Importés"), QStringLiteral("undo"));
    connect(m_importedBtn, &QPushButton::clicked, this, &RegiePage::importedMenu);
    top->addWidget(m_importBtn);
    top->addWidget(m_importedBtn);
    refreshMonthCombo();  // visibilité du bouton « Importés »
    v->addLayout(top);

    // Légende des types (couleurs du site).
    auto *legend = new QHBoxLayout;
    legend->setSpacing(mobile ? 8 : 14);
    for (const EventType &t : m_db->types) {
        auto *l = new QLabel(QStringLiteral("<span style='color:%1; font-size:14pt;'>●</span> %2")
                                 .arg(t.color.name(), t.name.toHtmlEscaped()));
        l->setTextFormat(Qt::RichText);
        legend->addWidget(l);
    }
    legend->addStretch(1);
    v->addLayout(legend);

    if (!m_db->warnings.isEmpty()) {
        auto *warn = ui::label(tr("Lignes du planning ignorées : %1").arg(m_db->warnings.join(QStringLiteral(" ; "))),
                               "WarningBox");
        warn->setWordWrap(true);
        v->addWidget(warn);
    }

    m_calendar = new SeasonCalendar(m_db.get());
    auto *side = new QWidget;
    auto *sv = new QVBoxLayout(side);
    sv->setContentsMargins(mobile ? 0 : 6, 0, 0, 0);
    m_monthSummary = ui::label(QString(), "SectionTitle");
    sv->addWidget(m_monthSummary);
    m_monthList = new QListWidget;
    m_monthList->setObjectName(QStringLiteral("Card"));
    m_monthList->setFrameShape(QFrame::NoFrame);
    m_monthList->setWordWrap(true);
    m_monthList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_monthList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_monthList, &QListWidget::customContextMenuRequested, this, &RegiePage::monthMenu);
    platform::enableTouchScrolling(m_monthList);
    sv->addWidget(m_monthList, 1);

    auto *split = new QSplitter(mobile ? Qt::Vertical : Qt::Horizontal);
    split->setChildrenCollapsible(false);
    split->addWidget(m_calendar);
    split->addWidget(side);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    if (!mobile)
        side->setMinimumWidth(260);
    v->addWidget(split, 1);

    connect(prev, &QPushButton::clicked, this, [this] {
        m_monthCombo->setCurrentIndex(qMax(0, m_monthCombo->currentIndex() - 1));
    });
    connect(next, &QPushButton::clicked, this, [this] {
        m_monthCombo->setCurrentIndex(qMin(m_monthCombo->count() - 1, m_monthCombo->currentIndex() + 1));
    });
    connect(m_monthCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        const QDate d = m_monthCombo->currentData().toDate();
        m_calendar->setMonth(d.year(), d.month());
        refreshMonth();
    });
    connect(m_calendar, &SeasonCalendar::dayClicked, this, [this](const QDate &d) {
        for (int i = 0; i < m_monthList->count(); ++i)
            if (m_monthList->item(i)->data(Qt::UserRole).toDate() == d) {
                m_monthList->setCurrentRow(i);
                m_monthList->scrollToItem(m_monthList->item(i));
                return;
            }
        m_monthList->clearSelection();
    });
    return page;
}

void RegiePage::showMonth(int year, int month)
{
    for (int i = 0; i < m_monthCombo->count(); ++i) {
        const QDate d = m_monthCombo->itemData(i).toDate();
        if (d.year() == year && d.month() == month) {
            if (m_monthCombo->currentIndex() == i) {
                m_calendar->setMonth(year, month);
                refreshMonth();
            } else {
                m_monthCombo->setCurrentIndex(i);
            }
            return;
        }
    }
    // Mois hors de la saison : affiché quand même (sans entrée dans la liste).
    m_calendar->setMonth(year, month);
    refreshMonth();
}

void RegiePage::refreshMonth()
{
    const QList<Event> evs = m_db->eventsInMonth(m_calendar->year(), m_calendar->month());
    m_monthSummary->setText(QStringLiteral("%1 %2 — %3")
                                .arg(monthName(m_calendar->month()).toUpper())
                                .arg(m_calendar->year())
                                .arg(evs.isEmpty() ? tr("aucun événement")
                                     : evs.size() == 1 ? tr("1 événement")
                                                       : tr("%1 événements").arg(evs.size())));
    m_monthList->clear();
    for (const Event &e : evs) {
        const EventType t = m_db->type(e.type);
        QString kind = t.name.isEmpty() ? e.type : t.name;
        if (!e.batch.isEmpty())
            kind += tr(" · importé");
        auto *it = new QListWidgetItem(dotIcon(t.color.isValid() ? t.color : theme::textMuted),
                                       QStringLiteral("%1 — %2\n%3").arg(shortDate(e.date), e.title, kind));
        it->setData(Qt::UserRole, e.date);
        it->setData(Qt::UserRole + 1, e.title);
        it->setData(Qt::UserRole + 2, e.type);
        it->setData(Qt::UserRole + 3, e.batch);
        if (!e.batch.isEmpty())
            it->setToolTip(tr("Ajouté par import d'emploi du temps (clic droit pour le supprimer)"));
        m_monthList->addItem(it);
    }
}

void RegiePage::refreshMonthCombo()
{
    for (int i = 0; i < m_monthCombo->count(); ++i) {
        const QDate d = m_monthCombo->itemData(i).toDate();
        const int count = int(m_db->eventsInMonth(d.year(), d.month()).size());
        m_monthCombo->setItemText(i, QStringLiteral("%1 %2%3")
                                         .arg(monthName(d.month()))
                                         .arg(d.year())
                                         .arg(count ? QStringLiteral("  (%1)").arg(count) : QString()));
    }
    if (m_importedBtn) {
        m_importedBtn->setVisible(!m_user->isEmpty());
        m_importedBtn->setText(platform::isMobile() ? QString()
                                                    : tr("Importés (%1)").arg(m_user->events().size()));
    }
}

void RegiePage::reloadEvents()
{
    const QList<Event> base = m_base.events;
    m_db->events = base;
    m_db->addEvents(m_user->events());
    refreshMonthCombo();
    m_calendar->update();
    refreshMonth();
    refreshDashboard();
}

// --- Import d'un emploi du temps ---------------------------------------------
void RegiePage::importSchedule()
{
    const QString filter = pdfSupported() ? tr("Emploi du temps (*.pdf *.txt *.csv);;PDF (*.pdf);;Tous les fichiers (*)")
                                          : tr("Texte (*.txt *.csv);;Tous les fichiers (*)");
    QSettings st;
    const QString dir = st.value(QStringLiteral("regie/importDir"),
                                 QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                            .toString();
    const QString path = QFileDialog::getOpenFileName(this, tr("Envoyer un emploi du temps"), dir, filter);
    if (path.isEmpty())
        return;
    if (!path.startsWith(QLatin1String("content:")))
        st.setValue(QStringLiteral("regie/importDir"), QFileInfo(path).absolutePath());
    openImportDialog(path, true);
}

regie::ImportDialog *RegiePage::openImportDialog(const QString &path, bool exec)
{
    ScheduleText doc;
    QString error;
    QString notice;
    if (!readScheduleFile(path, &doc, &error)) {
        if (exec && !error.contains(QLatin1String("Qt PDF"))) {
            QMessageBox::warning(this, tr("Importer un emploi du temps"), error);
            return nullptr;
        }
        notice = error;
    } else if (doc.scanned) {
        notice = tr("Ce PDF ne contient pas de texte : c'est sans doute une image scannée, que le logiciel ne sait "
                    "pas lire. Demandez si possible le PDF d'origine (exporté depuis Word, Excel…), ou collez le "
                    "texte de l'emploi du temps dans la zone ci-dessous puis « Relire ce texte ».");
    }
    QString name = QFileInfo(path).fileName();
    if (path.startsWith(QLatin1String("content:")))
        name = QUrl::fromPercentEncoding(name.toUtf8()).section(QLatin1Char('/'), -1);
    if (doc.pages > 0)
        name += doc.pages == 1 ? tr(" (1 page)") : tr(" (%1 pages)").arg(doc.pages);
    auto *dlg = new ImportDialog(*m_db, doc.text, name, notice, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose, exec);
    if (!exec)
        return dlg;
    if (dlg->exec() == QDialog::Accepted) {
        const QList<Event> events = dlg->selectedEvents();
        if (!events.isEmpty()) {
            addImportedEvents(events);
            m_tabs->setCurrentIndex(2);
            showMonth(events.first().date.year(), events.first().date.month());
            QMessageBox::information(this, tr("Importer un emploi du temps"),
                                     tr("%n événement(s) ajouté(s) au planning.\n\nPour revenir en arrière : "
                                        "bouton « Importés » → « Annuler le dernier import ».",
                                        nullptr, int(events.size())));
        }
    }
    return nullptr;
}

QString RegiePage::addImportedEvents(const QList<Event> &events)
{
    if (events.isEmpty())
        return {};
    const QString batch = m_user->add(events);
    reloadEvents();
    return batch;
}

bool RegiePage::undoLastImport(bool confirm)
{
    const QString batch = m_user->lastBatch();
    if (batch.isEmpty())
        return false;
    const int n = m_user->batchSize(batch);
    if (confirm
        && QMessageBox::question(this, tr("Annuler le dernier import"),
                                 tr("Retirer du planning les %n événement(s) du dernier import ?", nullptr, n))
               != QMessageBox::Yes)
        return false;
    m_user->removeBatch(batch);
    reloadEvents();
    return true;
}

void RegiePage::importedMenu()
{
    QMenu menu(this);
    const QString batch = m_user->lastBatch();
    const int n = m_user->batchSize(batch);
    QAction *undo = menu.addAction(icons::icon(QStringLiteral("undo"), theme::text),
                                   tr("Annuler le dernier import (%n événement(s))", nullptr, n));
    undo->setEnabled(n > 0);
    QAction *copy = menu.addAction(icons::icon(QStringLiteral("copy"), theme::text),
                                   tr("Copier les événements importés (format data.js)"));
    copy->setToolTip(tr("Pour les ajouter à la base du site (web/regie-chauny/data.js)"));
    menu.addSeparator();
    QAction *clear = menu.addAction(icons::icon(QStringLiteral("trash"), theme::text),
                                    tr("Supprimer tous les événements importés (%1)").arg(m_user->events().size()));
    QAction *chosen = menu.exec(m_importedBtn->mapToGlobal(QPoint(0, m_importedBtn->height())));
    if (chosen == undo) {
        undoLastImport(true);
    } else if (chosen == copy) {
        QApplication::clipboard()->setText(m_user->exportDataJs());
        QMessageBox::information(this, tr("Événements importés"),
                                 tr("Les lignes sont copiées : collez-les dans la liste « evenements » de "
                                    "data.js pour les ajouter au site."));
    } else if (chosen == clear) {
        if (QMessageBox::question(this, tr("Événements importés"),
                                  tr("Supprimer les %1 événements importés ? La base du site n'est pas touchée.")
                                      .arg(m_user->events().size()))
            == QMessageBox::Yes) {
            m_user->clear();
            reloadEvents();
        }
    }
}

void RegiePage::monthMenu(const QPoint &pos)
{
    QListWidgetItem *it = m_monthList->itemAt(pos);
    if (!it || it->data(Qt::UserRole + 3).toString().isEmpty())
        return;
    QMenu menu(this);
    QAction *del = menu.addAction(icons::icon(QStringLiteral("trash"), theme::text),
                                  tr("Supprimer cet événement importé"));
    if (menu.exec(m_monthList->viewport()->mapToGlobal(pos)) != del)
        return;
    const Event e{it->data(Qt::UserRole).toDate(), it->data(Qt::UserRole + 1).toString(),
                  it->data(Qt::UserRole + 2).toString(), it->data(Qt::UserRole + 3).toString()};
    if (m_user->remove(e))
        reloadEvents();
}

// --- Site web -----------------------------------------------------------------
QString RegiePage::extractWebSite(QString *error)
{
    const QDir target(QDir(localDir()).filePath(QStringLiteral("site")));
    QDir().mkpath(target.absolutePath());
    QDirIterator it(QStringLiteral(":/web/regie-chauny"), QDir::Files);
    int copied = 0;
    while (it.hasNext()) {
        const QString src = it.next();
        const QString dst = target.filePath(QFileInfo(src).fileName());
        QFile::remove(dst);
        if (!QFile::copy(src, dst)) {
            if (error)
                *error = tr("Impossible d'écrire %1.").arg(dst);
            return {};
        }
        QFile::setPermissions(dst, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
        ++copied;
    }
    if (!copied) {
        if (error)
            *error = tr("Le site n'est pas inclus dans cette version.");
        return {};
    }
    return target.filePath(QStringLiteral("index.html"));
}

void RegiePage::openWebSite()
{
    QString error;
    const QString index = extractWebSite(&error);
    if (index.isEmpty()) {
        QMessageBox::warning(this, tr("Site web"), error);
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(index));
}

} // namespace mt
