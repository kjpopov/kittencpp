#pragma once
#include <filesystem>

namespace kitten {
// Installation and discovery must agree on the destination even before it exists.
std::filesystem::path mini_directory();
std::filesystem::path resolve_model(const std::filesystem::path& requested);
void check_asset_output(const std::filesystem::path& requested, const std::filesystem::path& output);
} // namespace kitten
