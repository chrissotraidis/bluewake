// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_identity.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
bool write_file(const std::filesystem::path& path, const char* contents) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << contents;
    return stream.good();
}

bool hashes_equal(const std::array<uint8_t, 32>& left,
                  const std::array<uint8_t, 32>& right) {
    for (size_t i = 0; i < left.size(); ++i)
        if (left[i] != right[i])
            return false;
    return true;
}
} // namespace

int main() {
    const auto suffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const std::filesystem::path root = std::filesystem::temp_directory_path() /
        ("bluewake-coop-identity-" + suffix);
    if (!std::filesystem::create_directory(root))
        return 1;

    const auto host = root / "BlueWake.exe";
    const auto module = root / "gGZLE01_recomp.dll";
    const auto dol = root / "main.dol";
    const auto rels = root / "rels";
    const auto rel = rels / "actors" / "link.rel";
    const auto disc = root / "GZLE01.iso";
    std::array<uint8_t, 32> first{}, same{}, different{};
    uint32_t actor_features = 0xFFFFFFFFu, heap_features = 0xFFFFFFFFu;
    bool ok = std::filesystem::create_directories(rel.parent_path()) &&
              bluewake_coop_parse_actor_mode(nullptr, &actor_features) &&
              actor_features == 0u &&
              bluewake_coop_parse_actor_mode("0", &actor_features) &&
              actor_features == 0u &&
              bluewake_coop_parse_actor_mode("1", &actor_features) &&
              actor_features == BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS &&
              !bluewake_coop_parse_actor_mode("true", &actor_features) &&
              !bluewake_coop_parse_actor_mode("2", &actor_features) &&
              !bluewake_coop_parse_actor_mode("1", nullptr) &&
              bluewake_coop_parse_actor_heap_mode(nullptr, &heap_features) &&
              heap_features == 0u &&
              bluewake_coop_parse_actor_heap_mode("game", &heap_features) &&
              heap_features == 0u &&
              bluewake_coop_parse_actor_heap_mode("system", &heap_features) &&
              heap_features == BLUEWAKE_COOP_IDENTITY_ACTOR_SYSTEM_HEAP &&
              bluewake_coop_parse_actor_heap_mode("expanded", &heap_features) &&
              heap_features == BLUEWAKE_COOP_IDENTITY_ACTOR_EXPANDED_HEAP &&
              bluewake_coop_parse_actor_heap_mode("extended", &heap_features) &&
              heap_features == BLUEWAKE_COOP_IDENTITY_ACTOR_EXTENDED_HEAP &&
              !bluewake_coop_parse_actor_heap_mode("archive", &heap_features) &&
              !bluewake_coop_parse_actor_heap_mode("system", nullptr) &&
              write_file(host, "BlueWake host build A") &&
              write_file(module, "translated game module A") &&
              write_file(dol, "prepared main DOL A") &&
              write_file(rel, "prepared Link REL A") &&
              write_file(disc, "disc bytes");

    const auto calculate = [&](const char* mods, const char* options,
                               uint32_t features,
                               std::array<uint8_t, 32>& digest) {
        return bluewake_coop_hash_build(host.string().c_str(),
            module.string().c_str(), dol.string().c_str(), rels.string().c_str(),
            disc.string().c_str(), mods, options, features, digest.data());
    };
    if (ok)
        ok = calculate("betterww", "swift_sail,instant_text",
                       BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS, first) &&
             calculate("betterww", "swift_sail,instant_text",
                       BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS, same) &&
             hashes_equal(first, same);

    if (ok) {
        ok = write_file(host, "BlueWake host build B") &&
             calculate("betterww", "swift_sail,instant_text",
                 BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS, different) &&
             !hashes_equal(first, different);
    }

    if (ok) {
        ok = write_file(host, "BlueWake host build A") &&
             write_file(module, "translated game module B") &&
             calculate("betterww", "swift_sail,instant_text",
                 BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS, different) &&
             !hashes_equal(first, different);
    }

    if (ok) {
        ok = write_file(module, "translated game module A") &&
             write_file(dol, "prepared main DOL B") &&
             calculate("betterww", "swift_sail,instant_text",
                 BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS, different) &&
             !hashes_equal(first, different);
    }
    if (ok) {
        ok = write_file(dol, "prepared main DOL A") &&
             write_file(rel, "prepared Link REL B") &&
             calculate("betterww", "swift_sail,instant_text",
                 BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS, different) &&
             !hashes_equal(first, different);
    }

    if (ok) {
        ok = write_file(rel, "prepared Link REL A") &&
             write_file(disc, "different disc bytes") &&
             calculate("betterww", "swift_sail,instant_text",
                 BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS, different) &&
             !hashes_equal(first, different);
    }
    if (ok) {
        ok = write_file(disc, "disc bytes") &&
             calculate("betterww", "brisk_sail,instant_text",
                 BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS, different) &&
             !hashes_equal(first, different) &&
             calculate("othermod", "swift_sail,instant_text",
                 BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS, different) &&
             !hashes_equal(first, different);
    }
    if (ok) {
        // Actor spawn and heap policies differ between player clients and
        // the authoritative simulator; these local choices must not reject
        // an otherwise identical session.
        ok = calculate("betterww", "swift_sail,instant_text", 0u,
                 same) && hashes_equal(first, same) &&
             calculate("betterww", "swift_sail,instant_text",
                 BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS |
                     BLUEWAKE_COOP_IDENTITY_ACTOR_SYSTEM_HEAP,
                 same) && hashes_equal(first, same) &&
             calculate("betterww", "swift_sail,instant_text",
                 BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS |
                     BLUEWAKE_COOP_IDENTITY_ACTOR_EXPANDED_HEAP,
                 same) && hashes_equal(first, same) &&
             calculate("betterww", "swift_sail,instant_text", 0x10u,
                 different) && !hashes_equal(first, different);
    }

    std::error_code error;
    std::filesystem::remove_all(root, error);
    if (!ok || error) {
        std::fprintf(stderr,
            "Co-op game identity must reject different host, module, DOL, REL, disc, mods, options, or co-op features.\n");
        return 1;
    }
    return 0;
}
