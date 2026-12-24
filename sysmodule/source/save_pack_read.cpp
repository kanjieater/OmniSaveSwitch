#include <string.h>
#include <stdio.h>
#include "omnisave.h"
#include "save_clear.h"

#pragma GCC diagnostic ignored "-Wformat-truncation"

static uint16_t read_u16_le(const uint8_t* p) {
    return (uint16_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8));
}

static uint32_t read_u32_le(const uint8_t* p) {
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static uint32_t fold_entry_meta(uint32_t h, uint32_t lhdr_off, uint16_t flags,
                                uint16_t method, uint32_t crc, uint32_t comp_sz,
                                uint32_t fsize, const char* name, uint16_t nlen) {
    uint32_t vals[5] = { lhdr_off, ((uint32_t)flags << 16) | method, crc, comp_sz, fsize };
    h = crc_run(h, vals, sizeof(vals));
    return crc_run(h, name, nlen);
}

// ── Relative path safety validation ───────────────────────────────────────────

static bool is_safe_zip_relpath(const char* relp, uint16_t len) {
    if (len == 0 || len >= FS_MAX_PATH - 1) return false;
    if (memchr(relp, '\0', len) != NULL) return false;
    if (relp[0] == '/' || relp[len - 1] == '/') return false;
    if (strchr(relp, '\\') != NULL) return false;
    if (strstr(relp, "//") != NULL) return false;
    if (strcmp(relp, ".") == 0 || strcmp(relp, "..") == 0) return false;
    if (strncmp(relp, "./", 2) == 0 || strncmp(relp, "../", 3) == 0) return false;
    if (strstr(relp, "/./") != NULL || strstr(relp, "/../") != NULL) return false;
    if (len >= 2 && strcmp(relp + len - 2, "/.") == 0) return false;
    if (len >= 3 && strcmp(relp + len - 3, "/..") == 0) return false;
    return true;
}

static bool read_exact(FsFile* f, s64 off, s64 file_size, void* dst, size_t len) {
    if (off < 0 || (s64)len > file_size - off) return false;
    uint64_t nr = 0;
    return R_SUCCEEDED(fsFileRead(f, off, dst, len, FsReadOption_None, &nr)) && nr == len;
}

// ── Public: validate_save_archive ─────────────────────────────────────────────

bool validate_save_archive(FsFileSystem* sd, const char* packed_path) {
    crc_init();
    FsFile in_f;
    if (R_FAILED(fsFsOpenFile(sd, packed_path, FsOpenMode_Read, &in_f))) {
        fs_log(sd, "VALIDATE_OPEN_FAIL path=%s", packed_path);
        return false;
    }

    s64 file_size = 0;
    if (R_FAILED(fsFileGetSize(&in_f, &file_size)) || file_size < 22 ||
        file_size >= (s64)0xFFFFFFFFu) {
        fs_log(sd, "VALIDATE_SIZE_FAIL path=%s sz=%lld", packed_path, (long long)file_size);
        fsFileClose(&in_f);
        return false;
    }

    s64 off = 0;
    uint32_t local_entries = 0;
    uint32_t local_hash = 0;
    bool ok = true;

    while (ok) {
        uint8_t sig[4];
        if (!read_exact(&in_f, off, file_size, sig, 4)) {
            fs_log(sd, "VALIDATE_TRUNC_SIG path=%s off=%lld", packed_path, (long long)off);
            ok = false;
            break;
        }
        if (sig[0] == 'P' && sig[1] == 'K' &&
            ((sig[2] == 0x01 && sig[3] == 0x02) || (sig[2] == 0x05 && sig[3] == 0x06)))
            break;
        if (!(sig[0] == 'P' && sig[1] == 'K' && sig[2] == 0x03 && sig[3] == 0x04)) {
            fs_log(sd, "VALIDATE_SIG_FAIL path=%s off=%lld sig=%02x%02x%02x%02x",
                   packed_path, (long long)off, sig[0], sig[1], sig[2], sig[3]);
            ok = false;
            break;
        }

        s64 lhdr_off = off;
        uint8_t hdr[30];
        if (!read_exact(&in_f, off, file_size, hdr, 30)) {
            fs_log(sd, "VALIDATE_TRUNC_HDR path=%s off=%lld", packed_path, (long long)off);
            ok = false;
            break;
        }
        uint16_t flags     = read_u16_le(hdr + 6);
        uint16_t method    = read_u16_le(hdr + 8);
        uint32_t exp_crc   = read_u32_le(hdr + 14);
        uint32_t comp_sz   = read_u32_le(hdr + 18);
        uint32_t fsize     = read_u32_le(hdr + 22);
        uint16_t fname_len = read_u16_le(hdr + 26);
        uint16_t extra_len = read_u16_le(hdr + 28);
        off += 30;

        // Only bit 11 (UTF-8 encoding) is permitted; method must be 0 (stored) and non-ZIP64.
        if ((flags & ~0x0800u) != 0 || method != 0 || comp_sz != fsize ||
            fsize == 0xFFFFFFFFu) {
            fs_log(sd, "VALIDATE_METHOD_FAIL method=%u flags=%04x comp=%u uncomp=%u",
                   method, flags, comp_sz, fsize);
            ok = false;
            break;
        }
        if (fname_len == 0 || fname_len >= FS_MAX_PATH - 1) {
            fs_log(sd, "VALIDATE_NAMELEN_FAIL len=%u", fname_len);
            ok = false;
            break;
        }
        if ((s64)fname_len + (s64)extra_len > file_size - off) {
            fs_log(sd, "VALIDATE_TRUNC_NAME path=%s off=%lld", packed_path, (long long)off);
            ok = false;
            break;
        }

        char relp[FS_MAX_PATH];
        if (!read_exact(&in_f, off, file_size, relp, fname_len)) {
            ok = false;
            break;
        }
        relp[fname_len] = '\0';
        off += (s64)fname_len + (s64)extra_len;

        if (!is_safe_zip_relpath(relp, fname_len)) {
            fs_log(sd, "VALIDATE_TRAVERSAL path=%s", relp);
            ok = false;
            break;
        }
        if ((s64)fsize > file_size - off) {
            fs_log(sd, "VALIDATE_TRUNC_DATA path=%s need=%u avail=%lld",
                   relp, fsize, (long long)(file_size - off));
            ok = false;
            break;
        }

        uint32_t running_crc = 0;
        s64 rem = (s64)fsize;
        while (rem > 0) {
            size_t chunk = sizeof(s_copy_buf);
            if ((s64)chunk > rem) chunk = (size_t)rem;
            if (!read_exact(&in_f, off, file_size, s_copy_buf, chunk)) {
                ok = false;
                break;
            }
            running_crc = crc_run(running_crc, s_copy_buf, chunk);
            off += (s64)chunk;
            rem -= (s64)chunk;
        }
        if (!ok || running_crc != exp_crc) {
            fs_log(sd, "VALIDATE_CRC_FAIL entry=%s expected=%08x got=%08x",
                   relp, exp_crc, running_crc);
            ok = false;
            break;
        }
        local_hash = fold_entry_meta(
            local_hash, (uint32_t)lhdr_off, flags, method, exp_crc, comp_sz, fsize,
            relp, fname_len);
        local_entries++;
    }

    // Verify Central Directory entries & EOCD consistency (non-empty, exact EOF, LFH↔CDH match).
    if (ok) {
        s64 cd_start_off = off;
        uint32_t cd_entries = 0;
        uint32_t cd_hash = 0;
        bool saw_eocd = false;
        while (off + 4 <= file_size) {
            uint8_t sig[4];
            if (!read_exact(&in_f, off, file_size, sig, 4)) {
                ok = false;
                break;
            }
            if (sig[0] == 'P' && sig[1] == 'K' && sig[2] == 0x01 && sig[3] == 0x02) {
                uint8_t cdh[46];
                if (!read_exact(&in_f, off, file_size, cdh, 46)) {
                    ok = false;
                    break;
                }
                uint16_t cd_flags    = read_u16_le(cdh + 8);
                uint16_t cd_method   = read_u16_le(cdh + 10);
                uint32_t cd_crc      = read_u32_le(cdh + 16);
                uint32_t cd_comp_sz  = read_u32_le(cdh + 20);
                uint32_t cd_fsize    = read_u32_le(cdh + 24);
                uint16_t nlen        = read_u16_le(cdh + 28);
                uint16_t xlen        = read_u16_le(cdh + 30);
                uint16_t clen        = read_u16_le(cdh + 32);
                uint32_t cd_lhdr_off = read_u32_le(cdh + 42);
                s64 step = 46 + (s64)nlen + (s64)xlen + (s64)clen;
                if (nlen == 0 || nlen >= FS_MAX_PATH - 1 || step > file_size - off) {
                    ok = false;
                    break;
                }
                char cd_name[FS_MAX_PATH];
                if (!read_exact(&in_f, off + 46, file_size, cd_name, nlen)) {
                    ok = false;
                    break;
                }
                cd_hash = fold_entry_meta(
                    cd_hash, cd_lhdr_off, cd_flags, cd_method, cd_crc, cd_comp_sz, cd_fsize,
                    cd_name, nlen);
                off += step;
                cd_entries++;
                continue;
            }
            if (sig[0] == 'P' && sig[1] == 'K' && sig[2] == 0x05 && sig[3] == 0x06) {
                uint8_t eocd[22];
                if (!read_exact(&in_f, off, file_size, eocd, 22)) {
                    ok = false;
                    break;
                }
                uint16_t disk_num      = read_u16_le(eocd + 4);
                uint16_t cd_disk       = read_u16_le(eocd + 6);
                uint16_t disk_entries  = read_u16_le(eocd + 8);
                uint16_t total_entries = read_u16_le(eocd + 10);
                uint32_t cd_size       = read_u32_le(eocd + 12);
                uint32_t cd_offset     = read_u32_le(eocd + 16);
                uint16_t comment_len   = read_u16_le(eocd + 20);
                if (disk_num != 0 || cd_disk != 0 ||
                    disk_entries != local_entries || total_entries != local_entries ||
                    cd_offset != (uint32_t)cd_start_off ||
                    cd_size != (uint32_t)(off - cd_start_off) ||
                    22 + (s64)comment_len != file_size - off) {
                    ok = false;
                    break;
                }
                saw_eocd = true;
                break;
            }
            ok = false;
            break;
        }
        if (local_entries == 0 || !saw_eocd || cd_entries != local_entries ||
            cd_hash != local_hash) {
            fs_log(sd, "VALIDATE_CD_FAIL eocd=%d local=%u cd=%u",
                   (int)saw_eocd, local_entries, cd_entries);
            ok = false;
        }
    }

    fsFileClose(&in_f);
    return ok;
}

// ── Create full parent directory chain ────────────────────────────────────────

static void ensure_parents(FsFileSystem* fs, const char* dest) {
    char tmp[FS_MAX_PATH];
    snprintf(tmp, sizeof(tmp), "%s", dest);
    for (char* p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = '\0'; fsFsCreateDirectory(fs, tmp); *p = '/'; }
    }
}

