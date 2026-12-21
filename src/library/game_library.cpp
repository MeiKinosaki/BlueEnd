#include "game_library.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <system_error>

namespace blueend::library {
namespace {
std::string lower_ascii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}
bool contains_path(const std::vector<std::filesystem::path>& values,
                   const std::filesystem::path& path) {
    return std::find(values.begin(), values.end(), path.lexically_normal()) != values.end();
}
std::string decode_xml_entities(std::string value) {
    const std::pair<const char*, const char*> entities[] = {
        {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"},
        {"&quot;", "\""}, {"&apos;", "'"}
    };
    for (const auto& entity : entities) {
        std::size_t pos = 0;
        while ((pos = value.find(entity.first, pos)) != std::string::npos) {
            value.replace(pos, std::char_traits<char>::length(entity.first), entity.second);
            pos += std::char_traits<char>::length(entity.second);
        }
    }
    return value;
}
std::string read_tag(const std::string& xml, const std::string& tag) {
    const std::string open = "<" + tag + ">";
    const std::string close = "</" + tag + ">";
    const auto begin = xml.find(open);
    if (begin == std::string::npos) return {};
    const auto value_begin = begin + open.size();
    const auto end = xml.find(close, value_begin);
    if (end == std::string::npos) return {};
    auto value = decode_xml_entities(xml.substr(value_begin, end - value_begin));
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}
struct Metadata { std::string name; std::string title_id; };
Metadata read_metadata(const std::filesystem::path& title_dir) {
    Metadata result;
    const auto metadata = title_dir / "meta" / "meta.xml";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(metadata, ec) || ec) return result;
    constexpr std::uintmax_t kMaxMetadataBytes = 1024u * 1024u;
    const auto metadata_size = std::filesystem::file_size(metadata, ec);
    if (ec || metadata_size > kMaxMetadataBytes) return result;
    std::ifstream in(metadata, std::ios::binary);
    if (!in) return result;
    std::string xml(static_cast<std::size_t>(metadata_size), char{});
    if (!xml.empty()) {
        in.read(xml.data(), static_cast<std::streamsize>(xml.size()));
        if (!in || static_cast<std::size_t>(in.gcount()) != xml.size()) return result;
    }
    for (const char* tag : {"longname_en", "shortname_en", "longname", "shortname"}) {
        result.name = read_tag(xml, tag);
        if (!result.name.empty()) break;
    }
    result.title_id = read_tag(xml, "title_id");
    return result;
}
bool looks_like_extracted_title(const std::filesystem::path& path, std::error_code& ec) {
    bool code = false, content = false, meta = false;
    for (std::filesystem::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_directory(ec) || ec) continue;
        const auto name = lower_ascii(it->path().filename().string());
        code |= name == "code"; content |= name == "content"; meta |= name == "meta";
    }
    return !ec && code && content && meta;
}
GameFormat detect_format(const std::filesystem::path& path) {
    const auto ext = lower_ascii(path.extension().string());
    if (ext == ".rpx") return GameFormat::Rpx;
    if (ext == ".rpl") return GameFormat::Rpl;
    if (ext == ".wud") return GameFormat::Wud;
    if (ext == ".wux") return GameFormat::Wux;
    return GameFormat::Unknown;
}
std::filesystem::path find_cover(const std::filesystem::path& directory,
                                 const std::string& title_id,
                                 const std::filesystem::path& game_path) {
    if (directory.empty()) return {};
    std::vector<std::string> stems;
    if (!title_id.empty()) stems.push_back(title_id);
    if (game_path.has_stem()) {
        const auto stem = game_path.stem().string();
        if (std::find(stems.begin(), stems.end(), stem) == stems.end()) stems.push_back(stem);
    }
    const char* extensions[] = {".png", ".jpg", ".jpeg", ".bmp"};
    std::error_code ec;
    for (const auto& stem : stems) {
        for (const char* ext : extensions) {
            const auto candidate = directory / (stem + ext);
            if (std::filesystem::is_regular_file(candidate, ec) && !ec) return candidate;
            ec.clear();
        }
    }
    return {};
}
}
void GameLibrary::add_directory(std::filesystem::path directory) {
    if (directory.empty()) return;
    directory = directory.lexically_normal();
    if (!contains_path(directories_, directory)) directories_.push_back(std::move(directory));
}
bool GameLibrary::remove_directory(const std::filesystem::path& directory) {
    const auto normalized = directory.lexically_normal();
    const auto it = std::find(directories_.begin(), directories_.end(), normalized);
    if (it == directories_.end()) return false;
    directories_.erase(it);
    return true;
}
const std::vector<std::filesystem::path>& GameLibrary::directories() const noexcept { return directories_; }
void GameLibrary::set_cover_directory(std::filesystem::path directory) {
    cover_directory_ = directory.empty() ? std::filesystem::path{} : directory.lexically_normal();
}
const std::filesystem::path& GameLibrary::cover_directory() const noexcept { return cover_directory_; }
std::vector<GameEntry> GameLibrary::scan(bool favorites_only) const {
    std::vector<GameEntry> entries;
    for (const auto& root : directories_) {
        std::error_code ec;
        if (!std::filesystem::is_directory(root, ec) || ec) continue;
        std::filesystem::recursive_directory_iterator it(
            root, std::filesystem::directory_options::skip_permission_denied, ec), end;
        while (it != end) {
            if (ec) { ec.clear(); it.increment(ec); continue; }
            const auto path = it->path();
            const bool is_dir = it->is_directory(ec);
            if (ec) { ec.clear(); it.increment(ec); continue; }
            if (is_dir) {
                std::error_code inspect_error;
                if (looks_like_extracted_title(path, inspect_error)) {
                    if (!favorites_only || is_favorite(path)) {
                        auto metadata = read_metadata(path);
                        if (metadata.name.empty()) metadata.name = path.filename().string();
                        auto cover = find_cover(cover_directory_, metadata.title_id, path);
                        entries.push_back({path, std::move(metadata.name), std::move(metadata.title_id),
                                           std::move(cover), GameFormat::Rpx, true});
                    }
                    it.disable_recursion_pending();
                }
            } else {
                const auto format = detect_format(path);
                if (format != GameFormat::Unknown && (!favorites_only || is_favorite(path))) {
                    auto cover = find_cover(cover_directory_, {}, path);
                    entries.push_back({path, path.filename().string(), {}, std::move(cover), format, false});
                }
            }
            it.increment(ec);
        }
    }
    std::sort(entries.begin(), entries.end(), [](const GameEntry& a, const GameEntry& b) {
        return a.display_name < b.display_name;
    });
    return entries;
}
bool GameLibrary::set_favorite(const std::filesystem::path& game, bool favorite) {
    if (game.empty()) return false;
    const auto normalized = game.lexically_normal();
    const auto it = std::find(favorites_.begin(), favorites_.end(), normalized);
    if (favorite && it == favorites_.end()) favorites_.push_back(normalized);
    else if (!favorite && it != favorites_.end()) favorites_.erase(it);
    return true;
}
bool GameLibrary::is_favorite(const std::filesystem::path& game) const { return contains_path(favorites_, game); }
const std::vector<std::filesystem::path>& GameLibrary::favorites() const noexcept { return favorites_; }
bool GameLibrary::save_config(const std::filesystem::path& file) const {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << "BLUEEND_LIBRARY_2\n";
    for (const auto& path : directories_) out << "D " << std::quoted(path.generic_string()) << '\n';
    for (const auto& path : favorites_) out << "F " << std::quoted(path.generic_string()) << '\n';
    if (!cover_directory_.empty()) out << "C " << std::quoted(cover_directory_.generic_string()) << '\n';
    return out.good();
}
bool GameLibrary::load_config(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::string header;
    if (!std::getline(in, header)) return false;
    if (!header.empty() && header.back() == '\r') header.pop_back();
    if (header != "BLUEEND_LIBRARY_1" && header != "BLUEEND_LIBRARY_2") return false;
    std::vector<std::filesystem::path> dirs, favs;
    std::filesystem::path covers;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream row(line);
        char kind{};
        std::string value;
        if (!(row >> kind >> std::quoted(value))) return false;
        std::string extra;
        if (row >> extra) return false;
        if (value.empty()) continue;
        auto path = std::filesystem::path(value).lexically_normal();
        if (kind == 'D' && !contains_path(dirs, path)) dirs.push_back(std::move(path));
        else if (kind == 'F' && !contains_path(favs, path)) favs.push_back(std::move(path));
        else if (kind == 'C') covers = std::move(path);
        else if (kind != 'D' && kind != 'F' && kind != 'C') return false;
    }
    if (in.bad()) return false;
    directories_ = std::move(dirs);
    favorites_ = std::move(favs);
    cover_directory_ = std::move(covers);
    return true;
}
const char* format_name(GameFormat format) noexcept {
    switch (format) {
    case GameFormat::Rpx: return "RPX / extracted title candidate";
    case GameFormat::Rpl: return "RPL module (recognized; loading pending)";
    case GameFormat::Wud: return "WUD";
    case GameFormat::Wux: return "WUX";
    default: return "Unknown";
    }
}
}
