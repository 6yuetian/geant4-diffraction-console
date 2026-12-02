#pragma once

#include "G4EmLivermorePhysics.hh"
#include "G4EmParameters.hh"
#include "G4EmPenelopePhysics.hh"
#include "G4EmStandardPhysics_option4.hh"
#include "G4LogicalVolume.hh"
#include "G4Material.hh"
#include "G4ParticleDefinition.hh"
#include "G4StepLimiterPhysics.hh"
#include "G4SystemOfUnits.hh"
#include "G4Track.hh"
#include "G4UserLimits.hh"
#include "G4VPhysicalVolume.hh"
#include "G4VModularPhysicsList.hh"

#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

namespace console_physics {

enum class Model { fast, livermore, penelope, option4 };

struct Settings {
    explicit Settings(Model preset) : model(preset) {}

    Model model;
    std::optional<double> stepMaxUm, electronMinKeV, photonMinKeV;
    std::optional<double> productionCutUm, stepFraction, finalRangeUm, stoppingEnergyKeV;

    bool HasEM() const { return model != Model::fast; }
    bool HasTrackingLimits() const { return stepMaxUm || electronMinKeV || photonMinKeV; }
};

inline const char* Name(Model model)
{
    switch (model) {
    case Model::fast: return "fast";
    case Model::livermore: return "livermore";
    case Model::penelope: return "penelope";
    case Model::option4: return "option4";
    }
    throw std::invalid_argument("Unknown electromagnetic physics model");
}

inline double Number(const std::string& value, const std::string& flag, double lower, double upper)
{
    char* end = nullptr;
    const auto* start = value.c_str();
    const double number = std::strtod(start, &end);
    if (end == start || *end != '\0' || !std::isfinite(number) || number < lower || number > upper) {
        throw std::invalid_argument("Invalid value for " + flag + " (see --help)");
    }
    return number;
}

inline bool Parse(Settings& settings, const std::string& flag, const std::string& value)
{
    if (flag == "--physics-model") {
        if (value == "fast") settings.model = Model::fast;
        else if (value == "livermore") settings.model = Model::livermore;
        else if (value == "penelope") settings.model = Model::penelope;
        else if (value == "option4") settings.model = Model::option4;
        else throw std::invalid_argument("Unknown --physics-model: " + value);
    } else if (flag == "--max-material-step-um") {
        settings.stepMaxUm = Number(value, flag, 0.001, 100000);
    } else if (flag == "--electron-min-kev") {
        settings.electronMinKeV = Number(value, flag, 0, 1000);
    } else if (flag == "--photon-min-kev") {
        settings.photonMinKeV = Number(value, flag, 0, 1000);
    } else if (flag == "--production-cut-um") {
        settings.productionCutUm = Number(value, flag, 0.001, 100000);
    } else if (flag == "--step-fraction") {
        settings.stepFraction = Number(value, flag, 0.001, 1);
    } else if (flag == "--step-final-range-um") {
        settings.finalRangeUm = Number(value, flag, 0.001, 100000);
    } else if (flag == "--em-stopping-kev") {
        settings.stoppingEnergyKeV = Number(value, flag, 0.01, 1000);
    } else {
        return false;
    }
    return true;
}

inline void Validate(const Settings& settings, bool permitsFast)
{
    if (!settings.HasEM() && !permitsFast) {
        throw std::invalid_argument("This model requires electromagnetic physics");
    }
    if (!settings.HasEM() && (settings.photonMinKeV || settings.productionCutUm || settings.stepFraction
                              || settings.finalRangeUm || settings.stoppingEnergyKeV)) {
        throw std::invalid_argument("Photon, production and energy-loss settings require an EM model");
    }
    if (bool(settings.stepFraction) != bool(settings.finalRangeUm)) {
        throw std::invalid_argument("--step-fraction and --step-final-range-um must be given together");
    }
}

inline void Help(std::ostream& out, bool permitsFast)
{
    out << "  --physics-model " << (permitsFast ? "fast|" : "") << "livermore|penelope|option4\n"
        << "  --max-material-step-um N    Max step for charged tracks in material (0.001..100000 um)\n"
        << "  --electron-min-kev N        e-/e+ tracking cut (0..1000 keV)\n"
        << "  --photon-min-kev N          Gamma tracking cut with EM (0..1000 keV)\n"
        << "  --production-cut-um N      EM secondary production range cut (0.001..100000 um)\n"
        << "  --step-fraction N           EM e-/e+ energy-loss StepFunction fraction (0.001..1)\n"
        << "  --step-final-range-um N     EM StepFunction final range (0.001..100000 um)\n"
        << "  --em-stopping-kev N         Continuous-loss e-/e+ stopping energy (0.01..1000 keV)\n";
    if (permitsFast) {
        out << "                              EM choices are material-transport controls without Bragg diffraction.\n";
    }
}

inline G4VPhysicsConstructor* MakeEM(Model model)
{
    switch (model) {
    case Model::livermore: return new G4EmLivermorePhysics(0);
    case Model::penelope: return new G4EmPenelopePhysics(0);
    case Model::option4: return new G4EmStandardPhysics_option4(0);
    case Model::fast: break;
    }
    throw std::invalid_argument("Fast diffraction is not an EM constructor");
}

inline void ConfigureEM(const Settings& settings, G4VUserPhysicsList& physics, bool tungsten)
{
    auto* em = G4EmParameters::Instance();
    if (tungsten) {
        em->SetFluo(true);
        // Retain the measured Bearden W lines used to align the Si optics.
        em->SetBeardenFluoDir(true);
        em->SetPixe(true);
        em->SetDeexcitationIgnoreCut(true);
        em->SetStepFunction(0.2, 2 * um);
    }
    if (settings.stepFraction && settings.finalRangeUm) {
        em->SetStepFunction(*settings.stepFraction, *settings.finalRangeUm * um);
    }
    if (settings.stoppingEnergyKeV) {
        em->SetLowestElectronEnergy(*settings.stoppingEnergyKeV * keV);
    }
    physics.SetDefaultCutValue(settings.productionCutUm.value_or(0.1) * um);
}

class TrackLimits final : public G4UserLimits {
public:
    TrackLimits(double maxStep, const Settings& settings)
        : G4UserLimits(maxStep), electron_(settings.electronMinKeV.value_or(0.) * keV),
          photon_(settings.photonMinKeV.value_or(0.) * keV) {}

