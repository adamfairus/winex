#pragma once

#include <QString>

namespace winex {

// Windows Explorer StrCmpLogicalW-compatible natural comparator:
// - Case-insensitive Unicode comparison
// - Contiguous ASCII/Unicode digit runs compared by numeric value
// - Leading zeros act as tie-breaker (shorter / fewer leading zeros sorts first, matching Windows Explorer)
int naturalCompare(const QString &a, const QString &b);

} // namespace winex
