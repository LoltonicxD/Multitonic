#pragma once

#include "core/Icons.h"
#include "core/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

// Petites fabriques de widgets pour garder une interface homogène.
namespace mt::ui {

inline QPushButton *button(const QString &text, const QString &iconName = {}, bool primary = false,
                           QWidget *parent = nullptr)
{
    auto *b = new QPushButton(text, parent);
    if (!iconName.isEmpty())
        b->setIcon(icons::icon(iconName, primary ? QColor(Qt::white) : theme::text));
    b->setIconSize(QSize(16, 16));
    b->setCursor(Qt::PointingHandCursor);
    if (primary)
        b->setProperty("primary", true);
    return b;
}

inline QPushButton *iconButton(const QString &iconName, const QString &tooltip, QWidget *parent = nullptr)
{
    auto *b = new QPushButton(parent);
    b->setIcon(icons::icon(iconName, theme::text));
    b->setIconSize(QSize(18, 18));
    b->setToolTip(tooltip);
    b->setCursor(Qt::PointingHandCursor);
    b->setProperty("flat", true);
    return b;
}

inline QLabel *label(const QString &text, const char *objectName = nullptr, QWidget *parent = nullptr)
{
    auto *l = new QLabel(text, parent);
    if (objectName)
        l->setObjectName(QString::fromLatin1(objectName));
    return l;
}

// En-tête de page : icône colorée + titre + sous-titre, et une zone à droite pour des actions.
inline QHBoxLayout *pageHeader(const QString &iconName, const QColor &accent, const QString &title,
                               const QString &subtitle, QLabel **subtitleOut = nullptr)
{
    auto *row = new QHBoxLayout;
    row->setSpacing(14);
    auto *badge = new QLabel;
    badge->setFixedSize(46, 46);
    badge->setAlignment(Qt::AlignCenter);
    badge->setPixmap(icons::pixmap(iconName, accent, 24));
    badge->setStyleSheet(QStringLiteral("background: rgba(%1,%2,%3,0.16); border-radius: 13px;")
                             .arg(accent.red()).arg(accent.green()).arg(accent.blue()));
    row->addWidget(badge, 0, Qt::AlignTop);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    texts->addWidget(label(title, "PageTitle"));
    auto *sub = label(subtitle, "PageSubtitle");
    sub->setWordWrap(true);
    texts->addWidget(sub);
    if (subtitleOut)
        *subtitleOut = sub;
    row->addLayout(texts, 1);
    return row;
}

inline void setPillState(QLabel *pill, const char *state, const QString &text)
{
    pill->setObjectName(QStringLiteral("Pill"));
    pill->setText(text);
    pill->setProperty("state", QString::fromLatin1(state));
    pill->style()->unpolish(pill);
    pill->style()->polish(pill);
}

} // namespace mt::ui
