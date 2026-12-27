// license:BSD-3-Clause
//============================================================
//
//  missing.cpp - functions of the C library a title may not be
//  given: imported, they would be null pointers
//
//  FFmpeg's evaluator of expressions and its scanf name them;
//  nothing we do gets there.
//
//============================================================

#if defined(__PROSPERO__)

#include <cmath>
#include <limits>

extern "C" {

double fabs(double x) { return __builtin_copysign(x, 1.0); }
int __isinf(double x) { return (x == std::numeric_limits<double>::infinity()) || (x == -std::numeric_limits<double>::infinity()); }
double cosh(double x) { return (std::exp(x) + std::exp(-x)) / 2; }
double scalbn(double x, int power) { return std::ldexp(x, power); }

}

#endif
