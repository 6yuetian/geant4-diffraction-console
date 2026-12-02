#pragma once

#include "G4UIExecutive.hh"
#include "G4UImanager.hh"
#include "G4VisExecutive.hh"

#include <iostream>
#include <stdexcept>
#include <string>

template <typename RunPreview>
void OpenPreview(RunPreview runPreview)
{
    int argc = 1;
    char program[] = "Au electron diffraction";
    char* argv[] = {program, nullptr};
#ifdef _WIN32
    G4UIExecutive session(argc, argv, "win32");
#else
    G4UIExecutive session(argc, argv, "Qt");
#endif
    G4VisExecutive vis("quiet");
    vis.Initialize();

    auto* ui = G4UImanager::GetUIpointer();
    const auto command = [ui](const char* line) {
        if (ui->ApplyCommand(line) != 0) {
            throw std::runtime_error(std::string("Geant4 visualization command failed: ") + line);
        }
    };
#ifdef _WIN32
    command("/vis/open TOOLSSG_WINDOWS_GLES 1000x650");
#else
    command("/vis/open OGL 1180x720");
#endif
    if (!vis.GetCurrentViewer()) {
        throw std::runtime_error("Could not open the Geant4 OpenGL viewer");
    }
    command("/vis/viewer/set/autoRefresh false");
    command("/vis/drawVolume");
    command("/vis/scene/add/trajectories");
    command("/vis/scene/endOfEventAction accumulate 24");
    command("/vis/viewer/set/upVector 0 1 0");
    command("/vis/viewer/set/viewpointVector 1 0.4 0.7");
    command("/vis/viewer/set/background 0.05 0.07 0.11");
    command("/vis/viewer/set/autoRefresh true");
    runPreview();
    command("/vis/viewer/flush");
    std::cout << "Preview ready." << std::endl;
    session.SessionStart();
}
