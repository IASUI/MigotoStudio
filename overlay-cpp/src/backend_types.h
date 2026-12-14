#pragma once
#include <cstdint>

struct BackendCaps {
    const char* apiTag = "DX11";
    bool isUnreal = false;
    bool supportsWireframe = false;
    bool supportsStereo3d = false;
};
