#include "GoldOptics.hh"
#include "Simulation.hh"

#include "G4SystemOfUnits.hh"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace diffraction {
namespace {

G4ThreeVector ScanOrientation(const G4ThreeVector& index)
{
    const G4ThreeVector x = G4ThreeVector(1, 1, 1).unit();
    const G4ThreeVector y = G4ThreeVector(-1, 1, 0).unit();
    return {index.dot(x), index.dot(y), index.dot(x.cross(y))};
}

bool WithinGold(const G4ThreeVector& offset, const G4ThreeVector& surfaceNormal)
{
    const G4ThreeVector across(surfaceNormal.z(), 0, -surfaceNormal.x());
    return std::abs(offset.dot(across)) < kGoldHalfLength
        && std::abs(offset.y()) < kGoldHalfHeight;
}

}

WhiteLaueLayout::WhiteLaueLayout(const Options& options)
    : detectorDistanceMm(options.detectorDistanceMm)
{
    if (!options.whiteLaue) {
        return;
    }
    if (options.laueCapillary) {
        capillary.emplace(options.TargetBackZMm(), options.capillarySourceToInletMm, options.capillaryLengthMm,
                          options.capillaryWorkingDistanceMm, options.capillarySemiMinorMm);
        sampleZMm = capillary->FocusZMm();
    } else if (options.laueAperture) {
        // Use the rear face of the thin W foil as the nominal focus reference.
        apertureZMm = options.TargetBackZMm() + options.laueApertureDistanceMm;
        apertureDiameterMm = options.laueApertureDiameterMm;
        sampleZMm = apertureZMm + options.laueApertureToAuMm;
    } else {
        sampleZMm = options.TargetBackZMm() + options.laueGapUm / 1000.0;
    }
}

bool WhiteLaueLayout::PassesAperture(const Ray& ray) const
{
    if (!HasAperture()) {
        return true;
    }
    const double dz = apertureZMm - ray.position.z();
    if (ray.direction.z() <= 0 || dz < -1e-8) {
        return false;
    }
    const double path = std::max(0.0, dz) / ray.direction.z();
    const auto point = ray.position + path * ray.direction;
    const double radius = 0.5 * apertureDiameterMm;
    return point.perp2() <= radius * radius;
}

GoldOptics::GoldOptics(const Options& options, const G4ThreeVector& center, int maxIndex,
                       double tiltX, double tiltY)
    : white_(options.whiteLaue), thicknessNm_(options.goldThicknessNm),
      detectorDistanceMm_(options.detectorDistanceMm),
      maximumEnergyKeV_(std::min(options.electronEnergyKeV, kGoldMaximumEnergyKeV)), center_(center)
{
    std::map<int, std::vector<Reflection>> byLength;
    for (int h = -maxIndex; h <= maxIndex; ++h) {
        for (int k = -maxIndex; k <= maxIndex; ++k) {
            for (int l = -maxIndex; l <= maxIndex; ++l) {
                const int square = h * h + k * k + l * l;
                if (square == 0 || (h - k) % 2 != 0 || (h - l) % 2 != 0) {
                    continue;
                }
                const G4ThreeVector index(h, k, l);
                auto normal = -(white_ ? index : ScanOrientation(index)).unit();
                normal.rotateX(tiltX);
                normal.rotateY(tiltY);
                byLength[square].push_back({{h, k, l}, normal, normal});
            }
        }
    }
    for (auto& [square, reflections] : byLength) {
        shells_.push_back({std::sqrt(static_cast<double>(square)), std::move(reflections)});
    }
}

void GoldOptics::SetRotation(double angle)
{
    surfaceNormal_.set(std::sin(angle), 0, std::cos(angle));
    for (auto& shell : shells_) {
        for (auto& reflection : shell.reflections) {
            reflection.normal = reflection.referenceNormal;
            reflection.normal.rotateY(angle);
        }
    }
}

TraceResult GoldOptics::TraceWhite(const Ray& ray, WhiteLaueRayPath* preview) const
{
    TraceResult result;
    if (ray.energyKeV >= kGoldMinimumEnergyKeV && ray.energyKeV <= maximumEnergyKeV_) {
        Trace(ray, 0.5 * ray.weight, 0.5 * ray.weight, {}, 1, result, preview);
    }
    return result;
}

