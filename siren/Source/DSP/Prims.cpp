#include "Prims.h"

namespace obs
{
/* The halfband's allpass coefficients, designed from the order and the transition band (the elliptic design of HIIR's
   PolyphaseIir2Designer, Laurent de Soras, WTFPL). Done once, the first time they are asked for. */
namespace
{
double ipow (double x, int n) { double r = 1; while (n-- > 0) r *= x; return r; }
double accNum (double q, int order, int c)
{
    double acc = 0, t; int i = 0, j = 1;
    do { t = ipow (q, i * (i + 1)) * std::sin ((i * 2 + 1) * c * kPi / order) * j; acc += t; j = -j; ++i; } while (std::abs (t) > 1e-100 && i < 100);
    return acc;
}
double accDen (double q, int order, int c)
{
    double acc = 0, t; int i = 1, j = -1;
    do { t = ipow (q, i * i) * std::cos (i * 2 * c * kPi / order) * j; acc += t; j = -j; ++i; } while (std::abs (t) > 1e-100 && i < 100);
    return acc;
}
struct Design
{
    double c[Halfband2x::NC];
    Design()
    {
        const double transition = 0.04;
        double k = std::tan ((1 - transition * 2) * kPi / 4); k *= k;
        const double kks = std::pow (1 - k * k, 0.25), e = 0.5 * (1 - kks) / (1 + kks), e2 = e * e, e4 = e2 * e2;
        const double q = e * (1 + e4 * (2 + e4 * (15 + 150 * e4)));
        const int order = Halfband2x::NC * 2 + 1;
        for (int i = 0; i < Halfband2x::NC; ++i)
        {
            const int cc = i + 1;
            const double num = accNum (q, order, cc) * std::pow (q, 0.25), den = accDen (q, order, cc) + 0.5;
            const double ww = num / den, wwsq = ww * ww;
            const double x = std::sqrt ((1 - wwsq * k) * (1 - wwsq / k)) / (1 + wwsq);
            c[i] = (1 - x) / (1 + x);
        }
    }
};
} // namespace

const double* Halfband2x::coefs() noexcept
{
    static const Design d;
    return d.c;
}
} // namespace obs
