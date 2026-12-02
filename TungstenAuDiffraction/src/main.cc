#include "Simulation.hh"
#include "GoldOptics.hh"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

void Usage(std::ostream& out)
{
    out << "Usage: tungsten_au [options]\n"
        << "  --mode tungsten|mono|white-laue  W + Si optics, ideal source + Si, or white-beam Au Laue\n"
        << "  --scan-macro PATH      Rotation macro for tungsten or mono (static geometry with --vis)\n"
        << "  --laue-aperture-distance-mm MM  W rear face to a circular aperture (10)\n"
        << "  --laue-aperture-diameter-mm MM  Circular aperture diameter (1)\n"
        << "  --laue-aperture-to-au-mm MM     Aperture to Au entrance (1)\n"
        << "  --laue-capillary        Use a single-bounce ellipsoidal capillary for white Laue\n"
        << "  --capillary-source-to-inlet-mm MM  W rear face to capillary inlet (12)\n"
        << "  --capillary-length-mm MM            Reflective length (110)\n"
        << "  --capillary-working-distance-mm MM Outlet to Au at the focus (20)\n"
        << "  --capillary-semi-minor-mm MM        Ellipsoid semi-minor axis (0.10)\n"
        << "  --laue-no-aperture     Use the open-beam white-Laue geometry\n"
        << "  --laue-gap-um UM       W rear face to Au entrance for open-beam Laue (10)\n"
        << "  --laue-tilt-x-deg DEG  Rotate white-Laue crystal axes about X (0)\n"
        << "  --laue-tilt-y-deg DEG  Then rotate white-Laue crystal axes about Y (0)\n"
        << "  --laue-max-index N     Maximum |h|, |k|, |l| (4, white-laue)\n"
        << "  --vis                   Open the interactive viewer (default off)\n"
        << "  --threads N             Batch Geant4 workers (16)\n"
        << "  --events N              Primaries per exposure (1000000 for W, 10000 mono or --vis)\n"
        << "  --electron-energy-kev KEV    Electron kinetic energy (200; 10–1000)\n"
        << "  --beam-divergence-mrad N     Electron beam Gaussian slope sigma per axis (0; 0–100)\n"
        << "  --tungsten-thickness-um UM   W foil thickness (20; 1–1000)\n"
        << "  --tungsten-to-sample-mm MM   W rear face to Au along z in tungsten/mono modes\n"
        << "  --collimator-distance-mm MM  W rear face to the collimator in tungsten/mono (default z=40 mm)\n"
        << "  --collimator-diameter-mm MM  Use a circular collimator opening (0.001–50; default rectangular slit)\n"
        << "  --detector-distance-mm MM    Au to detector along z, or radius in a scan (60; 2–2000)\n"
        << "  --seed N                Positive random seed (143597)\n"
        << "  --output PATH           Output directory (existing DAT results are replaced)\n"
        << "  --shared-output PATH    Mirror DAT to this directory\n"
        << "  --no-shared-output     Save DAT only in the local output directory\n"
        << "  --au-thickness-nm NM    Au film thickness (100)\n"
        << "  --au-rock-urad URAD     Offset of the Au incidence angle (0)\n"
        << "  --azimuth-samples N     Samples per accepted interval (64, 0 for direct tracing)\n"
        << "  --energy-kev KEV        Energy of the mono source (59.318847)\n";
#ifdef GEANT4_CONSOLE_PHYSICS
    console_physics::Help(out, false);
#endif
}

long Integer(const std::string& value, const std::string& option, long lower, long upper)
{
    std::size_t end = 0;
    try {
        const auto n = std::stol(value, &end);
        if (end == value.size() && n >= lower && n <= upper) {
            return n;
        }
    } catch (const std::logic_error&) {
    }
    throw std::invalid_argument("Invalid integer for " + option + ": " + value);
}

double Real(const std::string& value, const std::string& option, double lower, double upper)
{
    std::size_t end = 0;
    try {
        const auto x = std::stod(value, &end);
        if (end == value.size() && std::isfinite(x) && x >= lower && x <= upper) {
            return x;
        }
    } catch (const std::logic_error&) {
    }
    throw std::invalid_argument("Invalid value for " + option + ": " + value);
}

