#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <vector>
#include "omnisave.h"
#include "save_clear.h"
#include "mock/vfs.hpp"

static VfsData g_vfs;
static FsFileSystem g_fs;

static void setup_save_fs() {
    g_vfs = VfsData{};
    g_fs.impl = &g_vfs;
    // Create the root directory so fsFsOpenDirectory("/", ...) succeeds.
    g_vfs.make_dir("/");
}

// ── clear_save_root: fsDirRead failure ────────────────────────────────────────

SCENARIO("clear_save_root returns false when fsDirRead fails", "[save_ops]") {
    GIVEN("a save filesystem root with some files") {
        setup_save_fs();
        g_vfs.put_file("/data.bin",   std::vector<uint8_t>{0x01, 0x02});
        g_vfs.put_file("/config.dat", std::vector<uint8_t>{0xFF});
        g_vfs.fail_next_dir_read = true;   // inject fsDirRead failure

        WHEN("clear_save_root is called") {
            bool result = clear_save_root(&g_fs);
            THEN("returns false (did not silently succeed)") {
                REQUIRE_FALSE(result);
            }
            AND_THEN("files are NOT deleted (no partial cleanup)") {
                REQUIRE(g_vfs.has_file("/data.bin"));
                REQUIRE(g_vfs.has_file("/config.dat"));
            }
        }
    }
}

// ── clear_save_root: success path ─────────────────────────────────────────────

SCENARIO("clear_save_root returns true and deletes all root entries", "[save_ops]") {
    GIVEN("a save filesystem with files and a subdirectory") {
        setup_save_fs();
        g_vfs.put_file("/save1.dat", std::vector<uint8_t>{0xAA});
        g_vfs.put_file("/subdir/nested.dat", std::vector<uint8_t>{0xBB});
        g_vfs.fail_next_dir_read = false;

        WHEN("clear_save_root is called") {
            bool result = clear_save_root(&g_fs);
            THEN("returns true") { REQUIRE(result); }
            AND_THEN("root-level file is gone") {
                REQUIRE_FALSE(g_vfs.has_file("/save1.dat"));
            }
            AND_THEN("subdirectory is gone") {
                REQUIRE_FALSE(g_vfs.has_dir("/subdir"));
            }
        }
    }
}

// ── clear_save_root: fsFsOpenDirectory failure ────────────────────────────────

SCENARIO("clear_save_root returns false when root directory cannot be opened", "[save_ops]") {
    GIVEN("a save filesystem where root dir does not exist") {
        g_vfs = VfsData{};   // no make_dir("/") — root missing
        g_fs.impl = &g_vfs;

        WHEN("clear_save_root is called") {
            bool result = clear_save_root(&g_fs);
            THEN("returns false") { REQUIRE_FALSE(result); }
        }
    }
}

// ── Issue #20: clear_save_root with >8 root entries ──────────────────────────

SCENARIO("clear_save_root deletes all root entries when more than ENTRY_BATCH (8) exist", "[save_ops]") {
    GIVEN("a save filesystem with 25 root entries (files and subdirectories)") {
        setup_save_fs();
        for (int i = 0; i < 18; i++) {
            g_vfs.put_file("/slot_" + std::to_string(i) + ".sav",
                           std::vector<uint8_t>{static_cast<uint8_t>(i)});
        }
        for (int i = 0; i < 7; i++) {
            g_vfs.put_file("/dir_" + std::to_string(i) + "/nested.dat",
                           std::vector<uint8_t>{0xCC, static_cast<uint8_t>(i)});
        }
        REQUIRE(g_vfs.list_dir("/", FsDirOpenMode_ReadFiles | FsDirOpenMode_ReadDirs).size() == 25);

        WHEN("clear_save_root is called") {
            bool result = clear_save_root(&g_fs);
            THEN("returns true and every file and subdirectory is gone") {
                REQUIRE(result);
                REQUIRE(g_vfs.files.empty());
                REQUIRE(g_vfs.list_dir("/", FsDirOpenMode_ReadFiles | FsDirOpenMode_ReadDirs).empty());
            }
        }
    }
}

