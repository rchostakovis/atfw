#include "fwcommon/ProgramCheck.h"

#include <windows.h>

#include <bcrypt.h>
#include <winioctl.h>

#include <cstring>
#include <memory>
#include <vector>

#pragma comment(lib, "Bcrypt.lib")

namespace fw {

namespace {

struct HandleCloser {
    void operator()(HANDLE h) const noexcept {
        if (h != nullptr && h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
        }
    }
};
using FileHandle = std::unique_ptr<void, HandleCloser>;

FileHandle OpenShared(const std::wstring& path, DWORD access) {
    HANDLE h = CreateFileW(path.c_str(), access,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    return FileHandle(h == INVALID_HANDLE_VALUE ? nullptr : h);
}

std::int64_t AsInt(const LARGE_INTEGER& v) { return v.QuadPart; }

}  // namespace

std::optional<std::wstring> Sha256File(const std::wstring& path) {
    const FileHandle file = OpenShared(path, GENERIC_READ);
    if (!file) {
        return std::nullopt;
    }

    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        return std::nullopt;
    }
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0;

    std::vector<std::uint8_t> buffer(1 << 20);
    while (ok) {
        DWORD read = 0;
        if (!ReadFile(file.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &read,
                      nullptr)) {
            ok = false;
            break;
        }
        if (read == 0) {
            break;
        }
        ok = BCryptHashData(hash, buffer.data(), read, 0) == 0;
    }

    std::uint8_t digest[32] = {};
    ok = ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0;
    if (hash != nullptr) {
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) {
        return std::nullopt;
    }

    static constexpr wchar_t kHex[] = L"0123456789abcdef";
    std::wstring text;
    text.reserve(64);
    for (std::uint8_t b : digest) {
        text += kHex[b >> 4];
        text += kHex[b & 0xF];
    }
    return text;
}

FileStamp ReadFileStamp(const std::wstring& path) {
    FileStamp stamp;
    const FileHandle file = OpenShared(path, FILE_READ_ATTRIBUTES);
    if (!file) {
        return stamp;
    }
    stamp.exists = true;

    FILE_ID_INFO id{};
    if (GetFileInformationByHandleEx(file.get(), FileIdInfo, &id, sizeof(id))) {
        stamp.volume = id.VolumeSerialNumber;
        std::memcpy(stamp.fileId.data(), id.FileId.Identifier, stamp.fileId.size());
    }
    FILE_BASIC_INFO basic{};
    if (GetFileInformationByHandleEx(file.get(), FileBasicInfo, &basic, sizeof(basic))) {
        stamp.lastWrite = AsInt(basic.LastWriteTime);
        stamp.change = AsInt(basic.ChangeTime);
    }
    FILE_STANDARD_INFO standard{};
    if (GetFileInformationByHandleEx(file.get(), FileStandardInfo, &standard, sizeof(standard))) {
        stamp.size = AsInt(standard.EndOfFile);
    }

    // USN da última alteração (registro V2 do diário). Falha (volume sem diário): fica 0.
    READ_FILE_USN_DATA request{};
    request.MinMajorVersion = 2;
    request.MaxMajorVersion = 2;
    alignas(8) std::uint8_t record[sizeof(USN_RECORD_V2) + MAX_PATH * sizeof(wchar_t)] = {};
    DWORD returned = 0;
    if (DeviceIoControl(file.get(), FSCTL_READ_FILE_USN_DATA, &request, sizeof(request), record,
                        sizeof(record), &returned, nullptr) &&
        returned >= sizeof(USN_RECORD_V2)) {
        const auto* v2 = reinterpret_cast<const USN_RECORD_V2*>(record);
        if (v2->MajorVersion == 2) {
            stamp.usn = v2->Usn;
        }
    }
    return stamp;
}

std::vector<ProgramFix> PlanProgramFixes(const std::vector<Rule>& rules, const CurrentHash& current) {
    std::vector<ProgramFix> fixes;
    for (const Rule& rule : rules) {
        std::vector<const Program*> changed;
        for (const Program& p : rule.programs) {
            if (p.kind != ProgramKind::Path) {
                continue;
            }
            const std::optional<std::wstring> now = current(p.path);
            if (p.sha256.empty()) {
                if (now) {
                    fixes.push_back({ProgramFix::Action::RecordHash, rule.id, rule.name, p.path, *now});
                }
            } else if (!now || *now != p.sha256) {
                changed.push_back(&p);
            }
        }
        if (changed.empty()) {
            continue;
        }
        if (rule.builtin) {
            if (rule.enabled) {
                fixes.push_back({ProgramFix::Action::DisableRule, rule.id, rule.name,
                                 changed.front()->path, {}});
            }
        } else if (changed.size() == rule.programs.size()) {
            fixes.push_back(
                {ProgramFix::Action::DeleteRule, rule.id, rule.name, changed.front()->path, {}});
        } else {
            for (const Program* p : changed) {
                fixes.push_back(
                    {ProgramFix::Action::RemoveProgram, rule.id, rule.name, p->path, {}});
            }
        }
    }
    return fixes;
}

}  // namespace fw
