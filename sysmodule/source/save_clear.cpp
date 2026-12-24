#include <stdio.h>
#include <string.h>
#include "save_clear.h"
#include "omnisave.h"

#pragma GCC diagnostic ignored "-Wformat-truncation"

static void ensure_parent_dirs(FsFileSystem* fs, const char* path) {
    char tmp[FS_MAX_PATH];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char* p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            fsFsCreateDirectory(fs, tmp);
            *p = '/';
        }
    }
}

bool clear_save_root(FsFileSystem* save_fs, int max_passes) {
    for (int pass = 0; pass < max_passes; pass++) {
        FsDir dir;
        if (R_FAILED(fsFsOpenDirectory(save_fs, "/",
                FsDirOpenMode_ReadFiles | FsDirOpenMode_ReadDirs, &dir)))
            return false;
        FsDirectoryEntry ents[ENTRY_BATCH];
        s64 count = 0;
        Result rd_rc = fsDirRead(&dir, &count, ENTRY_BATCH, ents);
        fsDirClose(&dir);
        if (R_FAILED(rd_rc)) return false;
        if (count <= 0) return true;

        bool batch_ok = true;
        for (s64 i = 0; i < count; i++) {
            char path[FS_MAX_PATH];
            snprintf(path, sizeof(path), "/%s", ents[i].name);
            if (ents[i].type == FsDirEntryType_Dir) {
                if (R_FAILED(fsFsDeleteDirectoryRecursively(save_fs, path)))
                    batch_ok = false;
            } else {
                if (R_FAILED(fsFsDeleteFile(save_fs, path)))
                    batch_ok = false;
            }
        }
        if (!batch_ok) return false;
    }
    return false;
}

bool restore_save_from_archive(FsFileSystem* sd, const char* packed_path,
                               FsFileSystem* save_fs, bool existing_save,
                               const char* rollback_path, u64 save_data_size,
                               bool pre_validated) {
    if (!pre_validated && !validate_save_archive(sd, packed_path)) {
        fs_log(sd, "RESTORE_VALIDATE_FAIL path=%s", packed_path);
        return false;
    }

    bool has_rollback = false;
    int rb_file_count = 0;
    if (existing_save && rollback_path && rollback_path[0]) {
        // Never overwrite an already-preserved rollback archive from a prior failed rollback.
        FsFile probe;
        if (R_SUCCEEDED(fsFsOpenFile(sd, rollback_path, FsOpenMode_Read, &probe))) {
            fsFileClose(&probe);
            fs_log(sd, "RESTORE_ROLLBACK_EXISTS preserved=%s", rollback_path);
            return false;
        }
        ensure_parent_dirs(sd, rollback_path);
        u32 rb_fp = 0;
        if (!pack_save(save_fs, "/", sd, rollback_path, save_data_size,
                       &rb_fp, &rb_file_count)) {
            fs_log(sd, "RESTORE_ROLLBACK_BACKUP_FAIL path=%s", rollback_path);
            fsFsDeleteFile(sd, rollback_path);
            return false;
        }
        fsFsCommit(sd);
        has_rollback = true;
    }

    bool ok = clear_save_root(save_fs);
    if (!ok) fs_log(sd, "INJECT_CLEAR_FAIL path=%s", packed_path);
    if (ok && R_FAILED(fsFsCommit(save_fs))) {
        fs_log(sd, "INJECT_CLEAR_COMMIT_FAIL path=%s", packed_path);
        ok = false;
    }
    if (ok) {
        ok = unpack_save(sd, packed_path, save_fs, NULL);
        if (!ok) fs_log(sd, "INJECT_UNPACK_FAIL path=%s", packed_path);
    }
    if (ok && R_FAILED(fsFsCommit(save_fs))) {
        fs_log(sd, "INJECT_COMMIT_FAIL path=%s", packed_path);
        ok = false;
    }

    if (ok) {
        if (has_rollback) {
            fsFsDeleteFile(sd, rollback_path);
            fsFsCommit(sd);
        }
        return true;
    }

    if (has_rollback) {
        fs_log(sd, "RESTORE_ROLLBACK_START path=%s files=%d", rollback_path, rb_file_count);
        bool rb_ok = clear_save_root(save_fs);
        if (rb_ok && R_FAILED(fsFsCommit(save_fs))) {
            rb_ok = false;
        }
        if (rb_ok && rb_file_count > 0) {
            rb_ok = unpack_save(sd, rollback_path, save_fs, NULL);
        }
        if (rb_ok && R_SUCCEEDED(fsFsCommit(save_fs))) {
            fsFsDeleteFile(sd, rollback_path);
            fsFsCommit(sd);
            fs_log(sd, "RESTORE_ROLLBACK_OK path=%s", rollback_path);
        } else {
            // Keep rollback_path on SD so the original save is not irretrievably lost.
            fs_log(sd, "RESTORE_ROLLBACK_FAIL preserved=%s", rollback_path);
        }
    } else {
        // Brand-new save: scrub any partial files left by a mid-unpack failure.
        clear_save_root(save_fs);
        fsFsCommit(save_fs);
    }
    return false;
}