void GoldOptics::Trace(const Ray& ray, double sigmaWeight, double piWeight,
                       const G4ThreeVector& sigmaAxis, int incidentOrder, TraceResult& result,
                       WhiteLaueRayPath* preview) const
{
    const double entranceCosine = ray.direction.dot(surfaceNormal_);
    if (entranceCosine <= 0 || sigmaWeight + piWeight <= 0) {
        return;
    }
    const double normalDistance = (center_ - ray.position).dot(surfaceNormal_);
    // The white foil can start on the Geant4 handoff plane. Allow roundoff
    // in the coordinates returned by the navigator on that shared boundary.
    if (normalDistance < -1e-8) {
        return;
    }
    const double distance = std::max(0.0, normalDistance) / entranceCosine;
    const auto front = (ray.position - center_) + distance * ray.direction;
    if (!WithinGold(front, surfaceNormal_)) {
        return;
    }
    if (preview) {
        preview->goldEntrance = center_ + front;
    }

    const double wavelength = kHcKeVAngstrom / ray.energyKeV;
    // In the thin limit the first zero of the rocking curve occurs at
    // |alpha| = lambda * gamma_out / thickness. Retain eight fringe widths.
    const double fringeWindow = 8.0 * wavelength / (10.0 * thicknessNm_);
    const double halfThicknessMm = 0.5 * thicknessNm_ * (nm / mm);
    const auto midpoint = front + (halfThicknessMm / entranceCosine) * ray.direction;
    const auto tangent = ray.direction - entranceCosine * surfaceNormal_;
    for (const auto& shell : shells_) {
        const CrystalDiffraction crystal(Element::Gold, shell.reciprocalLength, ray.energyKeV);
        const double sine = crystal.BraggSine();
        if (sine >= 1) {
            break;
        }
        const double deviationWindow = fringeWindow
            + 16.0 * sine * crystal.HalfWidthSine();
        for (const auto& reflection : shell.reflections) {
            const double incidence = ray.direction.dot(reflection.normal);
            if (incidence <= 0 || entranceCosine <= 2.0 * sine * reflection.normal.dot(surfaceNormal_)) {
                continue;
            }
            const auto reciprocalTangent = reflection.normal
                - reflection.normal.dot(surfaceNormal_) * surfaceNormal_;
            const auto outgoingTangent = tangent - 2.0 * sine * reciprocalTangent;
            const double normalSquared = 1.0 - outgoingTangent.mag2();
            if (normalSquared <= 0) {
                continue;
            }
            const double exitCosine = std::sqrt(normalSquared);
            if (std::abs(crystal.LaueDeviation(incidence, entranceCosine, exitCosine))
                > deviationWindow) {
                continue;
            }
            const auto outgoing = outgoingTangent + exitCosine * surfaceNormal_;
            const auto exit = midpoint + (halfThicknessMm / exitCosine) * outgoing;
            if (!WithinGold(exit, surfaceNormal_) || outgoing.z() <= 0) {
                continue;
            }

            double path;
            if (white_) {
                path = (detectorDistanceMm_ - exit.z()) / outgoing.z();
            } else {
                // Positive intersection with a cylinder centred on the sample's Y axis.
                const double a = outgoing.x() * outgoing.x() + outgoing.z() * outgoing.z();
                const double b = exit.x() * outgoing.x() + exit.z() * outgoing.z();
                const double c = exit.x() * exit.x() + exit.z() * exit.z()
                    - detectorDistanceMm_ * detectorDistanceMm_;
                const double discriminant = b * b - a * c;
                if (discriminant < 0) {
                    continue;
                }
                path = (-b + std::sqrt(discriminant)) / a;
            }
            const auto point = exit + path * outgoing;
            const double detectorAngle = std::atan2(point.x(), point.z()) / deg;
            if (path <= 0 || (white_
                    ? std::abs(point.x()) >= kWhiteDetectorHalfWidthMm
                      || std::abs(point.y()) >= kWhiteDetectorHalfWidthMm
                    : std::abs(point.y()) >= kArcHalfHeightMm
                      || detectorAngle < kArcMinDeg || detectorAngle >= -kArcMinDeg)) {
                continue;
            }

            const auto efficiency = crystal.Laue(incidence, entranceCosine, exitCosine, thicknessNm_);
            double weight;
            if (white_) {
                weight = sigmaWeight * efficiency.sigma + piWeight * efficiency.pi;
            } else {
                const double alignment = sigmaAxis.dot(ray.direction.cross(outgoing).unit());
                const double same = std::min(1.0, alignment * alignment);
                weight = sigmaWeight * (same * efficiency.sigma + (1.0 - same) * efficiency.pi)
                    + piWeight * ((1.0 - same) * efficiency.sigma + same * efficiency.pi);
            }
            if (std::isfinite(weight) && weight > 0) {
                const double angle = std::atan2(ray.direction.cross(outgoing).mag(),
                                                ray.direction.dot(outgoing)) / deg;
                result.hits.push_back({point.x(), point.y(), ray.energyKeV, angle, weight,
                                       incidentOrder, reflection.hkl, detectorAngle});
                if (preview) {
                    preview->diffraction.push_back({center_ + midpoint, center_ + exit,
                                                    center_ + point});
                }
            }
        }
    }
}

}
