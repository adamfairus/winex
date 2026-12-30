#include "fs/SearchEngine.h"
#include "fs/AsyncDirLoader.h"

#include <QDir>
#include <QDirIterator>
#include <QRegularExpression>
#include <QThreadPool>

namespace winex {

namespace {

struct ParsedQuery {
    QStringList terms;
    QString extFilter;
    QString kindFilter;
};

ParsedQuery parseQuery(const QString &raw) {
    ParsedQuery pq;
    const QStringList tokens = raw.trimmed().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    for (const QString &t : tokens) {
        if (t.startsWith(QStringLiteral("ext:"), Qt::CaseInsensitive)) {
            pq.extFilter = t.mid(4).toLower();
            if (pq.extFilter.startsWith(QLatin1Char('.'))) pq.extFilter.remove(0, 1);
        } else if (t.startsWith(QStringLiteral("kind:"), Qt::CaseInsensitive)) {
            pq.kindFilter = t.mid(5).toLower();
        } else {
            pq.terms.append(t.toLower());
        }
    }
    return pq;
}

bool matchesName(const QString &nameLower, const QString &term) {
    if (term.contains(QLatin1Char('*')) || term.contains(QLatin1Char('?'))) {
        const QString pattern = QRegularExpression::wildcardToRegularExpression(term);
        return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption).match(nameLower).hasMatch();
    }
    return nameLower.contains(term);
}

} // namespace

SearchEngine::SearchEngine(QObject *parent)
    : QObject(parent) {
    m_pool.setMaxThreadCount(1);
    qRegisterMetaType<QVector<winex::FileEntry>>("QVector<winex::FileEntry>");
}

SearchEngine::~SearchEngine() {
    cancel();
    m_pool.clear();
    m_pool.waitForDone(5000);
}

void SearchEngine::cancel() {
    bool changed = false;
    {
        QMutexLocker lk(&m_stateMutex);
        m_generation.fetch_add(1, std::memory_order_relaxed);
        changed = m_searching.exchange(false);
    }
    if (changed) {
        emit searchingChanged();
    }
}

quint64 SearchEngine::startSearch(const QString &rootPath, const QString &query, bool includeHidden, int maxResults) {
    const QString cleanRoot = QDir::cleanPath(rootPath);
    const ParsedQuery pq = parseQuery(query);
    quint64 gen = 0;

    if (pq.terms.isEmpty() && pq.extFilter.isEmpty() && pq.kindFilter.isEmpty()) {
        bool changed = false;
        {
            QMutexLocker lk(&m_stateMutex);
            gen = m_generation.fetch_add(1, std::memory_order_relaxed) + 1;
            changed = m_searching.exchange(false);
        }
        if (changed) emit searchingChanged();
        emit searchFinished(gen, 0);
        return gen;
    }

    bool changed = false;
    {
        QMutexLocker lk(&m_stateMutex);
        gen = m_generation.fetch_add(1, std::memory_order_relaxed) + 1;
        changed = !m_searching.exchange(true);
    }
    if (changed) {
        emit searchingChanged();
    }

    m_pool.start([this, gen, cleanRoot, pq, includeHidden, maxResults]() {
        QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot;
        if (includeHidden) filters |= QDir::Hidden;

        QDirIterator it(cleanRoot, filters, QDirIterator::Subdirectories);
        QVector<FileEntry> batch;
        batch.reserve(128);
        int found = 0;

        while (it.hasNext() && found < maxResults) {
            if (m_generation.load(std::memory_order_relaxed) != gen) {
                return;
            }
            const QString filePath = it.next();
            const QString name = it.fileName();
            const QString nameLower = name.toLower();

            if (!includeHidden) {
                if (AsyncDirLoader::isHiddenEntry(filePath, name)) {
                    continue;
                }
                const QString rel = filePath.mid(cleanRoot.size());
                const QStringList parts = rel.split(QLatin1Char('/'), Qt::SkipEmptyParts);
                bool insideHidden = false;
                QString accum = (cleanRoot == QStringLiteral("/")) ? QString() : cleanRoot;
                for (const QString &seg : parts) {
                    accum += QLatin1Char('/') + seg;
                    if (AsyncDirLoader::isHiddenEntry(accum, seg)) {
                        insideHidden = true;
                        break;
                    }
                }
                if (insideHidden) {
                    continue;
                }
            }

            bool ok = true;
            for (const QString &term : pq.terms) {
                if (!matchesName(nameLower, term)) {
                    ok = false;
                    break;
                }
            }
            if (!ok) continue;

            FileEntry entry = AsyncDirLoader::buildEntry(filePath, name);
            if (!pq.extFilter.isEmpty() && entry.extension != pq.extFilter) {
                continue;
            }
            if (!pq.kindFilter.isEmpty() && entry.iconKind != pq.kindFilter) {
                continue;
            }

            batch.append(std::move(entry));
            ++found;

            if (batch.size() >= 64) {
                emit batchFound(gen, batch);
                batch.clear();
                batch.reserve(128);
            }
        }

        if (!batch.isEmpty() && m_generation.load(std::memory_order_relaxed) == gen) {
            emit batchFound(gen, batch);
        }
        bool stillCurrent = false;
        bool changed = false;
        {
            QMutexLocker lk(&m_stateMutex);
            if (m_generation.load(std::memory_order_relaxed) == gen) {
                stillCurrent = true;
                changed = m_searching.exchange(false);
            }
        }
        if (stillCurrent) {
            if (changed) emit searchingChanged();
            emit searchFinished(gen, found);
        }
    });

    return gen;
}

} // namespace winex
