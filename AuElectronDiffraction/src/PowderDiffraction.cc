#include "PowderDiffraction.hh"

#include "G4PhysicalConstants.hh"
#include "G4SystemOfUnits.hh"
#include "Randomize.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace {
constexpr double latticeAngstrom = 4.0782;
constexpr double maxReciprocalAngstrom = 3.0;

// Lobato and Van Dyck (2014), elastic scattering factor for neutral Au.
// The argument is g² in inverse square angstroms, with g = 1/d.
double GoldScatteringFactor(double gSquared)
{
    constexpr std::array<double, 5> a{
        1.67593467064870, 3.00486602969729, 0.595340013161635,
        0.0117163186623094, 0.00004296782976398};
    constexpr std::array<double, 5> b{
        5.52231093211402, 1.38007223007196, 0.162229237655945,
        0.00901814890416575, 0.00037927766747767};
    double factor = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double denominator = 1.0 + b[i] * gSquared;
        factor += a[i] * (denominator + 1.0) / (denominator * denominator);
    }
    return factor;
}

int Multiplicity(int h, int k, int l)
{
    const int permutations = h == l ? 1 : (h == k || k == l ? 3 : 6);
    const int signChoices = (h > 0 ? 2 : 1) * (k > 0 ? 2 : 1) * (l > 0 ? 2 : 1);
    return permutations * signChoices;
}
} // namespace

PowderDiffraction::PowderDiffraction(double kineticEnergy, double thickness, double angularSigma)
    : wavelength_(twopi * hbarc / std::sqrt(kineticEnergy * (kineticEnergy + 2 * electron_mass_c2))),
      angularSigma_(angularSigma)
{
    const double lambda = wavelength_ / angstrom;
    const double gamma = 1 + kineticEnergy / electron_mass_c2;
    const double volume = std::pow(latticeAngstrom, 3);
    const int maxIndex = static_cast<int>(maxReciprocalAngstrom * latticeAngstrom);
    for (int h = 1; h <= maxIndex; ++h) {
        for (int k = h % 2; k <= h; k += 2) {
            for (int l = h % 2; l <= k; l += 2) {
                const double g = std::sqrt(h * h + k * k + l * l) / latticeAngstrom;
                if (g > maxReciprocalAngstrom) {
                    continue;
                }

                // FCC allowed reflections have a four-atom structure factor.
                // IUCr Vol. H Eq. 2.4.9 divided by illuminated incident power.
                const double structureFactor = 4 * gamma * GoldScatteringFactor(g * g);
                const double probability = lambda * lambda * Multiplicity(h, k, l)
                    * (thickness / angstrom) * structureFactor * structureFactor
                    / (2 * volume * volume * g);
                const double angle = 2 * std::asin(lambda * g / 2);
                rings_.push_back({{h, k, l}, angle, probability});
            }
        }
    }

    std::stable_sort(rings_.begin(), rings_.end(),
                     [](const Ring& a, const Ring& b) { return a.angle < b.angle; });
    double total = 0.0;
    for (auto& ring : rings_) {
        total += ring.cumulativeProbability;
        ring.cumulativeProbability = total;
    }
    if (total > 1.0) {
        throw std::invalid_argument("Kinematic Bragg probabilities exceed 1. Reduce --film-thickness-nm.");
    }
}

ElectronExit PowderDiffraction::Sample(const G4ThreeVector& incident) const
{
    const double sample = G4UniformRand();
    const auto ring = std::upper_bound(rings_.begin(), rings_.end(), sample,
        [](double value, const Ring& candidate) { return value < candidate.cumulativeProbability; });
    if (ring == rings_.end()) {
        return {{0, 0, 0}, incident};
    }

    const double angle = angularSigma_ > 0
        ? G4RandGauss::shoot(ring->angle, angularSigma_) : ring->angle;
    const double azimuth = twopi * G4UniformRand();
    G4ThreeVector direction(std::sin(angle) * std::cos(azimuth),
                            std::sin(angle) * std::sin(azimuth), std::cos(angle));
    direction.rotateUz(incident);
    return {ring->hkl, direction};
}
