#pragma once

#include <QThread>
#include <QtConcurrent/QtConcurrentMap>

#include <algorithm>
#include <vector>

namespace mt::photo {

// Découpe [0, rows) en bandes traitées en parallèle : fn(début, fin).
template <typename Fn>
void parallelRows(int rows, Fn &&fn, int minRowsPerTask = 16)
{
    if (rows <= 0)
        return;
    const int threads = std::max(1, QThread::idealThreadCount());
    const int tasks = std::clamp(rows / std::max(1, minRowsPerTask), 1, threads * 4);
    if (tasks <= 1) {
        fn(0, rows);
        return;
    }
    std::vector<std::pair<int, int>> bands;
    bands.reserve(tasks);
    for (int i = 0; i < tasks; ++i) {
        const int a = int(qint64(rows) * i / tasks), b = int(qint64(rows) * (i + 1) / tasks);
        if (b > a)
            bands.emplace_back(a, b);
    }
    QtConcurrent::blockingMap(bands, [&fn](const std::pair<int, int> &band) { fn(band.first, band.second); });
}

} // namespace mt::photo
