#pragma once

#include <cstddef>
#include <filesystem>
#include <vector>
#include "gpu/vulkan.h"

struct SDL_Window;

/// Everything that differs between Windows and Linux.
namespace desktop::system
{
#ifdef _WIN32
using MemoryHandle = HANDLE;
inline const MemoryHandle NO_MEMORY = nullptr;
inline constexpr const char * MEMORY_EXTENSION = VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME;
inline constexpr VkExternalMemoryHandleTypeFlagBits MEMORY_HANDLE_TYPE =
    VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
/// waitForCompositor() paces the frames, so the swapchain does not have to wait.
inline constexpr bool PACES_FRAMES = true;
#else
using MemoryHandle = int;
inline constexpr MemoryHandle NO_MEMORY = -1;
inline constexpr const char * MEMORY_EXTENSION = VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME;
inline constexpr VkExternalMemoryHandleTypeFlagBits MEMORY_HANDLE_TYPE = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
inline constexpr bool PACES_FRAMES = false;
#endif

VkResult exportMemory(VkDevice device, VkDeviceMemory memory, MemoryHandle & handle);
/// Takes NO_MEMORY too.
void closeMemory(MemoryHandle handle);

std::vector<const char *> surfaceExtensions(SDL_Window * window);
VkResult createSurface(VkInstance instance, SDL_Window * window, VkSurfaceKHR & surface);
void waitForCompositor();

/// The native title bar and the frame get the colours of the window.
void useDarkFrame(SDL_Window * window);
/// Text output goes to the console the program was started from.
void useParentConsole();
double millisecondsSinceStart();
/// Memory that belongs to this program alone, in bytes.
size_t privateMemory();
}
