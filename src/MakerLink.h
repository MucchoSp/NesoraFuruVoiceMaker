// SPDX-License-Identifier: MIT
// MakerLink v1. Keep in sync in VoiceMaker and ProsodyMaker.
#pragma once
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

// One publisher per editor per directory. Only the publisher keeps a mapping
// open between polls, so a crash or a closed window cannot leave a stale draft.
class MakerLink {
public:
    enum class Side { Voice, Prosody };
    enum class State { Off, Waiting, Connected, Busy, Error };
    explicit MakerLink(Side side) : side_(side) {}
    const std::string& Peer() const { return peer_; }
    State Exchange(const std::filesystem::path& folder, const std::string& payload) {
        peer_.clear();
#ifdef _WIN32
        if (folder != folder_ || folder.empty()) {
            publisher_.reset();
            folder_.clear();
            if (folder.empty()) return State::Off;
            // File identity also handles case differences and junctions.
            HANDLE dir = CreateFileW(folder.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (dir == INVALID_HANDLE_VALUE) return State::Error;
            BY_HANDLE_FILE_INFORMATION id{};
            const bool ok = GetFileInformationByHandle(dir, &id);
            CloseHandle(dir);
            if (!ok || !(id.nFileIndexHigh || id.nFileIndexLow)) return State::Error;
            key_ = L"Local\\NesoraFuru.MakerLink.1." + std::to_wstring(id.dwVolumeSerialNumber) +
                   L"." + std::to_wstring(id.nFileIndexHigh) + L"." + std::to_wstring(id.nFileIndexLow);
            folder_ = folder;
        }
        if (payload.empty() || payload.size() > capacity - sizeof(DWORD)) {
            publisher_.reset();
            return State::Error;
        }
        Handle mutex(CreateMutexW(nullptr, FALSE, (key_ + L".mutex").c_str()), CloseHandle);
        if (!mutex) return State::Error;
        const DWORD wait = WaitForSingleObject(mutex.get(), 25);
        if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) return State::Error;
        std::unique_ptr<void, decltype(&ReleaseMutex)> unlock(mutex.get(), ReleaseMutex);
        const auto voice = key_ + L".voice", rules = key_ + L".rules";
        if (!publisher_) {
            HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, capacity,
                                          (side_ == Side::Voice ? voice : rules).c_str());
            if (!h) return State::Error;
            if (GetLastError() == ERROR_ALREADY_EXISTS) {
                CloseHandle(h);
                return State::Busy;
            }
            publisher_.reset(h);
        }
        View out(MapViewOfFile(publisher_.get(), FILE_MAP_WRITE, 0, 0, capacity), UnmapViewOfFile);
        if (!out) { publisher_.reset(); return State::Error; }
        auto* dst = static_cast<DWORD*>(out.get());
        *dst = 0;
        std::memcpy(dst + 1, payload.data(), payload.size());
        *dst = static_cast<DWORD>(payload.size());

        Handle other(OpenFileMappingW(FILE_MAP_READ, FALSE, (side_ == Side::Voice ? rules : voice).c_str()), CloseHandle);
        if (!other) return State::Waiting;
        View in(MapViewOfFile(other.get(), FILE_MAP_READ, 0, 0, capacity), UnmapViewOfFile);
        if (!in) return State::Error;
        const auto* src = static_cast<const DWORD*>(in.get());
        const DWORD length = *src;
        if (!length || length > capacity - sizeof(DWORD)) return State::Error;
        peer_.assign(reinterpret_cast<const char*>(src + 1), length);
        return State::Connected;
#else
        return State::Off;
#endif
    }

private:
    Side side_;
    std::string peer_;
#ifdef _WIN32
    static constexpr DWORD capacity = 1024 * 1024;
    using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
    using View = std::unique_ptr<void, decltype(&UnmapViewOfFile)>;
    Handle publisher_{nullptr, CloseHandle};
    std::filesystem::path folder_;
    std::wstring key_;
#endif
};
#if defined(__WXMSW__) || defined(__WXGTK__) || defined(__WXOSX__)
#include <wx/checkbox.h>
inline void ShowLinkState(wxCheckBox* box, MakerLink::State state) {
    using State = MakerLink::State;
    const wxString label = state == State::Connected ? wxS("制作器と連携（接続中）") :
                           state == State::Waiting ? wxS("制作器と連携（待機中）") :
                           state == State::Busy ? wxS("制作器と連携（他の窓で使用中）") :
                           state == State::Error ? wxS("制作器と連携（接続失敗）") :
                           wxS("制作器と連携");
    if (box->GetLabel() != label) box->SetLabel(label);
}
#endif