// ── Public: unpack_save ───────────────────────────────────────────────────────

bool unpack_save(FsFileSystem* sd, const char* packed_path,
                 FsFileSystem* save_fs, u64* save_data_size_out) {
    crc_init();
    FsFile in_f;
    if (R_FAILED(fsFsOpenFile(sd, packed_path, FsOpenMode_Read, &in_f))) {
        fs_log(sd, "UNPACK_OPEN_FAIL path=%s", packed_path);
        return false;
    }
    if (save_data_size_out) *save_data_size_out = 0;

    s64 off = 0;
    bool ok = true;

    while (ok) {
        uint8_t sig[4]; uint64_t nr = 0;
        if (R_FAILED(fsFileRead(&in_f, off, sig, 4, FsReadOption_None, &nr)) || nr != 4)
            { ok = false; break; }
        if (sig[0] == 'P' && sig[1] == 'K') {
            if ((sig[2]==0x01 && sig[3]==0x02) || (sig[2]==0x05 && sig[3]==0x06))
                break;  // Central Directory or EOCD — done
        }
        if (!(sig[0]=='P' && sig[1]=='K' && sig[2]==0x03 && sig[3]==0x04)) {
            fs_log(sd, "UNPACK_SIG_FAIL path=%s off=%lld sig=%02x%02x%02x%02x",
                   packed_path, (long long)off, sig[0], sig[1], sig[2], sig[3]);
            ok = false; break;
        }

        uint8_t hdr[30]; nr = 0;
        if (R_FAILED(fsFileRead(&in_f, off, hdr, 30, FsReadOption_None, &nr)) || nr != 30)
            { ok = false; break; }
        uint16_t flags     = read_u16_le(hdr + 6);
        uint16_t method    = read_u16_le(hdr + 8);
        uint32_t exp_crc   = read_u32_le(hdr + 14);
        uint32_t comp_sz   = read_u32_le(hdr + 18);
        uint32_t fsize     = read_u32_le(hdr + 22);
        uint16_t fname_len = read_u16_le(hdr + 26);
        uint16_t extra_len = read_u16_le(hdr + 28);
        off += 30;

        if ((flags & ~0x0800u) != 0 || method != 0 || comp_sz != fsize ||
            fsize == 0xFFFFFFFFu) {
            fs_log(sd, "UNPACK_METHOD_FAIL method=%u flags=%04x off=%lld",
                   method, flags, (long long)off);
            ok = false; break;
        }
        if (fname_len == 0 || fname_len >= FS_MAX_PATH - 1) { ok = false; break; }

        char relp[FS_MAX_PATH]; nr = 0;
        if (R_FAILED(fsFileRead(&in_f, off, relp, fname_len, FsReadOption_None, &nr))
                || nr != fname_len) { ok = false; break; }
        relp[fname_len] = '\0';
        off += fname_len + extra_len;

        if (!is_safe_zip_relpath(relp, fname_len)) {
            fs_log(sd, "UNPACK_TRAVERSAL path=%s", relp);
            ok = false; break;
        }

        char dest[FS_MAX_PATH];
        snprintf(dest, sizeof(dest), "/%s", relp);
        ensure_parents(save_fs, dest);
        fsFsDeleteFile(save_fs, dest);

        Result crc = fsFsCreateFile(save_fs, dest, (s64)fsize, 0);
        if (R_FAILED(crc)) {
            fs_log(sd, "UNPACK_CREATE_FAIL dest=%s sz=%u rc=%08x",
                   dest, fsize, (unsigned)crc);
            off += (s64)fsize;
            ok = false; break;
        }

        uint32_t running_crc = 0;
        if (fsize > 0) {
            FsFile dst_f;
            if (R_FAILED(fsFsOpenFile(save_fs, dest, FsOpenMode_Write, &dst_f))) {
                fs_log(sd, "UNPACK_DSTOPEN_FAIL dest=%s", dest);
                off += (s64)fsize;
                ok = false; break;
            }
            s64 rem = (s64)fsize, dst_off = 0, next_commit = 8 * 1024 * 1024;
            bool dst_open = true;
            while (rem > 0 && ok) {
                u64 chunk = sizeof(s_copy_buf);
                if ((s64)chunk > rem) chunk = (u64)rem;
                nr = 0;
                if (R_FAILED(fsFileRead(&in_f, off, s_copy_buf, chunk,
                        FsReadOption_None, &nr)) || nr == 0) {
                    fs_log(sd, "UNPACK_READ_FAIL off=%lld rem=%lld",
                           (long long)off, (long long)rem);
                    ok = false; break;
                }
                running_crc = crc_run(running_crc, s_copy_buf, (size_t)nr);
                if (R_FAILED(fsFileWrite(&dst_f, dst_off, s_copy_buf, nr,
                        FsWriteOption_None))) {
                    fs_log(sd, "UNPACK_WRITE_FAIL dest=%s dst_off=%lld",
                           dest, (long long)dst_off);
                    ok = false; break;
                }
                off     += (s64)nr;
                dst_off += (s64)nr;
                rem     -= (s64)nr;
                if (dst_off >= next_commit) {
                    fsFileClose(&dst_f); dst_open = false;
                    if (R_FAILED(fsFsCommit(save_fs))) {
                        fs_log(sd, "UNPACK_FLUSH_COMMIT_FAIL dest=%s dst_off=%lld",
                               dest, (long long)dst_off);
                        ok = false; break;
                    }
                    if (R_FAILED(fsFsOpenFile(save_fs, dest, FsOpenMode_Write, &dst_f))) {
                        fs_log(sd, "UNPACK_RECOMMIT_FAIL dest=%s dst_off=%lld",
                               dest, (long long)dst_off);
                        ok = false; break;
                    }
                    dst_open = true;
                    next_commit = dst_off + (8 * 1024 * 1024);
                }
            }
            if (dst_open) fsFileClose(&dst_f);
        }

        if (ok && running_crc != exp_crc) {
            fsFsDeleteFile(save_fs, dest);  // remove corrupt write before aborting
            fs_log(sd, "UNPACK_CRC_FAIL dest=%s expected=%08x got=%08x",
                   dest, exp_crc, running_crc);
            ok = false;
        }
        if (ok && R_FAILED(fsFsCommit(save_fs))) {
            fs_log(sd, "UNPACK_COMMIT_FAIL dest=%s", dest);
            ok = false;
        }
    }

    // Read save_data_size from 8-byte EOCD comment (last 30 bytes of the ZIP).
    if (ok && save_data_size_out) {
        s64 file_size = 0;
        if (R_SUCCEEDED(fsFileGetSize(&in_f, &file_size)) && file_size >= 30) {
            uint8_t eocd[30]; uint64_t enr = 0;
            if (R_SUCCEEDED(fsFileRead(&in_f, file_size - 30, eocd, 30,
                                       FsReadOption_None, &enr))
                    && enr == 30
                    && eocd[0] == 'P' && eocd[1] == 'K'
                    && eocd[2] == 0x05 && eocd[3] == 0x06) {
                u64 sds = 0;
                for (int i = 0; i < 8; i++) sds |= (u64)eocd[22 + i] << (8 * i);
                *save_data_size_out = sds;
            }
        }
    }

    fsFileClose(&in_f);
    return ok;
}

