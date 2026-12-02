#include "Crystal.hh"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>

namespace diffraction {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double electronRadiusAngstrom = 2.8179403262e-5;
constexpr std::complex<double> imaginary(0, 1);

struct FormFactor {
    double energyKeV;
    double f1;
    double f2;
};

// Selected hard-X-ray rows from NIST FFAST, in electron units.
constexpr FormFactor siliconFactors[] = {
    {51.18542, 14.017, 0.0071932},
    {54.71721, 14.0151, 0.0062137},
    {58.4927, 14.0135, 0.0053676},
    {62.5287, 14.012, 0.0046367},
    {66.84318, 14.0107, 0.0040054},
    {71.45536, 14.0095, 0.0034605},
    {76.38578, 14.0084, 0.0029899},
    {81.6564, 14.0075, 0.0025832},
    {87.29069, 14.0066, 0.0022319},
    {93.31374, 14.0059, 0.0019284},
    {99.75239, 14.0052, 0.0016662},
    {106.6353, 14.0046, 0.0014396},
    {113.9931, 14.0041, 0.0012438},
    {121.8587, 14.0036, 0.0010747},
    {130.2669, 14.0032, 92859e-8},
    {139.2553, 14.0029, 80234e-8},
    {148.864, 14.0025, 69326e-8},
    {159.1356, 14.0022, 59902e-8},
    {170.1159, 14.002, 51758e-8},
    {181.8539, 14.0017, 44723e-8},
    {194.4018, 14.0015, 38643e-8},
    {207.8156, 14.0014, 33391e-8},
};

constexpr FormFactor goldFactors[] = {
    {4.9833854, 75.5061, 14.881},
    {5.1604421, 75.6445, 14.111},
    {5.3172034, 75.7346, 13.488},
    {5.4787268, 75.804, 12.897},
    {5.5061205, 75.9134, 12.799},
    {5.7017496, 75.966, 12.129},
    {5.9043293, 75.9875, 11.499},
    {6.1446771, 75.9829, 10.825},
    {6.4267828, 75.9906, 10.112},
    {6.7218401, 75.9248, 9.4424},
    {7.0304437, 75.8463, 8.8181},
    {7.3532155, 75.7238, 8.2391},
    {7.6908058, 75.5761, 7.7038},
    {8.0841147, 75.3841, 7.1557},
    {8.540025, 75.1399, 6.6045},
    {9.030794, 74.9382, 6.0726},
    {9.653919, 74.4523, 5.4359},
    {10.32004, 73.7229, 4.8556},
    {11.03212, 72.5078, 4.3394},
    {11.68033, 69.8967, 3.948},
    {11.79334, 68.6327, 3.8861},
    {11.85911, 67.1655, 3.8509},
    {11.90678, 63.9647, 3.8253},
    {11.97829, 67.1528, 10.042},
    {12.15707, 69.9622, 9.7808},
    {12.60708, 71.8985, 9.1691},
    {13.45893, 72.0537, 8.1755},
    {13.47697, 72.0042, 8.1564},
    {13.66493, 70.849, 7.9615},
    {13.71987, 69.2676, 7.9054},
    {13.80227, 70.9132, 10.981},
    {14.00827, 72.3549, 10.704},
    {14.06574, 72.522, 10.629},
    {14.28104, 72.5469, 10.355},
    {14.33845, 71.8746, 10.284},
    {14.40688, 72.7129, 11.821},
    {14.42456, 72.902, 11.798},
    {14.63986, 74.0777, 11.53},
    {15.40095, 75.8488, 10.657},
    {16.46362, 77.0993, 9.5849},
    {17.59961, 77.8742, 8.619},
    {18.81398, 78.3937, 7.7427},
    {20.11215, 78.7403, 6.951},
    {21.49988, 78.9707, 6.2427},
    {22.98338, 79.1216, 5.6095},
    {24.56923, 79.2758, 5.0398},
    {26.2645, 79.3291, 4.5271},
    {28.07676, 79.4002, 4.0394},
    {30.01405, 79.4096, 3.5892},
    {32.08502, 79.3581, 3.1891},
    {34.29889, 79.2868, 2.8358},
    {36.66551, 79.203, 2.5237},
    {39.19543, 79.1108, 2.2477},
    {41.89992, 79.0127, 2.0036},
    {44.79101, 78.91, 1.7874},
    {47.88159, 78.803, 1.5957},
    {51.18542, 78.6909, 1.4256},
    {54.71721, 78.5707, 1.2719},
    {58.4927, 78.4367, 1.1355},
    {62.5287, 78.2813, 1.0126},
    {66.84318, 78.0842, 0.89999},
    {71.45536, 77.8014, 0.80018},
    {76.38578, 77.2704, 0.71163},
    {79.1104, 76.5488, 0.66924},
    {80.32127, 75.4855, 0.65138},
    {80.64417, 74.2123, 0.64651},
    {81.12852, 75.5407, 3.1459},
    {81.6564, 76.237, 3.1142},
    {82.3394, 76.7032, 3.074},
    {87.29069, 77.9164, 2.8038},
    {93.31374, 78.4584, 2.5207},
    {99.75239, 78.7653, 2.262},
    {106.6353, 78.9609, 2.0288},
    {113.9931, 79.0922, 1.8193},
    {121.8587, 79.181, 1.6277},
    {130.2669, 79.2389, 1.456},
    {139.2553, 79.2755, 1.3024},
    {148.864, 79.2969, 1.1649},
    {159.1356, 79.3074, 1.0421},
    {170.1159, 79.3102, 0.93205},
    {181.8539, 79.3069, 0.83281},
    {194.4018, 79.299, 0.74421},
    {207.8156, 79.288, 0.66511},
};

template <std::size_t Size>
std::complex<double> Anomalous(const FormFactor (&factors)[Size], double energy, int atomicNumber)
{
    const auto* upper = std::upper_bound(std::begin(factors), std::end(factors), energy,
        [](double value, const FormFactor& row) { return value < row.energyKeV; });
    if (upper == std::begin(factors) || upper == std::end(factors)) {
        throw std::out_of_range("Crystal energy outside the FFAST interpolation table");
    }
    const auto& lower = *(upper - 1);
    const double fraction = (energy - lower.energyKeV) / (upper->energyKeV - lower.energyKeV);
    return {lower.f1 + fraction * (upper->f1 - lower.f1) - atomicNumber,
            lower.f2 + fraction * (upper->f2 - lower.f2)};
}

// Cromer–Mann coefficients are used at sin(theta)/lambda = 1/(2*d).
double AtomicFormFactor(Element element, double s)
{
    constexpr double siA[] = {5.79410982, 3.22390008, 2.42794991, 1.32149005};
    constexpr double siB[] = {2.57103992, 34.1775017, 0.869369984, 85.3410034};
    constexpr double auA[] = {37.3027000, 14.9306002, 10.3424997, 2.01229000};
    constexpr double auB[] = {1.00810003, 6.52549982, 16.5100002, 76.9116974};
    const bool silicon = element == Element::Silicon;
    const auto& amplitudes = silicon ? siA : auA;
    const auto& exponents = silicon ? siB : auB;
    double factor = silicon ? 1.23139000 : 14.3992004;
    for (int i = 0; i < 4; ++i) {
        factor += amplitudes[i] * std::exp(-exponents[i] * s * s);
    }
    return factor;
}

}

