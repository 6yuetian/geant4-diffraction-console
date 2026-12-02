#include "SingleCrystalDiffraction.hh"

#include "G4PhysicalConstants.hh"
#include "G4SystemOfUnits.hh"
#include "Randomize.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numeric>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
constexpr double latticeAngstrom = 4.0782;

// Lobato and Van Dyck (2014), neutral Au. g is in cycles per angstrom.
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

G4ThreeVector AsVector(const MillerIndices& indices)
{
    return {static_cast<double>(indices[0]), static_cast<double>(indices[1]),
            static_cast<double>(indices[2])};
}

bool AllowedReflection(const MillerIndices& hkl)
{
    const int parity = std::abs(hkl[0]) % 2;
    return std::abs(hkl[1]) % 2 == parity && std::abs(hkl[2]) % 2 == parity;
}

using Matrix = std::vector<std::vector<double>>;
using Wave = std::vector<std::complex<double>>;

Wave Propagate(Matrix generator, double thicknessAngstrom)
{
    double maxRowSum = 0.0;
    for (const auto& row : generator) {
        double rowSum = 0.0;
        for (double coefficient : row) {
            rowSum += std::abs(coefficient);
        }
        maxRowSum = std::max(maxRowSum, rowSum);
    }

    // Bound the norm of each step, then apply its matrix exponential to the wave.
    // At norm 0.75 the omitted terms after order 16 are below double precision.
    const int steps = std::max(1, static_cast<int>(std::ceil(thicknessAngstrom * maxRowSum / 0.75)));
    const double dz = thicknessAngstrom / steps;
    for (auto& row : generator) {
        for (auto& coefficient : row) {
            coefficient *= dz;
        }
    }

    const std::size_t size = generator.size();
    Wave wave(size), term(size), next(size);
    wave.front() = 1.0;
    for (int step = 0; step < steps; ++step) {
        term = wave;
        for (int order = 1; order <= 16; ++order) {
            for (std::size_t i = 0; i < size; ++i) {
                const auto& row = generator[i];
                const auto sum = std::inner_product(row.begin(), row.end(), term.begin(),
                                                    std::complex<double>{});
                next[i] = std::complex<double>{-sum.imag(), sum.real()} / static_cast<double>(order);
                wave[i] += next[i];
            }
            term.swap(next);
        }
    }
    return wave;
}
} // namespace

SingleCrystalDiffraction::SingleCrystalDiffraction(double kineticEnergy, double thickness,
                                                   const MillerIndices& zone,
                                                   const G4ThreeVector& localIncident,
                                                   double maxReciprocalAngstrom)
    : referenceIncident_(localIncident),
      wavelength_(twopi * hbarc / std::sqrt(kineticEnergy * (kineticEnergy + 2 * electron_mass_c2)))
{
    const double lambda = wavelength_ / angstrom;
    const double gamma = 1.0 + kineticEnergy / electron_mass_c2;
    const auto normal = AsVector(zone).unit();
    // The in-plane reference fixes the azimuth of the diffraction pattern.
    G4ThreeVector xAxis;
    if (zone == MillerIndices{0, 0, 1}) {
        xAxis = {1, 0, 0};
    } else if (zone == MillerIndices{1, 1, 0}) {
        xAxis = {0, 0, 1};
    } else {
        xAxis = G4ThreeVector(1, -1, 0).unit();
    }
    const auto yAxis = normal.cross(xAxis);

    std::vector<ElectronExit> exits{{{0, 0, 0}, localIncident}};
    const int maxIndex = static_cast<int>(std::floor(maxReciprocalAngstrom * latticeAngstrom));
    for (int h = -maxIndex; h <= maxIndex; ++h) {
        for (int k = -maxIndex; k <= maxIndex; ++k) {
            for (int l = -maxIndex; l <= maxIndex; ++l) {
                const MillerIndices hkl{h, k, l};
                if (hkl == MillerIndices{0, 0, 0} || !AllowedReflection(hkl) ||
                    h * zone[0] + k * zone[1] + l * zone[2] != 0) {
                    continue;
                }
                const auto g = AsVector(hkl) / latticeAngstrom;
                if (g.mag2() > maxReciprocalAngstrom * maxReciprocalAngstrom) {
                    continue;
                }
                const double x = localIncident.x() + lambda * g.dot(xAxis);
                const double y = localIncident.y() + lambda * g.dot(yAxis);
                // Match the transverse wavevector at the exit and conserve energy.
                const double zSquared = 1.0 - x * x - y * y;
                if (zSquared > 0) {
                    exits.push_back({hkl, {x, y, std::sqrt(zSquared)}});
                }
            }
        }
    }

    // d(psi)/dz = i B psi, with z in angstroms and flux-normalized amplitudes.
    // The exact forward Ewald mismatch is on the diagonal, and each pair of
    // beams is coupled by the structure factor at their reciprocal difference.
    const double coupling = lambda * gamma * 4.0 / std::pow(latticeAngstrom, 3);
    const std::size_t size = exits.size();
    Matrix generator(size, std::vector<double>(size));
    for (std::size_t i = 0; i < size; ++i) {
        const auto gi = AsVector(exits[i].hkl) / latticeAngstrom;
        const double cosI = exits[i].direction.z();
        generator[i][i] = twopi * (cosI - localIncident.z()) / lambda;
        for (std::size_t j = 0; j < i; ++j) {
            const auto gj = AsVector(exits[j].hkl) / latticeAngstrom;
            const double cosJ = exits[j].direction.z();
            const double coefficient = coupling * GoldScatteringFactor((gi - gj).mag2())
                / std::sqrt(cosI * cosJ);
            generator[i][j] = generator[j][i] = coefficient;
        }
    }
    const auto wave = Propagate(std::move(generator), thickness / angstrom);
    double cumulative = 0.0;
    for (std::size_t i = 0; i < size; ++i) {
        cumulative += std::norm(wave[i]);
        beams_.push_back({exits[i], cumulative});
    }
    if (!std::isfinite(cumulative) || std::abs(cumulative - 1.0) > 1e-8) {
        throw std::runtime_error("Crystal wave propagation failed to conserve elastic probability");
    }
    for (auto& beam : beams_) {
        beam.cumulativeProbability /= cumulative;
    }
}

ElectronExit SingleCrystalDiffraction::Sample() const
{
    const double sample = G4UniformRand();
    const auto beam = std::upper_bound(beams_.begin(), beams_.end(), sample,
        [](double value, const Beam& candidate) { return value < candidate.cumulativeProbability; });
    return beam->exit;
}

ElectronExit SingleCrystalDiffraction::Sample(const G4ThreeVector& localIncident) const
{
    const auto exit = Sample();
    if (exit.hkl == MillerIndices{}) {
        return {exit.hkl, localIncident};
    }

    // Keep the chosen reciprocal vector but conserve the transverse
    // wavevector for the actual incident direction.
    const auto transverseShift = localIncident - referenceIncident_;
    const double x = exit.direction.x() + transverseShift.x();
    const double y = exit.direction.y() + transverseShift.y();
    const double zSquared = 1.0 - x * x - y * y;
    if (zSquared <= 0) {
        return {{}, localIncident};
    }
    return {exit.hkl, {x, y, std::sqrt(zSquared)}};
}
