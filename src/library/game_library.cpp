#include "game_library.hpp"
#include <algorithm>
#include <cctype>
#include <system_error>

namespace blueend::library {
namespace {
std::string lower_ascii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}
GameFormat detect_format(const std::filesystem::path& path, bool is_directory) {
    if (is_directory) return GameFormat::Rpx; // Extracted title folder candidate; not validated as executable.
    const auto ext = lower_ascii(path.extension().string());
    if (ext == ".rpx") return GameFormat::Rpx;
    if (ext == ".wud") return GameFormat::Wud;
    if (ext == ".wux") return GameFormat::Wux;
    return GameFormat::Unknown;
}
}
void GameLibrary::add_directory(std::filesystem::path directory) {
    if (directory.empty()) return;
    directory = directory.lexically_normal();
    const auto duplicate = std::find(directories_.begin(), directories_.end(), directory);
    if (duplicate == directories_.end()) directories_.push_back(std::move(directory));
}
bool GameLibrary::remove_directory(const std::filesystem::path& directory) {
    const auto normalized = directory.lexically_normal();
    const auto it = std::find(directories_.begin(), directories_.end(), normalized);
    if (it == directories_.end()) return false;
    directories_.erase(it);
    return true;
}
const std::vector<std::filesystem::path>& GameLibrary::directories() const noexcept {
    return directories_;
}
std::vector<GameEntry> GameLibrary::scan() const {
    std::vector<GameEntry> entries;
    for (const auto& root : directories_) {
        std::error_code ec;
        if (!std::filesystem::is_directory(root, ec) || ec) continue;
        std::filesystem::recursive_directory_iterator it(
            root, std::filesystem::directory_options::skip_permission_denied, ec), end;
        while (!ec && it != end) {
            const auto path = it->path();
            const bool is_dir = it->is_directory(ec);
            if (ec) { ec.clear(); it.increment(ec); continue; }
            const auto format = detect_format(path, is_dir);
            if (format != GameFormat::Unknown) {
                entries.push_back({path, path.filename().string(), format, is_dir});
                if (is_dir) it.disable_recursion_pending();
            }
            it.increment(ec);
        }
    }
    std::sort(entries.begin(), entries.end(), [](const GameEntry& a, const GameEntry& b) {
        return a.display_name < b.display_name;
    });
    return entries;
}
const char* format_name(GameFormat format) noexcept {
    switch (format) {
    case GameFormat::Rpx: return "RPX / extracted title candidate";
    case GameFormat::Wud: return "WUD";
    case GameFormat::Wux: return "WUX";
    default: return "Unknown";
    }
}
}
