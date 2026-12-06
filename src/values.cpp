#include "values.h"

#include <QCoreApplication>
#include <QLocale>
#include <cmath>
#include <cstring>
#include <limits>

namespace {

quint64 maskFor(ValueType type) {
    switch (type) {
    case ValueType::Byte: return 0xffULL;
    case ValueType::Int16: return 0xffffULL;
    case ValueType::Int32: return 0xffffffffULL;
    case ValueType::Int64: return ~0ULL;
    case ValueType::Float: return 0xffffffffULL;
    case ValueType::Double: return ~0ULL;
    }
    return ~0ULL;
}

// Signed or unsigned by type, the way the value is shown and compared.
qint64 signedValue(ValueType type, quint64 bits) {
    switch (type) {
    case ValueType::Byte: return qint64(bits & 0xffULL);
    case ValueType::Int16: return qint64(qint16(bits & 0xffffULL));
    case ValueType::Int32: return qint64(qint32(bits & 0xffffffffULL));
    case ValueType::Int64: return qint64(bits);
    case ValueType::Float:
    case ValueType::Double: return 0;
    }
    return 0;
}

float floatFromBits(quint64 bits) {
    const quint32 raw = quint32(bits & 0xffffffffULL);
    float value;
    std::memcpy(&value, &raw, sizeof value);
    return value;
}

double doubleFromBits(quint64 bits) {
    double value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

} // namespace

int valueSize(ValueType type) {
    switch (type) {
    case ValueType::Byte: return 1;
    case ValueType::Int16: return 2;
    case ValueType::Int32: return 4;
    case ValueType::Int64: return 8;
    case ValueType::Float: return 4;
    case ValueType::Double: return 8;
    }
    return 4;
}

bool isFloatType(ValueType type) {
    return type == ValueType::Float || type == ValueType::Double;
}

QString valueTypeId(ValueType type) {
    switch (type) {
    case ValueType::Byte: return QStringLiteral("byte");
    case ValueType::Int16: return QStringLiteral("int16");
    case ValueType::Int32: return QStringLiteral("int32");
    case ValueType::Int64: return QStringLiteral("int64");
    case ValueType::Float: return QStringLiteral("float");
    case ValueType::Double: return QStringLiteral("double");
    }
    return QStringLiteral("int32");
}

bool valueTypeFromId(const QString &id, ValueType *type) {
    for (int i = 0; i < kValueTypeCount; ++i) {
        const auto candidate = static_cast<ValueType>(i);
        if (valueTypeId(candidate) == id) {
            if (type)
                *type = candidate;
            return true;
        }
    }
    return false;
}

// Technical labels, but still words people read, so they follow the language.
QString valueTypeLabel(ValueType type) {
    switch (type) {
    case ValueType::Byte: return QCoreApplication::translate("ValueType", "Byte");
    case ValueType::Int16: return QCoreApplication::translate("ValueType", "2 Bytes");
    case ValueType::Int32: return QCoreApplication::translate("ValueType", "4 Bytes");
    case ValueType::Int64: return QCoreApplication::translate("ValueType", "8 Bytes");
    case ValueType::Float: return QCoreApplication::translate("ValueType", "Float");
    case ValueType::Double: return QCoreApplication::translate("ValueType", "Double");
    }
    return {};
}

quint64 parseValue(ValueType type, const QString &text, bool *ok) {
    if (ok)
        *ok = false;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return 0;

    if (isFloatType(type)) {
        bool good = false;
        const double number = trimmed.toDouble(&good);
        if (!good)
            return 0;
        if (type == ValueType::Float) {
            const float value = static_cast<float>(number);
            quint32 raw = 0;
            std::memcpy(&raw, &value, sizeof value);
            if (ok)
                *ok = true;
            return raw;
        }
        quint64 raw = 0;
        std::memcpy(&raw, &number, sizeof number);
        if (ok)
            *ok = true;
        return raw;
    }

    QString body = trimmed;
    bool negative = false;
    if (body.startsWith(QLatin1Char('-'))) {
        negative = true;
        body.remove(0, 1);
    }
    int base = 10;
    if (body.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
        base = 16;
        body.remove(0, 2);
    }
    if (body.isEmpty())
        return 0;
    bool good = false;
    const quint64 magnitude = body.toULongLong(&good, base);
    if (!good)
        return 0;

    // Hex is a bit pattern, so 0xFFFFFFFF on 4 bytes is -1 as well as 4294967295.
    if (base == 16) {
        if (negative && magnitude > (maskFor(type) >> 1) + 1)
            return 0;
        if (!negative && magnitude > maskFor(type))
            return 0;
        const quint64 bits = negative ? (0ULL - magnitude) & maskFor(type) : magnitude;
        if (ok)
            *ok = true;
        return bits;
    }

    const qint64 signed64 = negative ? -qint64(magnitude) : qint64(magnitude);
    switch (type) {
    case ValueType::Byte:
        if (signed64 < 0 || signed64 > 255)
            return 0;
        break;
    case ValueType::Int16:
        if (signed64 < std::numeric_limits<qint16>::min() || signed64 > std::numeric_limits<qint16>::max())
            return 0;
        break;
    case ValueType::Int32:
        if (signed64 < std::numeric_limits<qint32>::min() || signed64 > std::numeric_limits<qint32>::max())
            return 0;
        break;
    case ValueType::Int64:
        if (negative && magnitude > quint64(std::numeric_limits<qint64>::max()) + 1)
            return 0;
        if (!negative && magnitude > quint64(std::numeric_limits<qint64>::max()))
            return 0;
        break;
    case ValueType::Float:
    case ValueType::Double:
        break;
    }
    if (ok)
        *ok = true;
    return quint64(signed64) & maskFor(type);
}

QString formatValue(ValueType type, quint64 bits) {
    switch (type) {
    case ValueType::Byte: return QString::number(bits & 0xffULL);
    case ValueType::Int16: return QString::number(qint16(bits & 0xffffULL));
    case ValueType::Int32: return QString::number(qint32(bits & 0xffffffffULL));
    case ValueType::Int64: return QString::number(qint64(bits));
    case ValueType::Float:
        return QString::number(floatFromBits(bits), 'g', std::numeric_limits<float>::max_digits10);
    case ValueType::Double:
        return QString::number(doubleFromBits(bits), 'g', std::numeric_limits<double>::max_digits10);
    }
    return {};
}

quint64 parseAddress(const QString &text, bool *ok) {
    if (ok)
        *ok = false;
    QString body = text.trimmed();
    if (body.isEmpty())
        return 0;
    int base = 10;
    if (body.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
        base = 16;
        body.remove(0, 2);
    }
    if (body.isEmpty())
        return 0;
    bool good = false;
    const quint64 value = body.toULongLong(&good, base);
    if (!good)
        return 0;
    if (ok)
        *ok = true;
    return value;
}

int compareValues(ValueType type, quint64 a, quint64 b) {
    if (isFloatType(type)) {
        const double left = type == ValueType::Float ? double(floatFromBits(a)) : doubleFromBits(a);
        const double right = type == ValueType::Float ? double(floatFromBits(b)) : doubleFromBits(b);
        if (std::isnan(left) || std::isnan(right))
            return 0;
        return left < right ? -1 : left > right ? 1 : 0;
    }
    const qint64 left = signedValue(type, a), right = signedValue(type, b);
    return left < right ? -1 : left > right ? 1 : 0;
}

bool changedBy(ValueType type, quint64 previous, quint64 current, quint64 operandBits) {
    if (isFloatType(type)) {
        const double previousNumber = type == ValueType::Float ? double(floatFromBits(previous)) : doubleFromBits(previous);
        const double currentNumber = type == ValueType::Float ? double(floatFromBits(current)) : doubleFromBits(current);
        const double operand = type == ValueType::Float ? double(floatFromBits(operandBits)) : doubleFromBits(operandBits);
        if (std::isnan(previousNumber) || std::isnan(currentNumber) || std::isnan(operand))
            return false;
        return currentNumber - previousNumber == operand;
    }
    const __int128 difference = __int128(signedValue(type, current)) - __int128(signedValue(type, previous));
    return difference == __int128(signedValue(type, operandBits));
}

QString formatAddress(quint64 address) {
    return QStringLiteral("0x%1").arg(address, 0, 16);
}
