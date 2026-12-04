#include "tools/library/LibraryFilterModel.h"

#include "tools/library/MediaVault.h"
#include "tools/library/VideoLibraryModel.h"

#include <QDateTime>

namespace mt {

LibraryFilterModel::LibraryFilterModel(QObject *parent) : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);
    setSortCaseSensitivity(Qt::CaseInsensitive);
    sort(0, Qt::AscendingOrder);
}

void LibraryFilterModel::setSearchText(const QString &text)
{
    m_tokens = text.simplified().split(' ', Qt::SkipEmptyParts);
    invalidateFilter();
}

void LibraryFilterModel::setScope(Scope scope)
{
    m_scope = scope;
    invalidateFilter();
}

void LibraryFilterModel::setTag(const QString &tag)
{
    m_tag = tag;
    invalidateFilter();
}

void LibraryFilterModel::setSortMode(SortMode mode)
{
    m_sort = mode;
    invalidate();
    sort(0, Qt::AscendingOrder);
}

bool LibraryFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    if (m_scope == Scope::Favorites && !idx.data(VideoLibraryModel::FavoriteRole).toBool())
        return false;
    if (m_scope == Scope::Missing && !idx.data(VideoLibraryModel::MissingRole).toBool())
        return false;
    const int kind = idx.data(VideoLibraryModel::KindRole).toInt();
    if (m_scope == Scope::Videos && kind != int(vault::Kind::Video))
        return false;
    if (m_scope == Scope::Images && kind != int(vault::Kind::Image))
        return false;
    if (m_scope == Scope::Audio && kind != int(vault::Kind::Audio))
        return false;
    if (m_scope == Scope::Published && idx.data(VideoLibraryModel::YouTubeRole).toString().isEmpty())
        return false;
    if (!m_tag.isEmpty()
        && !idx.data(VideoLibraryModel::TagsRole).toStringList().contains(m_tag, Qt::CaseInsensitive))
        return false;
    const QString haystack = idx.data(VideoLibraryModel::SearchTextRole).toString();
    for (const QString &t : m_tokens)
        if (!haystack.contains(t, Qt::CaseInsensitive))
            return false;
    return true;
}

bool LibraryFilterModel::lessThan(const QModelIndex &l, const QModelIndex &r) const
{
    using M = VideoLibraryModel;
    switch (m_sort) {
    case SortMode::Newest:
        return l.data(M::AddedRole).toDateTime() > r.data(M::AddedRole).toDateTime();
    case SortMode::Oldest:
        return l.data(M::AddedRole).toDateTime() < r.data(M::AddedRole).toDateTime();
    case SortMode::Title:
        return l.data(M::TitleRole).toString().localeAwareCompare(r.data(M::TitleRole).toString()) < 0;
    case SortMode::Duration:
        return l.data(M::DurationRole).toDouble() > r.data(M::DurationRole).toDouble();
    case SortMode::Size:
        return l.data(M::SizeRole).toLongLong() > r.data(M::SizeRole).toLongLong();
    }
    return false;
}

} // namespace mt
