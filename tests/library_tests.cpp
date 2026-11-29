#include "library/game_library.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
int main() {
 namespace fs=std::filesystem; using blueend::library::GameFormat; using blueend::library::GameLibrary;
 const auto root=fs::temp_directory_path()/"blueend_library_test"; std::error_code ec;
 fs::remove_all(root,ec); fs::create_directories(root/"titles"/"ExtractedTitle"/"code");
 fs::create_directories(root/"titles"/"ExtractedTitle"/"content"); fs::create_directories(root/"titles"/"ExtractedTitle"/"meta");
 std::ofstream(root/"game-one.RPX").put('x'); std::ofstream(root/"game-two.wud").put('x'); std::ofstream(root/"notes.txt").put('x');
 GameLibrary lib; lib.add_directory(root); lib.add_directory(root/"."); assert(lib.directories().size()==1);
 const auto entries=lib.scan(); assert(entries.size()==3); bool rpx=false,wud=false,folder=false;
 for(const auto& e:entries){rpx|=e.format==GameFormat::Rpx&&!e.is_directory;wud|=e.format==GameFormat::Wud;folder|=e.is_directory;}
 assert(rpx&&wud&&folder);
 const auto favorite=root/"game-one.RPX"; assert(lib.set_favorite(favorite,true)); assert(lib.is_favorite(favorite));
 const auto config=root/"library.ini"; assert(lib.save_config(config)); GameLibrary restored;
 assert(restored.load_config(config)); assert(restored.directories().size()==1); assert(restored.is_favorite(favorite));
 assert(restored.set_favorite(favorite,false)); assert(!restored.is_favorite(favorite));
 assert(restored.remove_directory(root)); assert(restored.directories().empty()); fs::remove_all(root,ec); return 0;
}
