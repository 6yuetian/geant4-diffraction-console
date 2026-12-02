#include "Beamline.hh"
#include "GoldOptics.hh"
#include "Simulation.hh"

#include "G4PhysicalConstants.hh"
#include "G4SystemOfUnits.hh"
#include "Randomize.hh"

#include <algorithm>
#include <cmath>
#include <optional>

namespace diffraction {
namespace {

constexpr double siliconCutoffWidths = 32.0;

G4ThreeVector Normal(double angle)
{
    return {-std::cos(angle), 0, std::sin(angle)};
}

G4ThreeVector Reflect(const G4ThreeVector& direction, const G4ThreeVector& normal)
{
    return direction - 2.0 * direction.dot(normal) * normal;
}

std::optional<G4ThreeVector> LaueDirection(const G4ThreeVector& incoming,
                                            const G4ThreeVector& surfaceNormal,
                                            const G4ThreeVector& planeNormal, double braggSine)
{
    // The reciprocal lattice vector lies in the film surface. Conserve the
    // tangential wavevector and choose the normal component leaving the rear.
    const auto tangential = incoming - incoming.dot(surfaceNormal) * surfaceNormal
        - 2.0 * braggSine * planeNormal;
    const double normalSquared = 1.0 - tangential.mag2();
    if (normalSquared <= 0) {
        return std::nullopt;
    }
    return tangential + std::sqrt(normalSquared) * surfaceNormal;
}

G4ThreeVector AtZ(const Ray& ray, double z)
{
    return ray.position + ((z - ray.position.z()) / ray.direction.z()) * ray.direction;
}

bool WithinFace(const G4ThreeVector& point, const G4ThreeVector& center,
                const G4ThreeVector& normal, double halfLength, double halfHeight)
{
    const G4ThreeVector offset = point - center;
    const G4ThreeVector tangent(normal.z(), 0, -normal.x());
    return std::abs(offset.dot(tangent)) < halfLength && std::abs(offset.y()) < halfHeight;
}

bool IntersectFace(const Ray& ray, const G4ThreeVector& center, const G4ThreeVector& normal,
                   double halfLength, double halfHeight, G4ThreeVector& point)
{
    const double cosine = normal.dot(ray.direction);
    if (std::abs(cosine) < 1e-10) {
        return false;
    }

    const double distance = normal.dot(center - ray.position) / cosine;
    if (distance <= 0) {
        return false;
    }

    point = ray.position + distance * ray.direction;
    return WithinFace(point, center, normal, halfLength, halfHeight);
}

}

Beamline::Beamline(const Options& options)
    : goldThicknessNm_(options.goldThicknessNm),
      handoffZMm_(options.HandoffZMm()),
      collimatorZMm_(options.CollimatorZMm()),
      collimatorRadiusMm_(0.5 * options.collimatorDiameterMm.value_or(0.0)),
      detectorDistanceMm_(options.detectorDistanceMm),
      siliconAngle_(std::asin(CrystalDiffraction(Element::Silicon, 1, kLineKeV).BraggCenterSine())),
      goldAngle_(std::asin(CrystalDiffraction(Element::Gold, 1, kLineKeV).BraggSine())
          + options.goldRockMicrorad * 1e-6),
      siliconNormal_(Normal(siliconAngle_)),
      goldPlaneNormal_(Normal(goldAngle_)),
      goldSurfaceNormal_(std::sin(goldAngle_), 0, std::cos(goldAngle_)),
      firstSilicon_(0, 0, kFirstSiZ),
      secondSilicon_((kSecondSiZ - kFirstSiZ) * std::tan(2 * siliconAngle_), 0, kSecondSiZ),
      goldCenter_(secondSilicon_.x(), 0, options.GoldZMm())
{
}

ReferencePath Beamline::GetReferencePath() const
{
    const G4ThreeVector incident(0, 0, 1);
    const CrystalDiffraction gold(Element::Gold, 1, kLineKeV);
    const auto outgoing = LaueDirection(incident, goldSurfaceNormal_, goldPlaneNormal_,
                                        gold.BraggSine()).value();
    const auto exit = GoldExitPoint(goldCenter_, incident, outgoing);
    const Ray diffracted{exit, outgoing, kLineKeV, 1};
    return {{0, 0, handoffZMm_}, firstSilicon_, secondSilicon_, goldCenter_, exit,
            AtZ(diffracted, GetDetectorZMm())};
}

G4ThreeVector Beamline::GoldExitPoint(const G4ThreeVector& front, const G4ThreeVector& incoming,
                                      const G4ThreeVector& outgoing) const
{
    // Use the midplane as the representative point of diffraction in the foil.
    const double halfThickness = 0.5 * goldThicknessNm_ * (nm / mm);
    return front + (halfThickness / incoming.dot(goldSurfaceNormal_)) * incoming
        + (halfThickness / outgoing.dot(goldSurfaceNormal_)) * outgoing;
}

TraceResult Beamline::Trace(const Ray& ray, int azimuthSamples, const GoldOptics* scan) const
{
    TraceResult result;
    if (ray.direction.z() <= 0 || ray.weight <= 0) {
        return result;
    }

    const auto openingPoint = AtZ(ray, collimatorZMm_);
    const double radialLimitSquared = collimatorRadiusMm_ > 0
        ? collimatorRadiusMm_ * collimatorRadiusMm_
        : kSlitHalfWidth * kSlitHalfWidth + kSlitHalfHeight * kSlitHalfHeight;
    // The circular cut holds for all rotations about the beam axis.
    // For a rectangular slit, first reject orbits that cannot meet it.
    if (openingPoint.perp2() >= radialLimitSquared) {
        return result;
    }

    int family;
    if (ray.energyKeV >= 57.0 && ray.energyKeV < 62.0) {
        family = 0;
    } else if (ray.energyKeV >= 170.0 && ray.energyKeV < 186.0) {
        family = 1;
    } else {
        return result;
    }

    const int order = 1 + 2 * family;
    const CrystalDiffraction silicon(Element::Silicon, order, ray.energyKeV);
    const CrystalDiffraction gold(Element::Gold, order, ray.energyKeV);
    const double transverse = ray.direction.perp();
    if (azimuthSamples == 0 || transverse < 1e-12) {
        Propagate(ray, family, silicon, gold, result, scan);
        return result;
    }

    // Before the slit the source is axially symmetric. Rotating position and
    // direction together leaves their correlation and polar angle unchanged.
    // Solve the first Si acceptance interval for cos(phi), then sample it with
    // weight interval/(2*pi*N) so that each orbit preserves its original measure.
    const double bias = siliconNormal_.z() * ray.direction.z();
    const double amplitude = -siliconNormal_.x() * transverse;
    const double center = silicon.BraggCenterSine();
    const double tolerance = siliconCutoffWidths * silicon.HalfWidthSine();
    const double minCos = std::max(-1.0, (bias - center - tolerance) / amplitude);
    const double maxCos = std::min(1.0, (bias - center + tolerance) / amplitude);
    if (minCos >= maxCos) {
        return result;
    }

    const double first = std::acos(maxCos);
    const double span = std::acos(minCos) - first;
    const double step = span / azimuthSamples;
    const double initialPhi = ray.direction.phi();
    const double sampleWeight = ray.weight * step / CLHEP::twopi;
    for (int branch : {-1, 1}) {
        for (int i = 0; i < azimuthSamples; ++i) {
            const double phi = branch * (first + (i + G4UniformRand()) * step);
            const double rotation = phi - initialPhi;
            Ray sample = ray;
            sample.position.rotateZ(rotation);
            sample.direction.rotateZ(rotation);
            sample.weight = sampleWeight;
            Propagate(sample, family, silicon, gold, result, scan);
        }
    }
    return result;
}

void Beamline::Propagate(const Ray& ray, int family, const CrystalDiffraction& silicon,
                         const CrystalDiffraction& gold, TraceResult& result, const GoldOptics* scan) const
{
    if (collimatorRadiusMm_ == 0) {
        const auto slit = AtZ(ray, collimatorZMm_);
        if (std::abs(slit.x()) >= kSlitHalfWidth || std::abs(slit.y()) >= kSlitHalfHeight) {
            return;
        }
    }

    const double incidentSi = ray.direction.dot(siliconNormal_);
    if (incidentSi <= 0 || std::abs(incidentSi - silicon.BraggCenterSine())
        > siliconCutoffWidths * silicon.HalfWidthSine()) {
        return;
    }

    G4ThreeVector firstPoint;
    if (!IntersectFace(ray, firstSilicon_, siliconNormal_, kSiliconHalfLength, kSiliconHalfHeight, firstPoint)) {
        return;
    }
    const Ray between{firstPoint, Reflect(ray.direction, siliconNormal_), ray.energyKeV, ray.weight};
    G4ThreeVector secondPoint;
    if (!IntersectFace(between, secondSilicon_, siliconNormal_, kSiliconHalfLength, kSiliconHalfHeight, secondPoint)) {
        return;
    }

    const auto si = silicon.ThickBragg(incidentSi);
    const double sigmaWeight = 0.5 * ray.weight * si.sigma * si.sigma;
    const double piWeight = 0.5 * ray.weight * si.pi * si.pi;
    result.monochromatorWeight[family] += sigmaWeight + piWeight;

    const Ray monochromatic{secondPoint, ray.direction, ray.energyKeV, ray.weight};
    if (scan) {
        scan->Trace(monochromatic, sigmaWeight, piWeight,
                    siliconNormal_.cross(ray.direction).unit(), 1 + 2 * family, result);
        return;
    }
    const double incidenceSine = ray.direction.dot(goldPlaneNormal_);
    const double entranceCosine = ray.direction.dot(goldSurfaceNormal_);
    G4ThreeVector front;
    if (incidenceSine <= 0 || entranceCosine <= 0
        || !IntersectFace(monochromatic, goldCenter_, goldSurfaceNormal_,
                          kGoldHalfLength, kGoldHalfHeight, front)) {
        return;
    }

    const auto outgoing = LaueDirection(ray.direction, goldSurfaceNormal_, goldPlaneNormal_,
                                        gold.BraggSine());
    if (!outgoing || outgoing->z() <= 0) {
        return;
    }
    const double exitCosine = outgoing->dot(goldSurfaceNormal_);
    const auto exit = GoldExitPoint(front, ray.direction, *outgoing);
    if (!WithinFace(exit, goldCenter_, goldSurfaceNormal_, kGoldHalfLength, kGoldHalfHeight)) {
        return;
    }

    const auto au = gold.Laue(incidenceSine, entranceCosine, exitCosine, goldThicknessNm_);
    const auto sigmaSi = siliconNormal_.cross(ray.direction).unit();
    const auto sigmaAu = ray.direction.cross(*outgoing).unit();
    const double alignment = sigmaSi.dot(sigmaAu);
    const double parallel = std::min(1.0, alignment * alignment);
    const double crossed = 1.0 - parallel;
    const double weight = sigmaWeight * (parallel * au.sigma + crossed * au.pi)
        + piWeight * (crossed * au.sigma + parallel * au.pi);
    if (!std::isfinite(weight) || weight <= 0) {
        return;
    }

    const double detectorZ = GetDetectorZMm();
    if (detectorZ <= exit.z()) {
        return;
    }
    const auto point = AtZ({exit, *outgoing, ray.energyKeV, weight}, detectorZ);
    const double x = point.x() - goldCenter_.x();
    const double y = point.y();
    if (x < kDetectorMinX || x >= kDetectorMinX + kPixelsX * kPixelPitch
        || y < kDetectorMinY || y >= kDetectorMinY + kPixelsY * kPixelPitch) {
        return;
    }

    const double angle = std::atan2(ray.direction.cross(*outgoing).mag(),
                                    ray.direction.dot(*outgoing)) / deg;
    result.hits.push_back({x, y, ray.energyKeV, angle, weight, 1 + 2 * family});
}

}