CrystalDiffraction::CrystalDiffraction(Element element, int order, double energyKeV)
    : CrystalDiffraction(element, std::sqrt(3.0) * order, energyKeV)
{
}

CrystalDiffraction::CrystalDiffraction(Element element, double reciprocalLength, double energyKeV)
{
    const bool silicon = element == Element::Silicon;
    const int atomicNumber = silicon ? 14 : 79;
    const double lattice = silicon ? 5.43102064 : kGoldLatticeAngstrom;
    const double d = lattice / reciprocalLength;
    wavelengthAngstrom_ = kHcKeVAngstrom / energyKeV;
    braggSine_ = wavelengthAngstrom_ / (2.0 * d);
    const auto anomalous = silicon ? Anomalous(siliconFactors, energyKeV, atomicNumber)
                                   : Anomalous(goldFactors, energyKeV, atomicNumber);
    const double coefficient = -electronRadiusAngstrom * wavelengthAngstrom_ * wavelengthAngstrom_
        / (pi * lattice * lattice * lattice);
    const auto atomicFh = AtomicFormFactor(element, 0.5 / d) + anomalous;

    // Centrosymmetric FCC and diamond lattices. The opposite hkl basis phases cancel
    // in chiH*chiMinusH, so a rephasing lets both harmonics use the same coefficient.
    chi0_ = coefficient * (silicon ? 8 : 4) * std::conj(static_cast<double>(atomicNumber) + anomalous);
    chiH_ = coefficient * (silicon ? std::sqrt(32.0) : 4.0) * std::conj(atomicFh);
}

