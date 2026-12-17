#pragma once

#include <filesystem>

namespace superman64::pak {

// Load the Controller Pak image for port 1 from mpk_path, or create a freshly formatted one.
// Call before the game starts. Without it, every port reports no pak.
void init(const std::filesystem::path& mpk_path);

bool present(int channel);

} // namespace superman64::pak
