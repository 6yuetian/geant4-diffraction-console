#pragma once

#include "G4Box.hh"
#include "G4Colour.hh"
#include "G4LogicalVolume.hh"
#include "G4NistManager.hh"
#include "G4PVPlacement.hh"
#include "G4RotationMatrix.hh"
#include "G4SystemOfUnits.hh"
#include "G4TessellatedSolid.hh"
#include "G4Transform3D.hh"
#include "G4TriangularFacet.hh"
#include "G4VisAttributes.hh"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <locale>
#include <memory>
#include <stdexcept>
#include <string>

namespace console_cad {

inline void Place(const std::filesystem::path& filename, G4LogicalVolume* world)
{
    if (filename.empty()) {
        return;
    }
    std::ifstream stream(filename);
    stream.imbue(std::locale::classic());
    int count = 0;
    std::string material;
    double x, y, z, angleX, angleY, angleZ;
    if (!(stream >> count >> material >> x >> y >> z >> angleX >> angleY >> angleZ)
        || count < 4 || count > 100000 || !std::isfinite(x) || !std::isfinite(y)
        || !std::isfinite(z) || !std::isfinite(angleX) || !std::isfinite(angleY)
        || !std::isfinite(angleZ)) {
        throw std::runtime_error("Invalid CAD mesh header: " + filename.u8string());
    }
    auto* medium = G4NistManager::Instance()->FindOrBuildMaterial(material, true, false);
    if (!medium) {
        throw std::runtime_error("Unknown CAD material: " + material);
    }
    const auto* bounds = dynamic_cast<const G4Box*>(world->GetSolid());
    if (!bounds) {
        throw std::runtime_error("CAD placement requires a box-shaped world.");
    }
    const G4ThreeVector translation(x * mm, y * mm, z * mm);
    G4RotationMatrix rotation;
    rotation.rotateX(angleX * deg);
    rotation.rotateY(angleY * deg);
    rotation.rotateZ(angleZ * deg);
    auto solid = std::make_unique<G4TessellatedSolid>("ImportedCADMesh");
    for (int index = 0; index < count; ++index) {
        G4ThreeVector vertices[3];
        for (auto& vertex : vertices) {
            double vx, vy, vz;
            if (!(stream >> vx >> vy >> vz) || !std::isfinite(vx)
                || !std::isfinite(vy) || !std::isfinite(vz)) {
                throw std::runtime_error("Invalid coordinates in CAD mesh.");
            }
            vertex = {vx * mm, vy * mm, vz * mm};
            const auto point = rotation * vertex + translation;
            if (std::abs(point.x()) >= bounds->GetXHalfLength()
                || std::abs(point.y()) >= bounds->GetYHalfLength()
                || std::abs(point.z()) >= bounds->GetZHalfLength()) {
                throw std::runtime_error("CAD mesh does not fit inside the simulation world.");
            }
        }
        auto facet = std::make_unique<G4TriangularFacet>(vertices[0], vertices[1], vertices[2], ABSOLUTE);
        if (!solid->AddFacet(facet.get())) {
            throw std::runtime_error("Geant4 rejected a CAD facet.");
        }
        facet.release();
    }
    std::string extra;
    if (stream >> extra) {
        throw std::runtime_error("Unexpected data after CAD facets.");
    }
    solid->SetSolidClosed(true);
    auto* logical = new G4LogicalVolume(solid.release(), medium, "ImportedCAD");
    auto* colour = new G4VisAttributes(G4Colour(0.89, 0.60, 0.18, 0.65));
    colour->SetForceWireframe(true);
    logical->SetVisAttributes(colour);
    auto* placement = new G4PVPlacement(G4Transform3D(rotation, translation), logical,
                                        "ImportedCAD", world, false, 0);
    if (placement->CheckOverlaps(1000, 0., false)) {
        throw std::runtime_error("The CAD part overlaps an existing simulation volume. Adjust its placement.");
    }
    std::cout << "Imported CAD: " << count << " facets, " << material
              << ", placement (mm) " << x << ", " << y << ", " << z << std::endl;
}

}  // namespace console_cad
