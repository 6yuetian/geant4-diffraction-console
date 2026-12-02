#include "Capillary.hh"

#include "G4PhysicalConstants.hh"

#include <algorithm>
#include <cmath>
#include <complex>
#include <iterator>

namespace diffraction {
namespace {

struct Attenuation {
    double energyKeV;
    double massCoefficient;
};

// NIST XCOM borosilicate glass (Pyrex); total mass attenuation, cm²/g.
constexpr Attenuation glass[] = {
    {5, 126.0}, {6, 75.00}, {8, 32.69}, {10, 17.05}, {15, 5.217},
    {20, 2.297}, {30, 0.7987}, {40, 0.4341}, {50, 0.3022}, {60, 0.2417},
    {80, 0.1890}, {100, 0.1657}, {150, 0.1389}, {200, 0.1246},
};

double Reflectivity(double energy, double sine)
{
    const auto* upper = std::lower_bound(std::begin(glass) + 1, std::end(glass), energy,
        [](const auto& row, double value) { return row.energyKeV < value; });
    const auto& lower = *(upper - 1);
    const double fraction = std::log(energy / lower.energyKeV)
        / std::log(upper->energyKeV / lower.energyKeV);
    const double massCoefficient = lower.massCoefficient
        * std::pow(upper->massCoefficient / lower.massCoefficient, fraction);
    const double attenuationPerCm = 2.23 * massCoefficient;
    const double wavelengthCm = 1e-8 * kHcKeVAngstrom / energy;
    // Smooth glass, grazing-incidence Fresnel approximation. The critical
    // angle in radians is approximately 0.030 / E_keV.
    const double critical = 0.030 / energy;
    const double beta = attenuationPerCm * wavelengthCm / (4 * CLHEP::pi);
    const auto normalWave = std::sqrt(std::complex<double>(
        sine * sine - critical * critical, 2 * beta));
    return std::clamp(std::norm((sine - normalWave) / (sine + normalWave)), 0.0, 1.0);
}

G4ThreeVector AtZ(const G4ThreeVector& origin, const G4ThreeVector& direction, double z)
{
    return origin + ((z - origin.z()) / direction.z()) * direction;
}

}

EllipsoidalCapillary::EllipsoidalCapillary(double sourceZ, double sourceToInlet, double length,
                                           double workingDistance, double semiMinor)
    : inletZ_(sourceZ + sourceToInlet),
      outletZ_(inletZ_ + length),
      focusZ_(outletZ_ + workingDistance),
      centerZ_(0.5 * (sourceZ + focusZ_)),
      semiMinor_(semiMinor),
      semiMajor_(std::hypot(focusZ_ - centerZ_, semiMinor_))
{
}

double EllipsoidalCapillary::BoreRadiusMm(double z) const
{
    const double u = (z - centerZ_) / semiMajor_;
    return semiMinor_ * std::sqrt(std::max(0.0, 1 - u * u));
}

G4ThreeVector EllipsoidalCapillary::ScaledPosition(const G4ThreeVector& point) const
{
    return {point.x() / semiMinor_, point.y() / semiMinor_,
            (point.z() - centerZ_) / semiMajor_};
}

std::optional<CapillaryRay> EllipsoidalCapillary::Trace(const Ray& ray) const
{
    if (ray.position.z() > inletZ_ + 1e-8 || ray.direction.z() <= 0 || ray.weight <= 0
        || ray.energyKeV < glass[0].energyKeV || ray.energyKeV > glass[std::size(glass) - 1].energyKeV) {
        return std::nullopt;
    }

    const auto entrance = AtZ(ray.position, ray.direction, inletZ_);
    const auto position = ScaledPosition(entrance);
    const double c = position.mag2() - 1.0;
    if (c >= 0) {
        return std::nullopt;
    }

    const auto straightExit = AtZ(entrance, ray.direction, outletZ_);
    // A chord with both ends inside the convex ellipsoid stays inside the bore.
    if (ScaledPosition(straightExit).mag2() <= 1.0) {
        return CapillaryRay{{straightExit, ray.direction, ray.energyKeV, ray.weight}, false};
    }

    const G4ThreeVector direction(ray.direction.x() / semiMinor_, ray.direction.y() / semiMinor_,
                                  ray.direction.z() / semiMajor_);
    const double a = direction.mag2();
    const double b = position.dot(direction);
    const double discriminant = std::sqrt(b * b - a * c);
    const double distance = b >= 0 ? -c / (b + discriminant) : (discriminant - b) / a;
    const auto wall = entrance + distance * ray.direction;
    const auto scaledWall = ScaledPosition(wall);
    const auto normal = G4ThreeVector(scaledWall.x() / semiMinor_, scaledWall.y() / semiMinor_,
                                      scaledWall.z() / semiMajor_).unit();
    const double sine = ray.direction.dot(normal);
    const auto reflected = ray.direction - 2 * sine * normal;
    if (reflected.z() <= 0 || wall.z() >= outletZ_) {
        return std::nullopt;
    }
    const auto exit = AtZ(wall, reflected, outletZ_);
    if (ScaledPosition(exit).mag2() > 1.0) {
        return std::nullopt;
    }

    const double weight = ray.weight * Reflectivity(ray.energyKeV, sine);
    return CapillaryRay{{exit, reflected, ray.energyKeV, weight}, true, wall};
}

}
