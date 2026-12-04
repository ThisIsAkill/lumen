#include "numberwords.h"

#include <QObject>
#include <QRegularExpression>
#include <QStringList>

namespace NumberWords
{
namespace
{

const char *const Ones[] = {"Zero", "One", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight", "Nine", "Ten",
                            "Eleven", "Twelve", "Thirteen", "Fourteen", "Fifteen", "Sixteen", "Seventeen", "Eighteen", "Nineteen"};
const char *const Tens[] = {"", "", "Twenty", "Thirty", "Forty", "Fifty", "Sixty", "Seventy", "Eighty", "Ninety"};
const char *const Scales[] = {"", "Thousand", "Million", "Billion", "Trillion"};
constexpr int MaxDigits = 15; // up to 999 trillion

// 1–999 in words.
QStringList belowThousand(int n)
{
    QStringList words;
    if (n >= 100) {
        words << QLatin1String(Ones[n / 100]) << QStringLiteral("Hundred");
        n %= 100;
    }
    if (n >= 20) {
        const QString tens = QLatin1String(Tens[n / 10]);
        words << (n % 10 ? tens + u'-' + QLatin1String(Ones[n % 10]) : tens);
    } else if (n > 0) {
        words << QLatin1String(Ones[n]);
    }
    return words;
}

// The digits of a whole number ("0012" allowed) in words.
QStringList wholeWords(QString digits)
{
    while (digits.size() > 1 && digits.startsWith(u'0'))
        digits.remove(0, 1);
    if (digits == QLatin1String("0"))
        return {QStringLiteral("Zero")};
    QStringList words;
    // Three digits at a time, from the right; the scale grows with each.
    for (int scale = 0; !digits.isEmpty(); ++scale) {
        const int group = digits.right(3).toInt();
        digits.chop(qMin<qsizetype>(3, digits.size()));
        if (group == 0)
            continue;
        QStringList part = belowThousand(group);
        if (scale > 0)
            part << QLatin1String(Scales[scale]);
        words = part + words;
    }
    return words;
}

} // namespace

QString numberToWords(const QString &number)
{
    static const QRegularExpression plain(QStringLiteral("^([-−+]?)(\\d+)(?:\\.(\\d+))?$"));
    const QRegularExpressionMatch m = plain.match(number.trimmed());
    if (!m.hasMatch())
        return {};
    QString whole = m.captured(2);
    while (whole.size() > 1 && whole.startsWith(u'0'))
        whole.remove(0, 1);
    if (whole.size() > MaxDigits)
        return {};
    const QString decimals = m.captured(3);
    QStringList words = wholeWords(whole);
    if (!decimals.isEmpty()) {
        words << QStringLiteral("Point");
        for (const QChar digit : decimals)
            words << QLatin1String(Ones[digit.digitValue()]);
    }
    // "Minus Zero" is not a number anyone means.
    const bool zero = whole == QLatin1String("0") && decimals.count(u'0') == decimals.size();
    const bool negative = m.captured(1) == QLatin1String("-") || m.captured(1) == QStringLiteral("−");
    if (negative && !zero)
        words.prepend(QStringLiteral("Minus"));
    return words.join(u' ');
}

QString numberToWords(qint64 number)
{
    return numberToWords(QString::number(number));
}

Parts split(const QString &result)
{
    // A sign, digits with optional group separators (comma, point, space,
    // apostrophe, the narrow and non-breaking spaces), optional decimals.
    static const QString seps = QStringLiteral("[,. '’\\x{00A0}\\x{202F}\\x{2009}]");
    static const QRegularExpression leading(QStringLiteral("^([-−+]?)(\\d{1,3}(?:%1\\d{3})+|\\d+)(?:([.,])(\\d+))?(?!\\d)").arg(seps));
    const QString text = result.trimmed();
    const QRegularExpressionMatch m = leading.match(text);
    if (!m.hasMatch())
        return {{}, text};
    QString whole = m.captured(2);
    QString decimals = m.captured(4);
    static const QRegularExpression separators(seps);
    const bool groupedWhole = whole.contains(separators);
    // "1,234" alone is one thousand…, but "1,5" is one and a half: a lone
    // separator followed by other than three digits is the decimal point,
    // which the pattern has already told apart. What remains ambiguous is
    // "1.234" or "1,234" without decimals: read with the group separator
    // being the comma, as calculators print it, so "1.234" keeps its point.
    if (groupedWhole && decimals.isEmpty() && whole.count(separators) == 1 && whole.contains(u'.')) {
        decimals = whole.section(u'.', 1);
        whole = whole.section(u'.', 0, 0);
    } else {
        whole.remove(separators);
    }
    QString number = m.captured(1) == QStringLiteral("−") ? QStringLiteral("-") : m.captured(1);
    if (number == QLatin1String("+"))
        number.clear();
    number += whole;
    if (!decimals.isEmpty())
        number += u'.' + decimals;
    return {number, text.mid(m.capturedLength()).trimmed()};
}

QString grouped(const QString &number)
{
    static const QRegularExpression plain(QStringLiteral("^([-−+]?)(\\d+)(\\.\\d+)?$"));
    const QRegularExpressionMatch m = plain.match(number);
    if (!m.hasMatch())
        return number;
    QString whole = m.captured(2);
    for (qsizetype i = whole.size() - 3; i > 0; i -= 3)
        whole.insert(i, u',');
    return m.captured(1) + whole + m.captured(3);
}

QString operationName(const QString &expression)
{
    const QString e = expression.trimmed().toLower();
    if (e.contains(u'%') && e.contains(QLatin1String(" of ")))
        return QObject::tr("Percentage");
    static const QRegularExpression conversion(QStringLiteral("\\s(in|to|as)\\s|[=>]\\s*[a-z°$€£]"));
    if (e.contains(conversion))
        return QObject::tr("Conversion");
    static const QRegularExpression root(QStringLiteral("^(sqrt|√)\\s*\\(?[^()]*\\)?$"));
    if (e.contains(root))
        return QObject::tr("Square Root");
    // Which operators it uses; a sign in front of a number is not one.
    bool plus = false, minus = false, times = false, divide = false, power = false, modulo = false, percent = false;
    QChar before = u'(';
    for (qsizetype i = 0; i < e.size(); ++i) {
        const QChar c = e.at(i);
        if (c.isSpace())
            continue;
        const bool afterOperand = before.isDigit() || before == u')' || before == u'.' || before.isLetter() || before == u'%';
        if (c == u'*' && e.mid(i, 2) == QLatin1String("**")) {
            power = true;
            ++i;
        } else if (c == u'^') {
            power = true;
        } else if (c == u'x' && before == u'0' && (i < 2 || !e.at(i - 2).isDigit())) {
            // "0x1f": a hexadecimal number, not a product.
        } else if (c == u'*' || c == u'×' || c == u'·' || (c == u'x' && before.isDigit() && i + 1 < e.size())) {
            times = true;
        } else if (c == u'/' || c == u'÷') {
            divide = true;
        } else if (c == u'%') {
            // "7 % 3" is a remainder, "50%" a percentage.
            qsizetype next = i + 1;
            while (next < e.size() && e.at(next).isSpace())
                ++next;
            if (next < e.size() && (e.at(next).isDigit() || e.at(next) == u'('))
                modulo = true;
            else
                percent = true;
        } else if (e.mid(i, 4) == QLatin1String("mod ")) {
            modulo = true;
        } else if (c == u'+' && afterOperand) {
            plus = true;
        } else if ((c == u'-' || c == u'−') && afterOperand) {
            minus = true;
        }
        before = c;
    }
    const int kinds = plus + minus + times + divide + power + modulo;
    if (percent)
        return QObject::tr("Percentage");
    if (kinds != 1)
        return QObject::tr("Calculation");
    return plus ? QObject::tr("Sum") : minus ? QObject::tr("Difference") : times ? QObject::tr("Product")
        : divide ? QObject::tr("Quotient") : power ? QObject::tr("Power") : QObject::tr("Remainder");
}

} // namespace NumberWords