double CrystalDiffraction::BraggCenterSine() const
{
    return braggSine_ - chi0_.real() / (2.0 * braggSine_);
}

double CrystalDiffraction::HalfWidthSine() const
{
    return std::abs(chiH_) / (2.0 * braggSine_);
}

DiffractionEfficiency CrystalDiffraction::ThickBragg(double incidenceSine) const
{
    // Symmetric two-beam Bragg geometry (b = -1) in the thick-crystal limit.
    const auto alpha = 2.0 * braggSine_ * (braggSine_ - incidenceSine) - chi0_;
    const auto intensity = [&](double polarization) {
        const auto coupling = polarization * chiH_;
        const auto delta = std::sqrt(alpha * alpha - coupling * coupling);
        const auto plus = alpha + delta;
        const auto minus = alpha - delta;
        const auto denominator = std::abs(plus) >= std::abs(minus) ? plus : minus;
        return std::clamp(std::norm(coupling / denominator), 0.0, 1.0);
    };
    return {intensity(1.0), intensity(1.0 - 2.0 * braggSine_ * braggSine_)};
}

double CrystalDiffraction::LaueDeviation(double incidenceSine, double entranceCosine,
                                          double exitCosine) const
{
    return 2.0 * braggSine_ * (braggSine_ - incidenceSine)
        + 0.5 * chi0_.real() * (exitCosine / entranceCosine - 1.0);
}

DiffractionEfficiency CrystalDiffraction::Laue(double incidenceSine, double entranceCosine,
                                                double exitCosine, double thicknessNm) const
{
    // Two-beam Laue boundary conditions, with both waves crossing the rear face.
    // Direction cosines are relative to the inward normal to the entrance face.
    const double b = entranceCosine / exitCosine;
    const auto alpha = 2.0 * braggSine_ * (braggSine_ - incidenceSine)
        + 0.5 * chi0_ * (1.0 / b - 1.0);
    const double phase = pi * (10.0 * thicknessNm) / wavelengthAngstrom_;
    const auto transmissionPhase = std::exp(imaginary * (phase / entranceCosine)
                                           * (chi0_ - alpha * b));
    const double scale = phase / exitCosine;
    const auto intensity = [&](double polarization) {
        const auto coupling = polarization * chiH_;
        const auto delta = std::sqrt(alpha * alpha + coupling * coupling / b);
        const auto argument = scale * delta;
        const auto propagation = std::abs(argument) < 1e-8
            ? std::complex<double>(scale) : std::sin(argument) / delta;
        return std::clamp(std::norm(coupling * propagation * transmissionPhase) / b, 0.0, 1.0);
    };
    return {intensity(1.0), intensity(1.0 - 2.0 * braggSine_ * braggSine_)};
}

}
