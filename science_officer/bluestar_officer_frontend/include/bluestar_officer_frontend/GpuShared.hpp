#pragma once

#include <SDL3/SDL.h>

struct GpuShared {
    SDL_GPUDevice* device = nullptr;
    SDL_GPUGraphicsPipeline* nv12Pipeline = nullptr;
    SDL_GPUSampler* sampler = nullptr;
};

// Initialized once in main() before cameras start, destroyed after they stop.
bool initGpuShared(SDL_GPUDevice* device);
void shutdownGpuShared();
GpuShared& gpuShared();