SCENARIO("clear_save_root drains an exact multiple of ENTRY_BATCH (16) entries", "[save_ops]") {
    GIVEN("a save filesystem with 16 root files") {
        setup_save_fs();
        for (int i = 0; i < 16; i++) {
            g_vfs.put_file("/f_" + std::to_string(i) + ".bin", std::vector<uint8_t>{0x5A});
        }
        WHEN("clear_save_root is called") {
            REQUIRE(clear_save_root(&g_fs));
            THEN("all 16 files are removed") {
                REQUIRE(g_vfs.files.empty());
            }
        }
    }
}

SCENARIO("clear_save_root returns false when a deletion fails mid-clear", "[save_ops]") {
    GIVEN("a save filesystem with 10 files where the 5th delete fails") {
        setup_save_fs();
        for (int i = 0; i < 10; i++) {
            g_vfs.put_file("/f_" + std::to_string(i) + ".bin", std::vector<uint8_t>{0x01});
        }
        g_vfs.delete_fail_countdown = 5;

        WHEN("clear_save_root is called") {
            bool result = clear_save_root(&g_fs);
            THEN("returns false without infinite-looping") {
                REQUIRE_FALSE(result);
            }
        }
    }
}

SCENARIO("clear_save_root returns false when second-batch fsDirRead fails", "[save_ops]") {
    GIVEN("a save filesystem with 12 files where the 2nd fsDirRead fails") {
        setup_save_fs();
        for (int i = 0; i < 12; i++) {
            g_vfs.put_file("/f_" + std::to_string(i) + ".bin", std::vector<uint8_t>{0x01});
        }
        g_vfs.dir_read_fail_countdown = 2;

        WHEN("clear_save_root is called") {
            bool result = clear_save_root(&g_fs);
            THEN("returns false rather than silently leaving remaining entries") {
                REQUIRE_FALSE(result);
            }
        }
    }
}

// ── Issue #21: archive pre-validation and safe rollback on restore ───────────

static void append_u16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

static void append_u32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

// Builds a single-entry ZIP with caller-controlled method, flags, name, and payload.
static std::vector<uint8_t> make_custom_zip(const std::string& name,
                                            const std::vector<uint8_t>& payload,
                                            uint16_t method = 0,
                                            uint16_t flags = 0,
                                            bool corrupt_crc = false) {
    crc_init();
    uint32_t crc = crc_run(0, payload.data(), payload.size());
    if (corrupt_crc) crc ^= 0xDEADBEEFu;

    std::vector<uint8_t> out;
    // Local file header
    append_u32(out, 0x04034b50u);
    append_u16(out, 20);
    append_u16(out, flags);
    append_u16(out, method);
    append_u16(out, 0);
    append_u16(out, 0);
    append_u32(out, crc);
    append_u32(out, static_cast<uint32_t>(payload.size()));
    append_u32(out, static_cast<uint32_t>(payload.size()));
    append_u16(out, static_cast<uint16_t>(name.size()));
    append_u16(out, 0);
    out.insert(out.end(), name.begin(), name.end());
    out.insert(out.end(), payload.begin(), payload.end());

    uint32_t cd_off = static_cast<uint32_t>(out.size());
    // Central directory header
    append_u32(out, 0x02014b50u);
    append_u16(out, 20);
    append_u16(out, 20);
    append_u16(out, flags);
    append_u16(out, method);
    append_u16(out, 0);
    append_u16(out, 0);
    append_u32(out, crc);
    append_u32(out, static_cast<uint32_t>(payload.size()));
    append_u32(out, static_cast<uint32_t>(payload.size()));
    append_u16(out, static_cast<uint16_t>(name.size()));
    append_u16(out, 0);
    append_u16(out, 0);
    append_u16(out, 0);
    append_u16(out, 0);
    append_u32(out, 0);
    append_u32(out, 0);
    out.insert(out.end(), name.begin(), name.end());

    uint32_t cd_sz = static_cast<uint32_t>(out.size()) - cd_off;
    // End of central directory
    append_u32(out, 0x06054b50u);
    append_u16(out, 0);
    append_u16(out, 0);
    append_u16(out, 1);
    append_u16(out, 1);
    append_u32(out, cd_sz);
    append_u32(out, cd_off);
    append_u16(out, 0);
    return out;
}