void ReadScanMacro(const std::filesystem::path& filename, diffraction::Options& options,
                   bool eventsSet)
{
    std::ifstream input(filename);
    if (!input) {
        throw std::runtime_error("Cannot open scan macro: " + filename.u8string());
    }
    std::string text;
    for (int lineNumber = 1; std::getline(input, text); ++lineNumber) {
        std::istringstream line(text.substr(0, text.find('#')));
        std::string command;
        if (!(line >> command)) {
            continue;
        }
        const std::string where = filename.u8string() + ":" + std::to_string(lineNumber);
        std::string first;
        std::string second;
        std::string third;
        std::string extra;
        if (!(line >> first)) {
            throw std::invalid_argument(where + ": missing argument for " + command);
        }
        if (command == "/xrd/scan/range") {
            if (!(line >> second >> third) || line >> extra) {
                throw std::invalid_argument(where + ": expected start end step in degrees");
            }
            const double start = Real(first, where, -85, 85);
            const double end = Real(second, where, -85, 85);
            const double step = Real(third, where, 0.000001, 170);
            const double steps = (end - start) / step;
            if (steps < 0 || steps >= 10000) {
                throw std::invalid_argument(where + ": expected ascending range with at most 10000 angles");
            }
            for (int i = 0; i <= std::floor(steps + 1e-9); ++i) {
                options.scanAnglesDeg.push_back(start + i * step);
            }
        } else if (command == "/xrd/scan/angle" && !(line >> extra)) {
            options.scanAnglesDeg.push_back(Real(first, where, -85, 85));
        } else if (command == "/xrd/scan/events" && !(line >> extra)) {
            const int events = Integer(first, where, 1, 2000000000L);
            if (!eventsSet) {
                options.events = events;
            }
        } else {
            throw std::invalid_argument(where + ": invalid scan command " + command);
        }
    }
    if (input.bad() || options.scanAnglesDeg.empty()) {
        throw std::invalid_argument(filename.u8string() + ": unable to read any scan angles");
    }
}