// ── Public: zip_fingerprint ───────────────────────────────────────────────────
// Computes the same fingerprint as pack_save's fp_out by reading the Central
// Directory. Consistent across devices: same save state → same fingerprint.

bool zip_fingerprint(FsFileSystem* sd, const char* path, u32* fp_out) {
    crc_init();
    FsFile f;
    if (R_FAILED(fsFsOpenFile(sd, path, FsOpenMode_Read, &f))) return false;

    s64 file_size = 0;
    if (R_FAILED(fsFileGetSize(&f, &file_size)) || file_size < 30)
        { fsFileClose(&f); return false; }

    uint8_t eocd[30]; uint64_t nr = 0;
    if (R_FAILED(fsFileRead(&f, file_size - 30, eocd, 30, FsReadOption_None, &nr))
            || nr != 30 || eocd[0] != 'P' || eocd[1] != 'K'
            || eocd[2] != 0x05 || eocd[3] != 0x06)
        { fsFileClose(&f); return false; }

    s64 cd_off = (s64)read_u32_le(eocd + 16);
    uint32_t fp = 0;

    while (true) {
        uint8_t cdh[46]; nr = 0;
        if (R_FAILED(fsFileRead(&f, cd_off, cdh, 46, FsReadOption_None, &nr)) || nr != 46
                || cdh[0] != 'P' || cdh[1] != 'K' || cdh[2] != 0x01 || cdh[3] != 0x02)
            break;
        uint32_t file_crc = read_u32_le(cdh + 16);
        uint32_t file_sz  = read_u32_le(cdh + 20);
        uint16_t nlen     = read_u16_le(cdh + 28);
        uint16_t xlen     = read_u16_le(cdh + 30);
        uint16_t clen     = read_u16_le(cdh + 32);
        cd_off += 46;

        if (nlen > 0 && nlen < FS_MAX_PATH) {
            char name[FS_MAX_PATH]; nr = 0;
            if (R_FAILED(fsFileRead(&f, cd_off, name, nlen, FsReadOption_None, &nr))
                    || nr != nlen) break;
            fp = crc_run(fp, name, nlen);
        }
        fp = crc_run(fp, &file_sz,  sizeof(uint32_t));
        fp = crc_run(fp, &file_crc, sizeof(uint32_t));
        cd_off += nlen + xlen + clen;
    }

    fsFileClose(&f);
    *fp_out = fp;
    return true;
}