SCENARIO("unsupported DEFLATE (method 8) ZIP is rejected without clearing live save", "[save_ops]") {
    GIVEN("a live save with multiple files and a DEFLATE-compressed inbound ZIP") {
        setup_save_fs();
        g_vfs.put_file("/slot1.sav", std::vector<uint8_t>{0x11, 0x22, 0x33});
        g_vfs.put_file("/slot2.sav", std::vector<uint8_t>{0x44, 0x55});
        g_vfs.put_file("/sub/meta.bin", std::vector<uint8_t>{0x99});

        VfsData sd_vfs;
        FsFileSystem sd_fs;
        sd_fs.impl = &sd_vfs;
        sd_vfs.make_dir("/");
        sd_vfs.put_file("/inbound/save.zip",
                        make_custom_zip("slot1.sav", {0x01, 0x02, 0x03}, /*method=*/8));

        WHEN("restore_save_from_archive is called") {
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/save.zip", &g_fs, true, "/rollback/test.zip", 0x10000);
            THEN("restore fails and all original live save files remain untouched") {
                REQUIRE_FALSE(ok);
                REQUIRE(g_vfs.get_file("/slot1.sav") == std::vector<uint8_t>{0x11, 0x22, 0x33});
                REQUIRE(g_vfs.get_file("/slot2.sav") == std::vector<uint8_t>{0x44, 0x55});
                REQUIRE(g_vfs.get_file("/sub/meta.bin") == std::vector<uint8_t>{0x99});
                REQUIRE_FALSE(sd_vfs.has_file("/rollback/test.zip"));
            }
        }
    }
}