diffraction::Options Parse(int argc, char** argv)
{
    diffraction::Options options;
    bool eventsSet = false;
    bool energySet = false;
    bool electronSourceSet = false;
    bool laueGeometrySet = false;
    bool apertureGeometrySet = false;
    bool capillaryGeometrySet = false;
    bool rockingSet = false;
    std::filesystem::path scanMacro;
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--vis") {
            options.visualize = true;
            continue;
        }
        if (flag == "--no-shared-output") {
            options.sharedOutput.clear();
            continue;
        }
        if (flag == "--laue-no-aperture") {
            options.laueAperture = false;
            laueGeometrySet = true;
            continue;
        }
        if (flag == "--laue-capillary") {
            options.laueCapillary = true;
            laueGeometrySet = true;
            continue;
        }
        if (i + 1 >= argc) {
            throw std::invalid_argument("Missing value for " + flag);
        }
        const std::string value = argv[++i];

        if (flag == "--mode") {
            if (value != "mono" && value != "tungsten" && value != "white-laue") {
                throw std::invalid_argument("Mode must be tungsten, mono, or white-laue");
            }
            options.mono = value == "mono";
            options.whiteLaue = value == "white-laue";
        } else if (flag == "--scan-macro") {
            if (value.empty()) {
                throw std::invalid_argument("Scan macro path is empty");
            }
            scanMacro = std::filesystem::u8path(value);
        } else if (flag == "--laue-aperture-distance-mm") {
            // The aperture must be on or downstream of the W handoff plane.
            options.laueApertureDistanceMm = Real(value, flag, diffraction::kHandoffGapMm, 3000);
            apertureGeometrySet = true;
        } else if (flag == "--laue-aperture-diameter-mm") {
            options.laueApertureDiameterMm = Real(value, flag, 0.001, 3000);
            apertureGeometrySet = true;
        } else if (flag == "--laue-aperture-to-au-mm") {
            options.laueApertureToAuMm = Real(value, flag, 0.001, 3000);
            apertureGeometrySet = true;
        } else if (flag == "--capillary-source-to-inlet-mm") {
            options.capillarySourceToInletMm = Real(value, flag, diffraction::kHandoffGapMm, 3000);
            capillaryGeometrySet = true;
        } else if (flag == "--capillary-length-mm") {
            options.capillaryLengthMm = Real(value, flag, 0.001, 3000);
            capillaryGeometrySet = true;
        } else if (flag == "--capillary-working-distance-mm") {
            options.capillaryWorkingDistanceMm = Real(value, flag, 0.001, 3000);
            capillaryGeometrySet = true;
        } else if (flag == "--capillary-semi-minor-mm") {
            options.capillarySemiMinorMm = Real(value, flag, 0.001, 3000);
            capillaryGeometrySet = true;
        } else if (flag == "--laue-gap-um") {
            options.laueGapUm = Real(value, flag, 10, 10000);
            options.laueAperture = false;
            laueGeometrySet = true;
        } else if (flag == "--laue-tilt-x-deg") {
            options.laueTiltXDeg = Real(value, flag, -180, 180);
            laueGeometrySet = true;
        } else if (flag == "--laue-tilt-y-deg") {
            options.laueTiltYDeg = Real(value, flag, -180, 180);
            laueGeometrySet = true;
        } else if (flag == "--laue-max-index") {
            options.laueMaxIndex = Integer(value, flag, 1, 8);
            laueGeometrySet = true;
        } else if (flag == "--events") {
            options.events = Integer(value, flag, 1, 2000000000L);
            eventsSet = true;
        } else if (flag == "--threads") {
            options.threads = Integer(value, flag, 1, 256);
        } else if (flag == "--seed") {
            options.seed = Integer(value, flag, 1, 2147483647L);
#ifdef GEANT4_CONSOLE_CAD
        } else if (flag == "--cad-mesh" && !value.empty()) {
            options.cadMesh = std::filesystem::u8path(value);
#endif
#ifdef GEANT4_CONSOLE_PHYSICS
        } else if (console_physics::Parse(options.physics, flag, value)) {
#endif
        } else if (flag == "--output") {
            if (value.empty()) {
                throw std::invalid_argument("Output path is empty");
            }
            options.output = std::filesystem::u8path(value);
        } else if (flag == "--shared-output") {
            if (value.empty()) {
                throw std::invalid_argument("Shared output path is empty");
            }
            options.sharedOutput = std::filesystem::u8path(value);
        } else if (flag == "--electron-energy-kev") {
            options.electronEnergyKeV = Real(value, flag, 10, 1000);
            electronSourceSet = true;
        } else if (flag == "--beam-divergence-mrad") {
            options.beamDivergenceMrad = Real(value, flag, 0, 100);
            electronSourceSet = true;
        } else if (flag == "--tungsten-thickness-um") {
            options.tungstenThicknessUm = Real(value, flag, 1, 1000);
        } else if (flag == "--tungsten-to-sample-mm") {
            options.tungstenToSampleMm = Real(value, flag, 1, 2000);
        } else if (flag == "--collimator-distance-mm") {
            constexpr double maximumDistanceMm = diffraction::kFirstSiZ
                - diffraction::kSiliconHalfLength - diffraction::kTargetFrontZ;
            options.collimatorDistanceMm = Real(value, flag, diffraction::kHandoffGapMm, maximumDistanceMm);
        } else if (flag == "--collimator-diameter-mm") {
            options.collimatorDiameterMm = Real(value, flag, 0.001, 50);
        } else if (flag == "--detector-distance-mm") {
            options.detectorDistanceMm = Real(value, flag, 2, 2000);
        } else if (flag == "--au-thickness-nm") {
            options.goldThicknessNm = Real(value, flag, 0.1, 1000000.0);
        } else if (flag == "--au-rock-urad") {
            options.goldRockMicrorad = Real(value, flag, -10000.0, 10000.0);
            rockingSet = true;
        } else if (flag == "--energy-kev") {
            options.monoEnergyKeV = Real(value, flag, 1.0, 200.0);
            energySet = true;
        } else if (flag == "--azimuth-samples") {
            options.azimuthSamples = Integer(value, flag, 0, 1024);
        } else {
            throw std::invalid_argument("Unknown option " + flag);
        }
    }

#ifdef GEANT4_CONSOLE_PHYSICS
    console_physics::Validate(options.physics, false);
