#include "library/game_library.hpp"
#include "loader/rpx_inspector.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>

int main() {
    namespace fs = std::filesystem;
    using blueend::library::GameFormat;
    using blueend::library::GameLibrary;
    const auto root = fs::temp_directory_path() / "blueend_library_test";
    const auto covers = root / "covers";
    std::error_code ec; fs::remove_all(root, ec);
    fs::create_directories(root / "titles" / "ExtractedTitle" / "code");
    fs::create_directories(root / "titles" / "ExtractedTitle" / "content");
    fs::create_directories(root / "titles" / "ExtractedTitle" / "meta");
    std::ofstream(root / "titles" / "ExtractedTitle" / "meta" / "meta.xml")
        << "<menu><title_id>0005000012345678</title_id><longname_en>Test &amp; Demo Game</longname_en></menu>";
    std::ofstream(root / "game-one.RPX").put('x');
    std::ofstream(root / "game-two.wud").put('x');
    std::ofstream(root / "game-three.WUX").put('x');
    std::ofstream(root / "notes.txt").put('x');
    fs::create_directories(covers);
    std::ofstream(covers / "0005000012345678.png").put('x');
    std::ofstream(covers / "game-one.jpg").put('x');

    GameLibrary library;
    library.add_directory(root); library.add_directory(root / ".");
    library.set_cover_directory(covers);
    assert(library.directories().size() == 1);
    const auto entries = library.scan();
    assert(entries.size() == 4);
    bool found_rpx = false, found_wud = false, found_wux = false, found_folder = false;
    for (const auto& entry : entries) {
        found_rpx |= entry.format == GameFormat::Rpx && !entry.is_directory;
        found_wud |= entry.format == GameFormat::Wud;
        found_wux |= entry.format == GameFormat::Wux;
        if (entry.is_directory) {
            found_folder = true;
            assert(entry.display_name == "Test & Demo Game");
            assert(entry.title_id == "0005000012345678");
            assert(entry.cover_path == covers / "0005000012345678.png");
        }
        if (entry.path.filename() == "game-one.RPX")
            assert(entry.cover_path == covers / "game-one.jpg");
    }
    assert(found_rpx && found_wud && found_wux && found_folder);
    const auto favorite = root / "game-one.RPX";
    assert(library.set_favorite(favorite, true)); assert(library.is_favorite(favorite));
    assert(library.set_favorite(favorite, true)); assert(library.favorites().size() == 1);
    const auto favorite_entries = library.scan(true);
    assert(favorite_entries.size() == 1 && favorite_entries.front().path == favorite);
    const auto config = root / "library.ini";
    assert(library.save_config(config));
    GameLibrary restored; assert(restored.load_config(config));
    assert(restored.directories().size() == 1);
    assert(restored.is_favorite(favorite));
    assert(restored.cover_directory() == covers);
    assert(restored.set_favorite(favorite, false)); assert(!restored.is_favorite(favorite));
    assert(restored.remove_directory(root)); assert(restored.directories().empty());
    const auto old_config = root / "old-library.ini";
    { std::ofstream out(old_config); out << "BLUEEND_LIBRARY_1\nD \"" << root.string() << "\"\n"; }
    GameLibrary migrated; assert(migrated.load_config(old_config));
    assert(migrated.directories().size() == 1 && migrated.cover_directory().empty());

    // A short non-ELF file must be rejected without being mistaken for a loadable game.
    const auto invalid_rpx = root / "invalid.rpx";
    { std::ofstream out(invalid_rpx, std::ios::binary); out << "not an RPX"; }
    const auto invalid_result = blueend::loader::inspect_rpx(invalid_rpx);
    assert(!invalid_result.valid && !invalid_result.error.empty());
    fs::remove_all(root, ec);
    return 0;
}