    G4double GetUserMinEkine(const G4Track& track) override
    {
        const auto pdg = track.GetDefinition()->GetPDGEncoding();
        if (pdg == 11 || pdg == -11) return electron_;
        if (pdg == 22) return photon_;
        return 0.;
    }

private:
    double electron_, photon_;
};

class GeometryLimits {
public:
    void Apply(const Settings& settings, G4LogicalVolume* world)
    {
        if (!settings.HasTrackingLimits()) {
            return;
        }
        const double materialStep = settings.stepMaxUm ? *settings.stepMaxUm * um : DBL_MAX;
        material_ = std::make_unique<TrackLimits>(materialStep, settings);
        vacuum_ = std::make_unique<TrackLimits>(DBL_MAX, settings);
        ApplyTo(world);
    }

private:
    void ApplyTo(G4LogicalVolume* volume)
    {
        const bool vacuum = volume->GetMaterial()->GetName() == "G4_Galactic";
        volume->SetUserLimits(vacuum ? vacuum_.get() : material_.get());
        for (std::size_t child = 0; child < volume->GetNoDaughters(); ++child) {
            ApplyTo(volume->GetDaughter(child)->GetLogicalVolume());
        }
    }

    std::unique_ptr<TrackLimits> material_, vacuum_;
};

inline void Report(const Settings& settings, bool tungsten)
{
    auto& out = std::cout;
    out << "Physics: " << Name(settings.model) << '\n'
        << "Tracking limits: max material step (um)=";
    if (settings.stepMaxUm) out << *settings.stepMaxUm;
    else out << "unset";
    out << "; e-/e+ min (keV)=" << settings.electronMinKeV.value_or(0.)
        << "; gamma min (keV)=" << settings.photonMinKeV.value_or(0.) << '\n';
    if (settings.HasEM()) {
        out << "EM: production range cut (um)=" << settings.productionCutUm.value_or(0.1);
        if (settings.stepFraction || tungsten) {
            out << "; electron StepFunction=" << settings.stepFraction.value_or(0.2)
                << ", " << settings.finalRangeUm.value_or(2.) << " um";
        } else {
            out << "; electron StepFunction=constructor preset";
        }
        out << "; continuous-loss stopping energy (keV)="
            << G4EmParameters::Instance()->LowestElectronEnergy() / keV << '\n';
    }
    out << std::flush;
}

}  // namespace console_physics
