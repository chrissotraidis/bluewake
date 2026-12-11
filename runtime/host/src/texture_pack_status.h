// Texture pack load status and wording shared across the desktop and mobile
// Mods menus (#336). Pure C++ with no SDL or ImGui dependency so host unit
// tests can exercise every state directly.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace bw_texture_pack {

// Load state shown in the desktop Mods tab:
// - Off:     grey, no pack selected.
// - Empty:   red, folder has no .png/.dds files or the renderer loaded 0.
// - Pending: amber, folder has files on disk, waiting for the next launch.
// - Ready:   green, the renderer registered replacements from this folder.
enum class PackState { Off, Empty, Pending, Ready };

struct PackStatus {
    PackState state = PackState::Off;
    std::string summary;
    std::string detail;
};

inline PackState state_of(size_t textures, bool on) {
    if (!on)
        return PackState::Off;
    return textures > 0 ? PackState::Pending : PackState::Empty;
}

inline std::string count_noun(size_t n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

inline std::string count_noun_long(long n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

// Desktop status lines from the chosen folder, its on-disk .png/.dds count,
// the folder loaded at startup (DOL_AURORA_TEXTURE_PACK), and the renderer's
// registered replacement count (dol_aurora_texture_pack_replacements(), -1
// when no pack was loaded at startup).
inline PackStatus describe_status(const std::string& chosen, size_t on_disk, std::string_view started, long loaded) {
    PackStatus out;
    if (chosen.empty()) {
        out.state = PackState::Off;
        out.summary = "Off. A Dolphin-format pack for GZLE01 (a folder of .png or .dds files) replaces the game's textures.";
        if (!started.empty() && loaded > 0)
            out.detail = count_noun_long(loaded, "texture", "textures") +
                         " loaded when BlueWake started; off when BlueWake starts again.";
        return out;
    }

    const bool active_at_launch = !started.empty() && chosen == started && loaded >= 0;
    if (active_at_launch) {
        if (loaded > 0) {
            out.state = PackState::Ready;
            out.summary = count_noun_long(loaded, "texture", "textures") + " loaded when BlueWake started.";
            out.detail = on_disk > 0 ? count_noun(on_disk, "texture", "textures") + " in " + chosen
                                     : "Folder: " + chosen;
            return out;
        }
        out.state = PackState::Empty;
        if (on_disk == 0) {
            out.summary = "0 textures loaded when BlueWake started: no .png or .dds textures found in the chosen folder.";
        } else {
            out.summary = "0 textures loaded when BlueWake started: " + count_noun(on_disk, "file", "files") +
                          " in the folder, none matched a GZLE01 texture (tex1_...) or supported format.";
        }
        out.detail = chosen;
        return out;
    }

    if (on_disk == 0) {
        out.state = PackState::Empty;
        out.summary = "No .png or .dds textures found in the chosen folder.";
        out.detail = chosen;
        return out;
    }

    out.state = PackState::Pending;
    out.summary = count_noun(on_disk, "texture", "textures") + " in " + chosen;
    if (!started.empty() && loaded > 0)
        out.detail = count_noun_long(loaded, "texture", "textures") +
                     " loaded when BlueWake started; new folder loads when BlueWake starts again.";
    else
        out.detail = "Loaded when BlueWake starts again.";
    return out;
}

// Compact status detail for the iOS and Android Mods menu subtitle (paired
// with "On", "Off", "On at next launch", or "Off at next launch").
inline std::string describe_mobile_detail(size_t installed, bool launched_on, long loaded) {
    if (launched_on && loaded > 0) {
        if (installed > 0)
            return std::to_string(loaded) + " loaded (" + std::to_string(installed) + " installed)";
        return std::to_string(loaded) + " loaded";
    }
    if (launched_on && loaded == 0) {
        if (installed > 0)
            return "None loaded (" + count_noun(installed, "file", "files") + ", none matching)";
        return "None loaded (no pack installed)";
    }
    return installed > 0 ? count_noun(installed, "texture", "textures") + " installed" : "No pack installed yet";
}

} // namespace bw_texture_pack
