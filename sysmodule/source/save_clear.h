#pragma once
#include <switch.h>

// Deletes all files and directories under the root of save_fs.
// Drains all batches until root is empty. Returns false if directory
// enumeration fails, any deletion fails, or max_passes is exhausted.
bool clear_save_root(FsFileSystem* save_fs, int max_passes = 4096);

// Pre-validates an inbound ZIP archive before touching live save data.
// Verifies stored-only method (0), flags, valid/safe filenames, payload
// bounds, per-file CRC32, and Central Directory / EOCD termination.
bool validate_save_archive(FsFileSystem* sd, const char* packed_path);

// Safely replaces save_fs contents from packed_path:
// 1. Pre-validates packed_path unless pre_validated is true (live save untouched on failure).
// 2. When existing_save is true, packs live save to rollback_path on sd
//    (refusing to overwrite an already-preserved rollback_path from a prior failure).
// 3. Clears save_fs, commits clear, unpacks packed_path, and commits save_fs.
// 4. On failure, rolls back save_fs from rollback_path (or clears partial new save).
bool restore_save_from_archive(FsFileSystem* sd, const char* packed_path,
                               FsFileSystem* save_fs, bool existing_save,
                               const char* rollback_path, u64 save_data_size,
                               bool pre_validated = false);
