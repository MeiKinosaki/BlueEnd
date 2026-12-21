#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace blueend::library {
enum class GameFormat { Rpx, Rpl, Wud, Wux, Unknown };
struct GameEntry {
    std::filesystem::path path;
    std::string display_name;
    std::string title_id;
    std::filesystem::path cover_path;
    GameFormat format{GameFormat::Unknown};
    bool is_directory{false};
};
class GameLibrary {
public:
    void add_directory(std::filesystem::path directory);
    bool remove_directory(const std::filesystem::path& directory);
    const std::vector<std::filesystem::path>& directories() const noexcept;
    void set_cover_directory(std::filesystem::path directory);
    const std::filesystem::path& cover_directory() const noexcept;
    std::vector<GameEntry> scan(bool favorites_only = false) const;
    bool set_favorite(const std::filesystem::path& game, bool favorite);
    bool is_favorite(const std::filesystem::path& game) const;
    const std::vector<std::filesystem::path>& favorites() const noexcept;
    bool save_config(const std::filesystem::path& file) const;
    bool load_config(const std::filesystem::path& file);
private:
    std::vector<std::filesystem::path> directories_;
    std::vector<std::filesystem::path> favorites_;
    std::filesystem::path cover_directory_;
};
const char* format_name(GameFormat format) noexcept;
}
