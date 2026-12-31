#include "scene_library.h"

#include <windows.h>

#include <algorithm>
#include <map>
#include <memory>

#include "log.h"
#include "renderer.h"
#include "settings.h"
#include "styles/scene/scene_player.h"
#include "styles/scene/scene.h"
#include "text.h"

namespace fv::win {
namespace {

std::map<std::string, std::string>& art() { // "scene:<id>:<picture>" -> SVG text
    static std::map<std::string, std::string> pictures;
    return pictures;
}

bool art_source(const char* name, const void*& data, size_t& size) {
    const auto found = art().find(name);
    if (found == art().end()) return false;
    data = found->second.data();
    size = found->second.size();
    return true;
}

// Reads a whole file of at most `limit` bytes. False if it is missing, bigger, or unreadable.
bool read_file(const std::wstring& path, size_t limit, std::string& text, bool& too_big) {
    too_big = false;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(file, &size) != 0;
    BY_HANDLE_FILE_INFORMATION about{};
    ok = ok && GetFileInformationByHandle(file, &about) && !(about.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
    if (ok && static_cast<unsigned long long>(size.QuadPart) > limit) {
        too_big = true;
        ok = false;
    }
    if (ok) {
        text.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        ok = text.empty() || (ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr) && read == text.size());
    }
    CloseHandle(file);
    if (ok && text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    return ok;
}

bool resource_text(const char* name, std::string& text) {
    HRSRC found = FindResourceA(nullptr, name, MAKEINTRESOURCEA(10)); // RT_RCDATA
    HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
    const void* data = loaded ? LockResource(loaded) : nullptr;
    if (!data) return false;
    text.assign(static_cast<const char*>(data), SizeofResource(nullptr, found));
    return true;
}

// The scenes embedded in the .scr: scene.json's resource, then each picture's file name and resource.
struct Bundled {
    const char* scene;
    std::initializer_list<std::pair<const char*, const char*>> pictures;
};
const Bundled bundled[] = { // in the order of the module list
    {"SCENE_VACUUMS",
     {{"star.svg", "SCENE_VACUUMS_STAR"},
      {"body-wings.svg", "SCENE_VACUUMS_BODY_WINGS"},
      {"body-jets.svg", "SCENE_VACUUMS_BODY_JETS"},
      {"wing-metal.svg", "SCENE_VACUUMS_WING_METAL"},
      {"jet-flame.svg", "SCENE_VACUUMS_JET_FLAME"},
      {"exhaust-puff.svg", "SCENE_VACUUMS_EXHAUST_PUFF"},
      {"headlight-glow.svg", "SCENE_VACUUMS_HEADLIGHT_GLOW"},
      {"speed-streak.svg", "SCENE_VACUUMS_SPEED_STREAK"},
      {"cord.svg", "SCENE_VACUUMS_CORD"},
      {"cord-plug.svg", "SCENE_VACUUMS_CORD_PLUG"}}},
    {"SCENE_STARFIELD", {{"star.svg", "SCENE_STARFIELD_STAR"}}},
    {"SCENE_STARFIELD_WARP", {{"star.svg", "SCENE_STARFIELD_WARP_STAR"}, {"streak.svg", "SCENE_STARFIELD_WARP_STREAK"}}},
    {"SCENE_STAR_FIELD_II", {{"star.svg", "SCENE_STAR_FIELD_II_STAR"}}},
    {"SCENE_QUIET_SNOW", {{"flake.svg", "SCENE_QUIET_SNOW_FLAKE"}}},
    {"SCENE_AQUARIUM",
     {{"water-patch.svg", "SCENE_AQUARIUM_WATER_PATCH"},
      {"light-net.svg", "SCENE_AQUARIUM_LIGHT_NET"},
      {"light-ray.svg", "SCENE_AQUARIUM_LIGHT_RAY"},
      {"sand-mound.svg", "SCENE_AQUARIUM_SAND_MOUND"},
      {"pebbles-a.svg", "SCENE_AQUARIUM_PEBBLES_A"},
      {"pebbles-b.svg", "SCENE_AQUARIUM_PEBBLES_B"},
      {"pebbles-c.svg", "SCENE_AQUARIUM_PEBBLES_C"},
      {"crab.svg", "SCENE_AQUARIUM_CRAB"},
      {"crab-claw-left.svg", "SCENE_AQUARIUM_CRAB_CLAW_LEFT"},
      {"crab-claw-right.svg", "SCENE_AQUARIUM_CRAB_CLAW_RIGHT"},
      {"starfish.svg", "SCENE_AQUARIUM_STARFISH"},
      {"sand-dollar.svg", "SCENE_AQUARIUM_SAND_DOLLAR"},
      {"back-long.svg", "SCENE_AQUARIUM_BACK_LONG"},
      {"back-plume.svg", "SCENE_AQUARIUM_BACK_PLUME"},
      {"back-quills.svg", "SCENE_AQUARIUM_BACK_QUILLS"},
      {"back-sail.svg", "SCENE_AQUARIUM_BACK_SAIL"},
      {"back-spiny.svg", "SCENE_AQUARIUM_BACK_SPINY"},
      {"belly-fin.svg", "SCENE_AQUARIUM_BELLY_FIN"},
      {"side-fin.svg", "SCENE_AQUARIUM_SIDE_FIN"},
      {"side-quills.svg", "SCENE_AQUARIUM_SIDE_QUILLS"},
      {"tail-fan.svg", "SCENE_AQUARIUM_TAIL_FAN"},
      {"tail-fork.svg", "SCENE_AQUARIUM_TAIL_FORK"},
      {"tail-lyre.svg", "SCENE_AQUARIUM_TAIL_LYRE"},
      {"tail-moon.svg", "SCENE_AQUARIUM_TAIL_MOON"},
      {"tail-round.svg", "SCENE_AQUARIUM_TAIL_ROUND"},
      {"clownfish.svg", "SCENE_AQUARIUM_CLOWNFISH"},
      {"blue-tang.svg", "SCENE_AQUARIUM_BLUE_TANG"},
      {"yellow-tang.svg", "SCENE_AQUARIUM_YELLOW_TANG"},
      {"moorish-idol.svg", "SCENE_AQUARIUM_MOORISH_IDOL"},
      {"emperor-angelfish.svg", "SCENE_AQUARIUM_EMPEROR_ANGELFISH"},
      {"queen-angelfish.svg", "SCENE_AQUARIUM_QUEEN_ANGELFISH"},
      {"flame-angelfish.svg", "SCENE_AQUARIUM_FLAME_ANGELFISH"},
      {"royal-gramma.svg", "SCENE_AQUARIUM_ROYAL_GRAMMA"},
      {"copperband.svg", "SCENE_AQUARIUM_COPPERBAND"},
      {"raccoon-butterfly.svg", "SCENE_AQUARIUM_RACCOON_BUTTERFLY"},
      {"parrotfish.svg", "SCENE_AQUARIUM_PARROTFISH"},
      {"mandarin.svg", "SCENE_AQUARIUM_MANDARIN"},
      {"cardinalfish.svg", "SCENE_AQUARIUM_CARDINALFISH"},
      {"sergeant-major.svg", "SCENE_AQUARIUM_SERGEANT_MAJOR"},
      {"clown-triggerfish.svg", "SCENE_AQUARIUM_CLOWN_TRIGGERFISH"},
      {"boxfish.svg", "SCENE_AQUARIUM_BOXFISH"},
      {"chromis.svg", "SCENE_AQUARIUM_CHROMIS"},
      {"anthias.svg", "SCENE_AQUARIUM_ANTHIAS"},
      {"powder-blue-tang.svg", "SCENE_AQUARIUM_POWDER_BLUE_TANG"},
      {"lionfish.svg", "SCENE_AQUARIUM_LIONFISH"},
      {"bicolour-angelfish.svg", "SCENE_AQUARIUM_BICOLOUR_ANGELFISH"},
      {"foxface.svg", "SCENE_AQUARIUM_FOXFACE"},
      {"coral-grouper.svg", "SCENE_AQUARIUM_CORAL_GROUPER"},
      {"six-line-wrasse.svg", "SCENE_AQUARIUM_SIX_LINE_WRASSE"},
      {"spotted-puffer.svg", "SCENE_AQUARIUM_SPOTTED_PUFFER"},
      {"diver-thigh.svg", "SCENE_AQUARIUM_DIVER_THIGH"},
      {"diver-shin.svg", "SCENE_AQUARIUM_DIVER_SHIN"},
      {"diver.svg", "SCENE_AQUARIUM_DIVER"},
      {"diver-head.svg", "SCENE_AQUARIUM_DIVER_HEAD"},
      {"diver-arm.svg", "SCENE_AQUARIUM_DIVER_ARM"},
      {"bubble.svg", "SCENE_AQUARIUM_BUBBLE"}}},
};

void load_bundled_scenes() {
    for (const Bundled& b : bundled) {
        std::vector<std::string> errors;
        std::string text;
        scene::Scene s;
        if (!resource_text(b.scene, text) || !scene::parse(text, s, errors, true)) {
            log_line(L"the bundled scene %hs is not sound", b.scene);
            continue;
        }
        std::map<std::string, std::string> pictures;
        for (scene::Picture& picture : s.pictures)
            for (const auto& [file, resource] : b.pictures)
                if (picture.file == file && resource_text(resource, text) && scene::set_picture(picture, text, errors))
                    pictures["scene:" + s.id + ":" + picture.id] = text;
        if (pictures.size() != s.pictures.size() || !scene::add(std::move(s))) {
            log_line(L"the bundled scene %hs could not be added", b.scene);
            continue;
        }
        for (auto& [name, svg] : pictures) art()[name] = std::move(svg);
    }
}

} // namespace

std::wstring scenes_folder() {
    const std::wstring folder = settings_folder();
    return folder.empty() ? folder : folder + L"\\modules";
}

const fv_style_api* load_scene_folder(const std::wstring& folder, std::vector<std::string>& errors,
                                      const std::string& expected_id) {
    set_art_source(art_source);
    std::string text;
    bool too_big = false;
    if (!read_file(folder + L"\\scene.json", scene::max_scene_bytes, text, too_big)) {
        errors.push_back(too_big ? "scene.json: at most 64 KB" : "scene.json: missing or unreadable");
        return nullptr;
    }
    scene::Scene s;
    if (!scene::parse(text, s, errors)) return nullptr;
    if (!expected_id.empty() && s.id != expected_id) {
        errors.push_back("id: the folder is " + expected_id + ", so the id must be too");
        return nullptr;
    }
    std::map<std::string, std::string> pictures;
    size_t total = 0;
    for (scene::Picture& picture : s.pictures) {
        std::string svg;
        if (!read_file(folder + L"\\" + wide(picture.file), scene::max_picture_bytes, svg, too_big)) {
            errors.push_back("pictures/" + picture.file + (too_big ? ": at most 256 KB" : ": missing or unreadable"));
            continue;
        }
        total += svg.size();
        if (scene::set_picture(picture, svg, errors)) pictures["scene:" + s.id + ":" + picture.id] = std::move(svg);
    }
    if (total > scene::max_total_picture_bytes) errors.push_back("pictures: at most 512 KB in all");
    if (!errors.empty()) return nullptr;
    const std::string id = s.id;
    const fv_style_api* api = scene::add(std::move(s));
    if (!api) {
        errors.push_back("id: '" + id + "' is taken, or 32 scenes are loaded already");
        return nullptr;
    }
    for (auto& [name, svg] : pictures) art()[name] = std::move(svg);
    return api;
}

void load_installed_scenes() {
    set_art_source(art_source);
    load_bundled_scenes();
    const std::wstring root = scenes_folder();
    if (root.empty()) return;
    const std::wstring list = settings_folder() + L"\\approved.json";
    bool listed = true;
    if (GetFileAttributesW(list.c_str()) == INVALID_FILE_ATTRIBUTES) {
        const DWORD error = GetLastError();
        listed = error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND;
    }
    std::vector<std::string> approved;
    if (listed) {
        std::string text;
        bool too_big = false;
        if (!read_file(list, 1 << 20, text, too_big) || !scene::parse_approved(text, approved))
            log_line(L"approved.json is not sound: no added scene is played");
    }
    WIN32_FIND_DATAW found{};
    HANDLE find = FindFirstFileW((root + L"\\*").c_str(), &found);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        const std::wstring name = found.cFileName;
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            name == L"." || name == L"..")
            continue;
        if (listed && std::find(approved.begin(), approved.end(), utf8(name)) == approved.end()) {
            log_line(L"scene %ls: not approved yet", name.c_str());
            continue;
        }
        std::vector<std::string> errors;
        load_scene_folder(root + L"\\" + name, errors, utf8(name));
        for (const std::string& e : errors) log_line(L"scene %ls: %hs", name.c_str(), e.c_str());
    } while (FindNextFileW(find, &found));
    FindClose(find);
}

} // namespace fv::win
