#pragma once

#include <QString>
#include <QtGlobal>

// The value widths a trainer scans for. The order is the order the value type
// combo shows, so QML can use its index as the type.
enum class ValueType : int { Byte = 0, Int16, Int32, Int64, Float, Double };
constexpr int kValueTypeCount = 6;

int valueSize(ValueType type);
bool isFloatType(ValueType type);

// A stable name for files and the command line, and the two UI forms: a short
// id ("int32") and the name people read ("4 Bytes").
QString valueTypeId(ValueType type);
bool valueTypeFromId(const QString &id, ValueType *type);
QString valueTypeLabel(ValueType type); // translated

// The value as raw bits, because the scanner compares memory bytes and must
// keep -0.0f and 0.0f apart, and never lose a float through a double.
quint64 parseValue(ValueType type, const QString &text, bool *ok);
QString formatValue(ValueType type, quint64 bits);
// Reads hex (0x...) or decimal, for an address or a value.
quint64 parseAddress(const QString &text, bool *ok);

// -1, 0, 1 by numeric value; NaN compares equal to anything, which the
// changed/unchanged tests avoid by comparing bits instead.
int compareValues(ValueType type, quint64 a, quint64 b);
// Whether the change from previous to current is exactly the considered value
// (increased by, decreased by), computed in the value's own width.
bool changedBy(ValueType type, quint64 previous, quint64 current, quint64 operandBits);

QString formatAddress(quint64 address);
