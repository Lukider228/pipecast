#pragma once

#include <QString>

namespace sp {

/// Whether a name answers a query, whatever layout the query was typed in.
///
/// People who write in two alphabets type half of their searches in the wrong
/// one: "мшту" is "vine" with the other layout switched on. The keys pressed
/// are the same, so both readings are tried.
bool nameMatches(const QString &name, const QString &query);

/// The same query as it would have come out in the other layout: Latin turned
/// into Cyrillic, or the other way round.
QString inOtherLayout(const QString &query);

} // namespace sp