#endif
    if (!options.mono && energySet) {
        throw std::invalid_argument("--energy-kev applies to --mode mono");
    }
    if (options.mono && electronSourceSet) {
        throw std::invalid_argument("Electron energy and divergence apply to tungsten or white-laue");
    }
    if (options.whiteLaue && options.tungstenToSampleMm) {
        throw std::invalid_argument("Use the white-Laue aperture, gap or capillary options to set the sample position");
    }
    if (options.whiteLaue && (options.collimatorDistanceMm || options.collimatorDiameterMm)) {
        throw std::invalid_argument("For the white-Laue circular aperture use --laue-aperture-distance-mm and --laue-aperture-diameter-mm");
    }
    if (options.CollimatorZMm() > diffraction::kFirstSiZ - diffraction::kSiliconHalfLength) {
        throw std::invalid_argument("The collimator must sit before the first Si crystal (z <= 47.5 mm)");
    }
    constexpr double minimumAuZ = diffraction::kSecondSiZ + diffraction::kSiliconHalfLength + 1.0;
    if (options.tungstenToSampleMm && options.GoldZMm() < minimumAuZ) {
        throw std::invalid_argument("The Au sample must be downstream of the second Si crystal");
    }
    if (options.mono || options.whiteLaue) {
        options.azimuthSamples = 0;
    }
    if (!options.whiteLaue && (laueGeometrySet || apertureGeometrySet)) {
        throw std::invalid_argument("--laue-* options require --mode white-laue");
    }
    if (capillaryGeometrySet && !options.laueCapillary) {
        throw std::invalid_argument("--capillary-* options require --mode white-laue --laue-capillary");
    }
    if (options.laueCapillary && (apertureGeometrySet || !options.laueAperture)) {
        throw std::invalid_argument("--laue-capillary selects its own geometry; omit the aperture and open-beam options");
    }
    if (options.whiteLaue && rockingSet) {
        throw std::invalid_argument("--au-rock-urad applies to tungsten or mono");
    }
    if (!options.laueAperture && apertureGeometrySet) {
        throw std::invalid_argument("Aperture dimensions require the aperture geometry; remove --laue-no-aperture or --laue-gap-um");
    }
    if (options.whiteLaue &&
        diffraction::WhiteLaueLayout(options).DetectorZMm() > 3000) {
        throw std::invalid_argument("The white-Laue detector must be within 3000 mm of the electron source");
    }
    if (!eventsSet) {
        options.events = (options.visualize || options.mono) ? 10000 : 1000000;
    }
    if (!scanMacro.empty()) {
        if (options.whiteLaue) {
            throw std::invalid_argument("--scan-macro requires --mode tungsten or --mode mono");
        }
        ReadScanMacro(scanMacro, options, eventsSet);
    }
    const bool scanning = !options.scanAnglesDeg.empty();
    const char* whiteDirectory = options.laueCapillary ? "white_laue_capillary"
        : options.laueAperture ? "white_laue_collimated" : "white_laue";
    if (options.output.empty() && !options.visualize) {
        const char* subdirectory = scanning ? "rotation" : options.whiteLaue ? whiteDirectory
            : options.mono ? "mono" : "tungsten";
        options.output = std::filesystem::path("results") / subdirectory;
    }
    return options;
}

}

static int RunMain(int argc, char** argv)
{
    if (argc == 2 && std::string(argv[1]) == "--help") {
        Usage(std::cout);
        return 0;
    }
    try {
        diffraction::RunSimulation(Parse(argc, argv));
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "tungsten_au: " << error.what() << '\n';
        return 1;
    }
}


#ifdef _WIN32
int wmain(int argc, wchar_t** wideArgv)
{
    std::vector<std::string> arguments;
    arguments.reserve(argc);
    for (int i = 0; i < argc; ++i) {
        arguments.push_back(std::filesystem::path(wideArgv[i]).u8string());
    }
    std::vector<char*> argv;
    argv.reserve(argc + 1);
    for (auto& argument : arguments) {
        argv.push_back(argument.data());
    }
    argv.push_back(nullptr);
    return RunMain(argc, argv.data());
}
#else
int main(int argc, char** argv)
{
    return RunMain(argc, argv);
}
#endif
