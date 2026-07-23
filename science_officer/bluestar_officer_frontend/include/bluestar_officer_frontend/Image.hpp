#ifndef IMAGE_HPP
#define IMAGE_HPP

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <SDL3/SDL.h>
#include "imgui.h"

#include <cstring>
#include <iostream>

// Newer ImGui SDLGPU3 backend expects ImTextureID to be the
// SDL_GPUTexture* itself; no persistent binding struct is needed.
inline ImTextureID loadEmbeddedTexture(
    SDL_GPUDevice* device,
    const unsigned char* data,
    unsigned int length)
{
    int width = 0;
    int height = 0;
    int channels = 0;

    unsigned char* imageData = stbi_load_from_memory(
        data,
        static_cast<int>(length),
        &width,
        &height,
        &channels,
        4);

    if (!imageData) {
        std::cerr << "Failed to load embedded texture." << std::endl;
        return 0;
    }

    SDL_GPUTextureCreateInfo texInfo = {};
    texInfo.type = SDL_GPU_TEXTURETYPE_2D;
    texInfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    texInfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    texInfo.width = static_cast<Uint32>(width);
    texInfo.height = static_cast<Uint32>(height);
    texInfo.layer_count_or_depth = 1;
    texInfo.num_levels = 1;

    SDL_GPUTexture* texture = SDL_CreateGPUTexture(device, &texInfo);

    if (!texture) {
        std::cerr << "Failed to create GPU texture: " << SDL_GetError()
                  << std::endl;
        stbi_image_free(imageData);
        return 0;
    }

    const size_t byteCount = static_cast<size_t>(width) * height * 4;

    SDL_GPUTransferBufferCreateInfo tbInfo = {};
    tbInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbInfo.size = static_cast<Uint32>(byteCount);

    SDL_GPUTransferBuffer* transferBuf =
        SDL_CreateGPUTransferBuffer(device, &tbInfo);

    if (!transferBuf) {
        std::cerr << "Failed to create transfer buffer: " << SDL_GetError()
                  << std::endl;
        SDL_ReleaseGPUTexture(device, texture);
        stbi_image_free(imageData);
        return 0;
    }

    void* mapped = SDL_MapGPUTransferBuffer(device, transferBuf, false);
    std::memcpy(mapped, imageData, byteCount);
    SDL_UnmapGPUTransferBuffer(device, transferBuf);
    stbi_image_free(imageData);

    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(cmd);

    SDL_GPUTextureTransferInfo src = {};
    src.transfer_buffer = transferBuf;

    SDL_GPUTextureRegion dst = {};
    dst.texture = texture;
    dst.w = static_cast<Uint32>(width);
    dst.h = static_cast<Uint32>(height);
    dst.d = 1;

    SDL_UploadToGPUTexture(copyPass, &src, &dst, false);
    SDL_EndGPUCopyPass(copyPass);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(device, transferBuf);

    // Texture intentionally lives for the app's lifetime.
    return (ImTextureID)(intptr_t)texture;
}

#endif