SCENARIO("malformed, truncated, CRC-corrupt, and path-traversal ZIPs are rejected before clear", "[save_ops]") {
    GIVEN("a live save with existing data") {
        setup_save_fs();
        g_vfs.put_file("/live.sav", std::vector<uint8_t>{0xDE, 0xAD, 0xBE, 0xEF});

        VfsData sd_vfs;
        FsFileSystem sd_fs;
        sd_fs.impl = &sd_vfs;
        sd_vfs.make_dir("/");

        auto valid_zip = make_custom_zip("new.sav", {0x01, 0x02, 0x03, 0x04});
        std::vector<uint8_t> truncated_payload(valid_zip.begin(), valid_zip.begin() + 38);
        std::vector<uint8_t> truncated_cd(valid_zip.begin(), valid_zip.end() - 10);

        std::vector<std::pair<std::string, std::vector<uint8_t>>> bad_archives = {
            {"garbage", {'N', 'O', 'T', 'A', 'Z', 'I', 'P', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
            {"truncated_payload", truncated_payload},
            {"truncated_cd", truncated_cd},
            {"bad_crc", make_custom_zip("new.sav", {0x01, 0x02}, 0, 0, /*corrupt_crc=*/true)},
            {"data_descriptor", make_custom_zip("new.sav", {0x01, 0x02}, 0, /*flags=*/0x0008)},
            {"traversal", make_custom_zip("../escape.sav", {0x01})},
            {"nested_traversal", make_custom_zip("a/../escape.sav", {0x01})},
            {"abs_path", make_custom_zip("/abs.sav", {0x01})},
            {"dir_entry", make_custom_zip("folder/", {})},
        };

        for (const auto& [label, bytes] : bad_archives) {
            INFO("bad archive case: " << label);
            sd_vfs.put_file("/inbound/bad.zip", bytes);
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/bad.zip", &g_fs, true, "/rollback/test.zip", 0x10000);
            REQUIRE_FALSE(ok);
            REQUIRE(g_vfs.get_file("/live.sav") == std::vector<uint8_t>{0xDE, 0xAD, 0xBE, 0xEF});
        }
    }
}

SCENARIO("mid-extraction write failure rolls back live save from SD backup", "[save_ops]") {
    GIVEN("a live save and a valid multi-file inbound ZIP, with a write failure on the 2nd extracted file") {
        setup_save_fs();
        g_vfs.put_file("/orig_a.sav", std::vector<uint8_t>{0xAA, 0xBB, 0xCC});
        g_vfs.put_file("/orig_dir/orig_b.sav", std::vector<uint8_t>{0x10, 0x20, 0x30, 0x40});

        // Build a valid 2-file inbound ZIP using pack_save from a staging VFS.
        VfsData inbound_src_vfs;
        FsFileSystem inbound_src_fs;
        inbound_src_fs.impl = &inbound_src_vfs;
        inbound_src_vfs.put_file("/new_1.sav", std::vector<uint8_t>{0x01, 0x02});
        inbound_src_vfs.put_file("/new_2.sav", std::vector<uint8_t>{0x03, 0x04});

        VfsData sd_vfs;
        FsFileSystem sd_fs;
        sd_fs.impl = &sd_vfs;
        sd_vfs.make_dir("/");
        u32 fp = 0;
        int fc = 0;
        REQUIRE(pack_save(&inbound_src_fs, "/", &sd_fs, "/inbound/save.zip", 0x10000, &fp, &fc));
        REQUIRE(fc == 2);

        // Fail the 2nd fsFileWrite on save_fs (during extraction of new_2.sav after root was cleared).
        g_vfs.write_fail_countdown = 2;

        WHEN("restore_save_from_archive is called") {
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/save.zip", &g_fs, true, "/rollback/test.zip", 0x10000);

            THEN("restore returns false and original live save files are completely restored") {
                REQUIRE_FALSE(ok);
                REQUIRE(g_vfs.get_file("/orig_a.sav") == std::vector<uint8_t>{0xAA, 0xBB, 0xCC});
                REQUIRE(g_vfs.get_file("/orig_dir/orig_b.sav") == std::vector<uint8_t>{0x10, 0x20, 0x30, 0x40});
                REQUIRE_FALSE(g_vfs.has_file("/new_1.sav"));
                REQUIRE_FALSE(g_vfs.has_file("/new_2.sav"));
                REQUIRE_FALSE(sd_vfs.has_file("/rollback/test.zip"));
            }
        }
    }
}

SCENARIO("valid restore replaces >8-entry save cleanly and cleans up rollback backup", "[save_ops]") {
    GIVEN("a live save with 12 files and a valid 2-file inbound ZIP") {
        setup_save_fs();
        for (int i = 0; i < 12; i++) {
            g_vfs.put_file("/old_" + std::to_string(i) + ".sav", std::vector<uint8_t>{0xFF});
        }

        VfsData inbound_src_vfs;
        FsFileSystem inbound_src_fs;
        inbound_src_fs.impl = &inbound_src_vfs;
        inbound_src_vfs.put_file("/fresh.sav", std::vector<uint8_t>{0x42, 0x43});
        inbound_src_vfs.put_file("/sub/fresh2.sav", std::vector<uint8_t>{0x99});

        VfsData sd_vfs;
        FsFileSystem sd_fs;
        sd_fs.impl = &sd_vfs;
        sd_vfs.make_dir("/");
        u32 fp = 0;
        int fc = 0;
        REQUIRE(pack_save(&inbound_src_fs, "/", &sd_fs, "/inbound/save.zip", 0x10000, &fp, &fc));

        WHEN("restore_save_from_archive is called") {
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/save.zip", &g_fs, true, "/rollback/test.zip", 0x10000);
            THEN("returns true, all 12 old files are gone, new files exist, rollback cleaned") {
                REQUIRE(ok);
                REQUIRE(g_vfs.files.size() == 2);
                REQUIRE(g_vfs.get_file("/fresh.sav") == std::vector<uint8_t>{0x42, 0x43});
                REQUIRE(g_vfs.get_file("/sub/fresh2.sav") == std::vector<uint8_t>{0x99});
                REQUIRE_FALSE(sd_vfs.has_file("/rollback/test.zip"));
            }
        }
    }
}

SCENARIO("rollback backup failure aborts before clearing live save", "[save_ops]") {
    GIVEN("a live save and a valid inbound ZIP, when SD cannot create the rollback file") {
        setup_save_fs();
        g_vfs.put_file("/precious.sav", std::vector<uint8_t>{0x77, 0x88});

        VfsData sd_vfs;
        FsFileSystem sd_fs;
        sd_fs.impl = &sd_vfs;
        sd_vfs.make_dir("/");
        sd_vfs.put_file("/inbound/save.zip", make_custom_zip("new.sav", {0x01}));
        // Fail the next fsFsCreateFile on SD (the rollback archive creation).
        sd_vfs.create_fail_countdown = 1;

        WHEN("restore_save_from_archive is called") {
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/save.zip", &g_fs, true, "/rollback/test.zip", 0x10000);
            THEN("restore fails without clearing the live save") {
                REQUIRE_FALSE(ok);
                REQUIRE(g_vfs.get_file("/precious.sav") == std::vector<uint8_t>{0x77, 0x88});
            }
        }
    }
}

SCENARIO("clear_save_root handles directory delete failure and max_passes cap", "[save_ops]") {
    GIVEN("a save root with a subdirectory and a delete failure injected") {
        setup_save_fs();
        g_vfs.put_file("/dir_a/sub.sav", std::vector<uint8_t>{0x01});
        g_vfs.delete_fail_countdown = 1;

        WHEN("clear_save_root is called") {
            bool ok = clear_save_root(&g_fs);
            THEN("returns false when recursive directory deletion fails") {
                REQUIRE_FALSE(ok);
            }
        }
    }

    GIVEN("more than ENTRY_BATCH files with max_passes=1") {
        setup_save_fs();
        for (int i = 0; i < 12; i++) {
            char p[32];
            snprintf(p, sizeof(p), "/f%02d.sav", i);
            g_vfs.put_file(p, std::vector<uint8_t>{(uint8_t)i});
        }
        WHEN("clear_save_root is called with max_passes=1") {
            bool ok = clear_save_root(&g_fs, 1);
            THEN("returns false when pass budget is exhausted") {
                REQUIRE_FALSE(ok);
            }
        }
    }
}

SCENARIO("double failure during rollback preserves rollback archive on SD", "[save_ops]") {
    GIVEN("a live save, a valid inbound ZIP, and failures on both unpack and rollback") {
        setup_save_fs();
        g_vfs.put_file("/orig.sav", std::vector<uint8_t>{0xAA, 0xBB});

        VfsData sd_vfs;
        FsFileSystem sd_fs;
        sd_fs.impl = &sd_vfs;
        sd_vfs.make_dir("/");
        sd_vfs.put_file("/inbound/save.zip", make_custom_zip("new.sav", {0x01, 0x02}));

        // First write fails (inbound unpack fails); then rollback clear fails via dir_read_fail.
        g_vfs.write_fail_countdown = 1;
        // Pass 1 of clear_save_root (reads /orig.sav -> deletes it), pass 2 (empty -> returns true),
        // then unpack fails on write, then rollback's clear_save_root calls dir_read #3 -> fail it!
        // Note: pack_save also reads "/" once before clear_save_root, so:
        // dir_read #1 = pack_save, #2 = clear pass 1, #3 = clear pass 2, #4 = rollback clear -> fail!
        g_vfs.dir_read_fail_countdown = 4;

        WHEN("restore_save_from_archive is called") {
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/save.zip", &g_fs, true, "/rollback/keep.zip", 0x10000);
            THEN("returns false and preserves the rollback archive on SD") {
                REQUIRE_FALSE(ok);
                REQUIRE(sd_vfs.has_file("/rollback/keep.zip"));
            }
        }
    }
}

SCENARIO("validate_save_archive and unpack_save reject edge-case truncated/malformed ZIPs", "[save_ops]") {
    setup_save_fs();
    VfsData sd_vfs;
    FsFileSystem sd_fs;
    sd_fs.impl = &sd_vfs;
    sd_vfs.make_dir("/");

    // 1. Missing file
    REQUIRE_FALSE(validate_save_archive(&sd_fs, "/does_not_exist.zip"));

    // 2. Too small (< 22 bytes)
    sd_vfs.put_file("/tiny.zip", std::vector<uint8_t>{'P', 'K', 0x05, 0x06, 0x00});
    REQUIRE_FALSE(validate_save_archive(&sd_fs, "/tiny.zip"));

    // 3. Truncated LFH (< 30 bytes after PK\x03\x04, padded to 24 bytes total)
    {
        std::vector<uint8_t> z(24, 0);
        z[0] = 'P'; z[1] = 'K'; z[2] = 0x03; z[3] = 0x04;
        sd_vfs.put_file("/trunc_lfh.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/trunc_lfh.zip"));
    }

    // 4. comp_sz != fsize (method 0)
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4});
        z[18] = 2; // comp_sz = 2 while fsize = 4
        sd_vfs.put_file("/size_mismatch.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/size_mismatch.zip"));
    }

    // 5. fname_len == 0 (both validate_save_archive and unpack_save)
    {
        auto z = make_custom_zip("a.sav", {1, 2});
        z[26] = 0; z[27] = 0; // fname_len = 0
        sd_vfs.put_file("/empty_name.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/empty_name.zip"));
        REQUIRE_FALSE(unpack_save(&sd_fs, "/empty_name.zip", &g_fs, nullptr));
    }

    // 6. fname_len + extra_len extends past EOF
    {
        auto z = make_custom_zip("a.sav", {1, 2});
        z[28] = 0xFF; z[29] = 0x0F; // huge extra_len
        sd_vfs.put_file("/trunc_name.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/trunc_name.zip"));
    }

    // 7. Truncated right after local entry (< 4 bytes left before CD)
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4});
        // LFH (30) + "a.sav" (5) + data (4) = 39 bytes; keep 41 bytes (2 trailing bytes)
        z.resize(41);
        sd_vfs.put_file("/trunc_after_lfh.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/trunc_after_lfh.zip"));
    }

    // 8. Truncated CDH (< 46 bytes)
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4});
        // CD starts at 39; keep 39 + 10 = 49 bytes
        z.resize(49);
        sd_vfs.put_file("/trunc_cdh.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/trunc_cdh.zip"));
    }

    // 9. CDH with oversized nlen past EOF
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4});
        z[39 + 28] = 0xFF; z[39 + 29] = 0x0F;
        sd_vfs.put_file("/cdh_oversize.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/cdh_oversize.zip"));
    }

    // 10. Truncated EOCD (< 22 bytes)
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4});
        // EOCD starts at 39 + 46 + 5 = 90; keep 90 + 10 = 100 bytes
        z.resize(100);
        sd_vfs.put_file("/trunc_eocd.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/trunc_eocd.zip"));
    }

    // 11. EOCD with comment_len past EOF
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4});
        z[90 + 20] = 0xFF; z[90 + 21] = 0x00;
        sd_vfs.put_file("/eocd_oversize.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/eocd_oversize.zip"));
    }

    // 12. Unexpected signature in Central Directory section (after valid CDH)
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4});
        // Corrupt EOCD signature at offset 90 to garbage
        z[90] = 'X'; z[91] = 'Y'; z[92] = 'Z'; z[93] = '!';
        sd_vfs.put_file("/bad_cd_sig.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/bad_cd_sig.zip"));
    }

    // 13. Direct unpack_save defense-in-depth rejects DEFLATE (method 8)
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4}, /*method=*/8);
        sd_vfs.put_file("/deflate_direct.zip", z);
        REQUIRE_FALSE(unpack_save(&sd_fs, "/deflate_direct.zip", &g_fs, nullptr));
    }

    // 14. I/O read errors during filename, payload CRC pass, Central Directory pass, and CD name
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4});
        sd_vfs.put_file("/valid_io.zip", z);
        // Reads: #1 LFH sig, #2 LFH hdr, #3 filename
        sd_vfs.read_fail_countdown = 3;
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/valid_io.zip"));
        // Reads: #4 payload chunk
        sd_vfs.read_fail_countdown = 4;
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/valid_io.zip"));
        // Reads: #5 break-out CD sig, #6 CD loop sig
        sd_vfs.read_fail_countdown = 6;
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/valid_io.zip"));
        // Reads: #7 CDH 46B, #8 CDH filename
        sd_vfs.read_fail_countdown = 8;
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/valid_io.zip"));
    }

    // 15. Empty 0-entry ZIP (EOCD only) rejected so it cannot wipe a live save
    {
        std::vector<uint8_t> empty_zip(22, 0);
        empty_zip[0] = 'P'; empty_zip[1] = 'K'; empty_zip[2] = 0x05; empty_zip[3] = 0x06;
        sd_vfs.put_file("/empty_entries.zip", empty_zip);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/empty_entries.zip"));
    }

    // 16. Trailing garbage after EOCD rejected
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4});
        z.push_back(0x00);
        sd_vfs.put_file("/trailing.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/trailing.zip"));
    }

    // 17. ZIP64 sentinel size (0xFFFFFFFF) and disallowed GP flags (0x0040) rejected; UTF-8 (0x0800) allowed
    {
        auto z64 = make_custom_zip("a.sav", {1, 2, 3, 4});
        z64[18] = z64[19] = z64[20] = z64[21] = 0xFF;
        z64[22] = z64[23] = z64[24] = z64[25] = 0xFF;
        sd_vfs.put_file("/zip64.zip", z64);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/zip64.zip"));

        auto zenc = make_custom_zip("a.sav", {1, 2, 3, 4}, /*method=*/0, /*flags=*/0x0040);
        sd_vfs.put_file("/strong_enc.zip", zenc);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/strong_enc.zip"));

        auto zutf8 = make_custom_zip("a.sav", {1, 2, 3, 4}, /*method=*/0, /*flags=*/0x0800);
        sd_vfs.put_file("/utf8_ok.zip", zutf8);
        REQUIRE(validate_save_archive(&sd_fs, "/utf8_ok.zip"));
    }

    // 18. Dot-segment and double-slash paths rejected
    for (const char* bad : {".", "./a.sav", "a/./b.sav", "a/.", "a//b.sav"}) {
        auto z = make_custom_zip(bad, {1, 2});
        sd_vfs.put_file("/bad_path.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/bad_path.zip"));
    }

    // 19. LFH <-> CDH mismatch (different CRC in CDH) and EOCD field mismatch rejected
    {
        auto z = make_custom_zip("a.sav", {1, 2, 3, 4});
        // CD starts at 39; CDH CRC is at +16
        z[39 + 16] ^= 0xFF;
        sd_vfs.put_file("/cdh_mismatch.zip", z);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/cdh_mismatch.zip"));

        auto z2 = make_custom_zip("a.sav", {1, 2, 3, 4});
        // EOCD starts at 90; disk_num is at +4
        z2[90 + 4] = 1;
        sd_vfs.put_file("/eocd_disk.zip", z2);
        REQUIRE_FALSE(validate_save_archive(&sd_fs, "/eocd_disk.zip"));
    }
}

