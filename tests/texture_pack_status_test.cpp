// Tests for texture pack load status and wording (texture_pack_status.h, #336).
#include <cassert>
#include <cstdio>
#include <string>

#include "../runtime/host/src/texture_pack_status.h"

int main() {
    using bw_texture_pack::PackState;
    using bw_texture_pack::PackStatus;
    using bw_texture_pack::describe_mobile_detail;
    using bw_texture_pack::describe_status;
    using bw_texture_pack::state_of;

    // 1. Off, nothing loaded at startup.
    {
        const PackStatus s = describe_status("", 0, "", -1);
        assert(s.state == PackState::Off);
        assert(s.summary.find("Off.") == 0);
        assert(s.detail.empty());
    }

    // 2. Turned off after a pack loaded at startup: notes the active session count.
    {
        const PackStatus s = describe_status("", 0, "/packs/GZL", 5739);
        assert(s.state == PackState::Off);
        assert(s.summary.find("Off.") == 0);
        assert(s.detail == "5739 textures loaded when BlueWake started; off when BlueWake starts again.");
    }

    // 3. Active folder loaded > 0 replacements: green Ready with real renderer count
    //    leading and on-disk count as detail (even when the two counts differ).
    {
        const PackStatus s = describe_status("/packs/GZL", 5749, "/packs/GZL", 5734);
        assert(s.state == PackState::Ready);
        assert(s.summary == "5734 textures loaded when BlueWake started.");
        assert(s.detail == "5749 textures in /packs/GZL");
    }

    // 4. Singular loaded texture, and files removed from disk after startup.
    {
        const PackStatus s = describe_status("/packs/one", 0, "/packs/one", 1);
        assert(s.state == PackState::Ready);
        assert(s.summary == "1 texture loaded when BlueWake started.");
        assert(s.detail == "Folder: /packs/one");
    }

    // 5. Silent-failure regression (#336): files exist on disk, but renderer
    //    registered 0 replacements -> must be RED (Empty), never green, and say why.
    {
        const PackStatus s = describe_status("/packs/wrong-names", 42, "/packs/wrong-names", 0);
        assert(s.state == PackState::Empty);
        assert(s.summary.find("0 textures loaded when BlueWake started") != std::string::npos);
        assert(s.summary.find("42 files") != std::string::npos);
        assert(s.summary.find("tex1_...") != std::string::npos);
        assert(s.detail == "/packs/wrong-names");
    }

    // 6. Singular file on disk, 0 loaded.
    {
        const PackStatus s = describe_status("/packs/single-bad", 1, "/packs/single-bad", 0);
        assert(s.state == PackState::Empty);
        assert(s.summary.find("1 file in the folder") != std::string::npos);
        assert(s.detail == "/packs/single-bad");
    }

    // 7. Empty or missing folder at startup (0 on disk, 0 loaded): red with
    //    empty-folder reason, not wrong-naming reason.
    {
        const PackStatus s = describe_status("/packs/empty", 0, "/packs/empty", 0);
        assert(s.state == PackState::Empty);
        assert(s.summary == "0 textures loaded when BlueWake started: no .png or .dds textures found in the chosen folder.");
        assert(s.detail == "/packs/empty");
    }

    // 8. Newly chosen folder with textures (different from startup): amber Pending,
    //    not green until the renderer actually loads it.
    {
        const PackStatus s = describe_status("/packs/new-pack", 3546, "", -1);
        assert(s.state == PackState::Pending);
        assert(s.summary == "3546 textures in /packs/new-pack");
        assert(s.detail == "Loaded when BlueWake starts again.");
    }

    // 9. Switching from an active loaded pack to a different folder: amber Pending,
    //    preserving the current session's loaded count in the detail line.
    {
        const PackStatus s = describe_status("/packs/wwhd", 3546, "/packs/GZL", 5739);
        assert(s.state == PackState::Pending);
        assert(s.summary == "3546 textures in /packs/wwhd");
        assert(s.detail == "5739 textures loaded when BlueWake started; new folder loads when BlueWake starts again.");
    }

    // 10. Newly chosen empty folder: red Empty, and does NOT claim it will load at next start.
    {
        const PackStatus s = describe_status("/packs/empty-new", 0, "/packs/GZL", 5739);
        assert(s.state == PackState::Empty);
        assert(s.summary == "No .png or .dds textures found in the chosen folder.");
        assert(s.detail == "/packs/empty-new");
    }

    // 11. Same folder as env var, but renderer did not run pack loading (loaded == -1,
    //     e.g. headless): Pending rather than falsely red when files exist on disk.
    {
        const PackStatus s = describe_status("/packs/GZL", 100, "/packs/GZL", -1);
        assert(s.state == PackState::Pending);
        assert(s.summary == "100 textures in /packs/GZL");
        assert(s.detail == "Loaded when BlueWake starts again.");
    }

    // 12. state_of() helper consistency.
    assert(state_of(0, false) == PackState::Off);
    assert(state_of(10, false) == PackState::Off);
    assert(state_of(0, true) == PackState::Empty);
    assert(state_of(10, true) == PackState::Pending);

    // 13. Mobile (iOS / Android) subtitle detail parity.
    assert(describe_mobile_detail(5749, true, 5739) == "5739 loaded (5749 installed)");
    assert(describe_mobile_detail(0, true, 12) == "12 loaded");
    assert(describe_mobile_detail(42, true, 0) == "None loaded (42 files, none matching)");
    assert(describe_mobile_detail(1, true, 0) == "None loaded (1 file, none matching)");
    assert(describe_mobile_detail(0, true, 0) == "None loaded (no pack installed)");
    assert(describe_mobile_detail(3546, false, -1) == "3546 textures installed");
    assert(describe_mobile_detail(1, false, -1) == "1 texture installed");
    assert(describe_mobile_detail(0, false, -1) == "No pack installed yet");
    assert(describe_mobile_detail(3546, true, -1) == "3546 textures installed");

    std::printf("texture_pack_status_test: OK\n");
    return 0;
}
