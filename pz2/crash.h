#pragma once
#include <filesystem>
#include <functional>
#include <string>
namespace pz2::crash { void start(const std::filesystem::path& folder, std::function<std::string()> state); void test(); }