SCENARIO("restore_save_from_archive guards preserved rollback, commit failures, and new-save cleanup", "[save_ops]") {
    GIVEN("an already-preserved rollback archive exists on SD") {
        setup_save_fs();
        g_vfs.put_file("/partial.sav", std::vector<uint8_t>{0x11});
        VfsData sd_vfs;
        FsFileSystem sd_fs;
        sd_fs.impl = &sd_vfs;
        sd_vfs.make_dir("/");
        sd_vfs.put_file("/inbound/save.zip", make_custom_zip("new.sav", {0x22}));
        sd_vfs.put_file("/rollback/keep.zip", std::vector<uint8_t>{0xDE, 0xAD, 0xBE, 0xEF});

        WHEN("restore_save_from_archive is called") {
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/save.zip", &g_fs, true, "/rollback/keep.zip", 0x10000);
            THEN("refuses to clobber the preserved rollback archive") {
                REQUIRE_FALSE(ok);
                REQUIRE(sd_vfs.get_file("/rollback/keep.zip") == std::vector<uint8_t>{0xDE, 0xAD, 0xBE, 0xEF});
            }
        }
    }

    GIVEN("fsFsCommit fails after clear, during unpack, after unpack, or during rollback") {
        setup_save_fs();
        g_vfs.put_file("/orig.sav", std::vector<uint8_t>{0xAA, 0xBB});
        VfsData sd_vfs;
        FsFileSystem sd_fs;
        sd_fs.impl = &sd_vfs;
        sd_vfs.make_dir("/");
        sd_vfs.put_file("/inbound/save.zip", make_custom_zip("new.sav", {0x01, 0x02}));

        WHEN("commit fails immediately after clear_save_root (#1)") {
            g_vfs.commit_fail_countdown = 1;
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/save.zip", &g_fs, true, "/rollback/c1.zip", 0x10000, true);
            THEN("fails and rolls back cleanly") {
                REQUIRE_FALSE(ok);
                REQUIRE(g_vfs.get_file("/orig.sav") == std::vector<uint8_t>{0xAA, 0xBB});
                REQUIRE_FALSE(sd_vfs.has_file("/rollback/c1.zip"));
            }
        }

        WHEN("commit fails inside unpack_save (#2)") {
            g_vfs.commit_fail_countdown = 2;
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/save.zip", &g_fs, true, "/rollback/c2.zip", 0x10000, true);
            THEN("fails and rolls back cleanly") {
                REQUIRE_FALSE(ok);
                REQUIRE(g_vfs.get_file("/orig.sav") == std::vector<uint8_t>{0xAA, 0xBB});
            }
        }

        WHEN("final commit fails after unpack_save (#3)") {
            g_vfs.commit_fail_countdown = 3;
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/save.zip", &g_fs, true, "/rollback/c3.zip", 0x10000, true);
            THEN("fails and rolls back cleanly") {
                REQUIRE_FALSE(ok);
                REQUIRE(g_vfs.get_file("/orig.sav") == std::vector<uint8_t>{0xAA, 0xBB});
            }
        }

        WHEN("commit fails during rollback clear (#4 after #3 failed)") {
            // Trigger #1 (after clear) fail + next commit fail during rollback clear
            g_vfs.write_fail_countdown = 1;
            // Commit #1 is post-clear (succeeds), unpack fails on write, commit #2 is rollback post-clear (fails!)
            g_vfs.commit_fail_countdown = 2;
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/save.zip", &g_fs, true, "/rollback/c4.zip", 0x10000, true);
            THEN("fails and preserves rollback archive on SD") {
                REQUIRE_FALSE(ok);
                REQUIRE(sd_vfs.has_file("/rollback/c4.zip"));
            }
        }
    }

    GIVEN("a brand-new save (existing_save=false) whose unpack fails partway") {
        setup_save_fs();
        VfsData sd_vfs;
        FsFileSystem sd_fs;
        sd_fs.impl = &sd_vfs;
        sd_vfs.make_dir("/");
        // Create a 2-file archive via pack_save from a temp source FS
        VfsData src_vfs;
        FsFileSystem src_fs;
        src_fs.impl = &src_vfs;
        src_vfs.make_dir("/");
        src_vfs.put_file("/a.sav", std::vector<uint8_t>{1, 2});
        src_vfs.put_file("/b.sav", std::vector<uint8_t>{3, 4});
        u32 fp = 0; int fc = 0;
        REQUIRE(pack_save(&src_fs, "/", &sd_fs, "/inbound/two.zip", 0x10000, &fp, &fc));

        // Fail on the 2nd file's write so /a.sav was written before failure
        g_vfs.write_fail_countdown = 2;
        WHEN("restore_save_from_archive runs with existing_save=false") {
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/two.zip", &g_fs, false, "/rollback/unused.zip", 0x10000);
            THEN("returns false and scrubs partial /a.sav from the new save") {
                REQUIRE_FALSE(ok);
                REQUIRE(g_vfs.files.empty());
            }
        }
    }

    GIVEN("an >8 MiB save file whose mid-file 8 MiB flush commit fails") {
        setup_save_fs();
        g_vfs.put_file("/orig.sav", std::vector<uint8_t>{0x55});
        VfsData sd_vfs;
        FsFileSystem sd_fs;
        sd_fs.impl = &sd_vfs;
        sd_vfs.make_dir("/");
        std::vector<uint8_t> big(8 * 1024 * 1024 + 16, 0x33);
        sd_vfs.put_file("/inbound/big.zip", make_custom_zip("big.sav", big));

        // Commit #1 = post-clear (succeeds), Commit #2 = 8 MiB mid-file flush inside unpack_save (fails!)
        g_vfs.commit_fail_countdown = 2;
        WHEN("restore_save_from_archive runs") {
            bool ok = restore_save_from_archive(
                &sd_fs, "/inbound/big.zip", &g_fs, true, "/rollback/big.zip", 0x1000000, true);
            THEN("fails immediately on mid-file flush error and rolls back original save") {
                REQUIRE_FALSE(ok);
                REQUIRE(g_vfs.get_file("/orig.sav") == std::vector<uint8_t>{0x55});
                REQUIRE_FALSE(sd_vfs.has_file("/rollback/big.zip"));
            }
        }
    }
}
