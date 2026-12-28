#pragma once

#include <filesystem>
#include <vector>

namespace measure
{
using Files = std::vector<std::filesystem::path>;

/// The stages of opening, one after the other on the calling thread, and then the same through the renderer of the program.
void open(int repeats, const Files & photos);
/// What the decoded photo costs on its way to the graphics chip.
void copy(int repeats, const Files & photos);
/// Pictures for a window of 3200 x 2136 times the scale. The pace is the time between two of them in ms, 0 without a pause.
void slider(int count, double scale, double pace, const std::filesystem::path & photo);
/// Ends early when the tablet gets severely warm.
void steady(double minutes, double pace, const std::filesystem::path & photo);
/// Keeps the photos open one after the other, so that the memory can be read from outside.
void hold(double seconds, const Files & photos);
/// Tries images around the limit of 1 GiB.
void images();
}
