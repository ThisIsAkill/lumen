#pragma once

#include <QString>

// What the calculator card says about a calculation beside the bare
// numbers: the result spelled out in words, the result with its digits
// grouped, and a name for what was calculated.
namespace NumberWords
{

// A number in English words, each word capitalised: "5635678" → "Five
// Million Six Hundred Thirty-Five Thousand Six Hundred Seventy-Eight",
// "-12" → "Minus Twelve", "0.5" → "Zero Point Five" (decimals are read
// digit by digit). `number` is plain digits with an optional sign and
// decimal point; anything else, or a whole part beyond the trillions (more
// than 15 digits), gives an empty string.
QString numberToWords(const QString &number);
QString numberToWords(qint64 number);

// Splits a result into its leading number and the rest: "91.44 centimeters
// (cm)" → "91.44" and "centimeters (cm)"; "5,635,678" → "5635678" and "".
// The number comes back plain (no grouping, "." for the decimals) whichever
// of the usual notations it was written in; empty when the text does not
// start with one.
struct Parts {
    QString number;
    QString rest;
};
Parts split(const QString &result);

// A plain number with its whole part grouped in threes: "5635678.25" →
// "5,635,678.25".
QString grouped(const QString &number);

// What an expression calculates: "Product" for 1234*4567, "Sum",
// "Difference", "Quotient", "Power", "Remainder", "Percentage" ("15% of
// 80"), "Square Root", "Conversion" ("3 ft in cm"), or "Calculation" when
// it mixes operations.
QString operationName(const QString &expression);

} // namespace NumberWords
