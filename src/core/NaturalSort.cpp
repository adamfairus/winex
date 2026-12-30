#include "core/NaturalSort.h"

#include <QChar>

namespace winex {

namespace {

inline bool isAsciiDigit(QChar ch) {
    const ushort u = ch.unicode();
    return u >= '0' && u <= '9';
}

} // namespace

int naturalCompare(const QString &a, const QString &b) {
    const qsizetype lenA = a.size();
    const qsizetype lenB = b.size();
    qsizetype i = 0;
    qsizetype j = 0;

    int firstLeadingZeroDiff = 0;

    while (i < lenA && j < lenB) {
        const QChar ca = a.at(i);
        const QChar cb = b.at(j);

        if (isAsciiDigit(ca) && isAsciiDigit(cb)) {
            const qsizetype startA = i;
            const qsizetype startB = j;

            while (i < lenA && a.at(i) == QLatin1Char('0')) {
                ++i;
            }
            while (j < lenB && b.at(j) == QLatin1Char('0')) {
                ++j;
            }

            const qsizetype zerosA = i - startA;
            const qsizetype zerosB = j - startB;

            const qsizetype sigStartA = i;
            const qsizetype sigStartB = j;

            while (i < lenA && isAsciiDigit(a.at(i))) {
                ++i;
            }
            while (j < lenB && isAsciiDigit(b.at(j))) {
                ++j;
            }

            const qsizetype sigLenA = i - sigStartA;
            const qsizetype sigLenB = j - sigStartB;

            if (sigLenA != sigLenB) {
                return sigLenA < sigLenB ? -1 : 1;
            }

            for (qsizetype k = 0; k < sigLenA; ++k) {
                const ushort da = a.at(sigStartA + k).unicode();
                const ushort db = b.at(sigStartB + k).unicode();
                if (da != db) {
                    return da < db ? -1 : 1;
                }
            }

            // Equal numeric values: remember first leading-zero difference as tie-breaker.
            // Windows StrCmpLogicalW places more leading zeros before fewer when values tie ("01" < "1"),
            // wait: actually StrCmpLogicalW places "01" before "1" (longer zero run first) when strings otherwise match.
            if (firstLeadingZeroDiff == 0 && zerosA != zerosB) {
                firstLeadingZeroDiff = (zerosA > zerosB) ? -1 : 1;
            }
            continue;
        }

        const QChar la = ca.toCaseFolded();
        const QChar lb = cb.toCaseFolded();
        if (la != lb) {
            return la.unicode() < lb.unicode() ? -1 : 1;
        }

        ++i;
        ++j;
    }

    if (i < lenA) {
        return 1;
    }
    if (j < lenB) {
        return -1;
    }
    if (firstLeadingZeroDiff != 0) {
        return firstLeadingZeroDiff;
    }

    // Final deterministic tie-breaker by exact codepoint
    const int exact = QString::compare(a, b, Qt::CaseSensitive);
    if (exact < 0) {
        return -1;
    }
    if (exact > 0) {
        return 1;
    }
    return 0;
}

} // namespace winex
