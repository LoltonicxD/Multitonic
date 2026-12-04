#pragma once

#include <QSortFilterProxyModel>

namespace mt {

class LibraryFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    enum class Scope { All, Favorites, Missing, Videos, Images, Audio, Published };
    enum class SortMode { Newest, Oldest, Title, Duration, Size };

    explicit LibraryFilterModel(QObject *parent = nullptr);

    void setSearchText(const QString &text);
    void setScope(Scope scope);
    void setTag(const QString &tag);
    void setSortMode(SortMode mode);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;

private:
    QStringList m_tokens;
    Scope m_scope = Scope::All;
    QString m_tag;
    SortMode m_sort = SortMode::Newest;
};

} // namespace mt
