#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>
#include "gpu/vulkan.h"

struct SDL_Window;

/// Everything that differs between Windows, Linux and Android.
namespace desktop::system
{
/// waitForCompositor() paces the frames, so the swapchain does not have to wait.
#ifdef _WIN32
inline constexpr bool PACES_FRAMES = true;
#else
inline constexpr bool PACES_FRAMES = false;
#endif

std::vector<const char *> surfaceExtensions(SDL_Window * window);
VkResult createSurface(VkInstance instance, SDL_Window * window, VkSurfaceKHR & surface);
void waitForCompositor();

/// The native title bar and the frame get the colours of the window.
void useDarkFrame(SDL_Window * window);
/// The font of the system for text in weight 400 or 600. Empty where the shipped font is used. It is read from its place
/// and must not be copied, because its licence does not allow that.
std::filesystem::path systemFont(int weight);
/// Called when Windows logs off or shuts down, which kills the program without a normal end.
void onEndOfSession(SDL_Window * window, void (*function)());
/// Text output goes to the console the program was started from.
void useParentConsole();
double millisecondsSinceStart();
/// Too slow for a picture of the whole screen in each frame.
bool hasSlowGraphics();
/// Memory that belongs to this program alone, in bytes.
size_t privateMemory();
/// Main memory that the computer has left, in bytes.
size_t freeMemory();
/// Enough of it for work that nobody asked for yet.
bool hasSpareMemory();
/// What this program can still take before the system ends it, in bytes. Nothing where the system does not do that.
std::optional<uint64_t> spareMemory();
/// Work that nobody asked for needs it. False on battery and while the system saves energy.
bool hasSparePower();
}
