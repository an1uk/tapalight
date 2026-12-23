#include "app/hid_port.h"

#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>

#include <algorithm>
#include <cwctype>
#include <string>
#include <vector>

namespace tl {
namespace {

constexpr wchar_t kIds[] = L"vid_8089&pid_0008";
constexpr USAGE kUsagePage = 0xFF11, kUsage = 0x0002;
constexpr unsigned kModel = 0x0058, kFirmware = 0x0903;
constexpr ULONGLONG kTimeout = 2000;  // for a whole request, however many reports it takes
static_assert(sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) == 8, "the size SetupDi expects on x64");

struct Handle {
    HANDLE value;
    explicit Handle(HANDLE h) : value(h) {}
    ~Handle() {
        if (valid()) CloseHandle(value);
    }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
};

[[noreturn]] void ioFailed(const char *what) {
    throw PortError(std::string(what) + " (Windows error " + std::to_string(GetLastError()) + ").");
}

// Whether this device is the keypad's vendor collection, asked with no access rights.
bool matches(const wchar_t *path) {
    const Handle device(CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
    PHIDP_PREPARSED_DATA data = nullptr;
    if (!device.valid() || !HidD_GetPreparsedData(device.value, &data)) return false;
    HIDP_CAPS caps{};
    const bool ok = HidP_GetCaps(data, &caps) == HIDP_STATUS_SUCCESS && caps.Usage == kUsage &&
                    caps.UsagePage == kUsagePage && caps.InputReportByteLength == sizeof(Packet) &&
                    caps.OutputReportByteLength == sizeof(Packet);
    HidD_FreePreparsedData(data);
    return ok;
}

std::vector<std::wstring> find() {
    std::vector<std::wstring> found;
    GUID guid;
    HidD_GetHidGuid(&guid);
    const HDEVINFO set = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return found;
    SP_DEVICE_INTERFACE_DATA item{};
    item.cbSize = sizeof item;
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &guid, i, &item); i++) {
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &item, nullptr, 0, &needed, nullptr);
        if (needed < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;
        std::vector<DWORD> memory(needed / sizeof(DWORD) + 1);
        auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(memory.data());
        detail->cbSize = sizeof *detail;
        if (!SetupDiGetDeviceInterfaceDetailW(set, &item, detail, needed, nullptr, nullptr)) continue;
        const wchar_t *path = detail->DevicePath;
        std::wstring lower = path;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](wchar_t c) { return std::towlower(c); });
        if (lower.find(kIds) != std::wstring::npos && matches(path)) found.emplace_back(path);
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

class HidPort : public LedPort {
public:
    // Throws PortError or Unsupported.
    explicit HidPort(const std::wstring &path)
        : done_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
          device_(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr)) {
        if (!device_.valid() || !done_.valid()) ioFailed("The keypad could not be opened");
        const auto info = request(readInfoPacket());
        if (info.size() < 4 || (info[0] | info[1] << 8) != kModel || (info[2] | info[3] << 8) != kFirmware)
            throw Unsupported("This keypad model or firmware has not been tested, so Tapalight leaves it alone.");
    }

    Record read(int led) override {
        return toRecord(request(readLedPacket(led)), "LED " + std::to_string(led));
    }

    void write(int led, const Record &record, const Record &original) override {
        request(writeLedPacket(led, record, original));
    }

    Record readKey(int key) override {
        return toRecord(request(readKeyPacket(key)), "Key " + std::to_string(key));
    }

    void writeKey(int key, const Record &record, const Record &original,
                  const std::optional<KeypadKey> &lent) override {
        request(writeKeyPacket(key, record, original, lent));
    }

private:
    static Record toRecord(const std::vector<uint8_t> &data, const std::string &what) {
        Record record;
        if (data.size() != record.size()) throw PortError(what + " gave " + std::to_string(data.size()) + " bytes.");
        std::copy(data.begin(), data.end(), record.begin());
        return record;
    }

    // Private, and only ever given what the packet builders of core/packets.h return.
    std::vector<uint8_t> request(const Packet &packet) {
        const uint8_t command = packet[6], index = packet[7];
        HidD_FlushQueue(device_.value);  // a late reply must not pass for this one
        const ULONGLONG end = GetTickCount64() + kTimeout;
        const auto left = [end] {
            const ULONGLONG now = GetTickCount64();
            return now < end ? static_cast<DWORD>(end - now) : DWORD{0};
        };
        Packet out = packet;
        if (transfer(out, true, left()) != out.size()) throw PortError("The keypad did not accept a request.");
        for (int i = 0; i < 32 && left(); i++) {  // skip unsolicited broadcasts
            Packet in{};
            const DWORD length = transfer(in, false, left());
            if (length == 0) break;
            if (length != in.size()) continue;  // a short read is never parsed
            const auto reply = parseReply(in, command, index);
            if (!reply) continue;
            if (reply->first != 0)
                throw PortError("The keypad refused a request (status " + std::to_string(reply->first) + ").");
            return reply->second;
        }
        throw PortError("The keypad did not answer.");
    }

    // The bytes moved; 0 if nothing moved in time.
    DWORD transfer(Packet &buffer, bool write, DWORD timeout) {
        OVERLAPPED overlapped{};
        overlapped.hEvent = done_.value;
        ResetEvent(done_.value);
        const DWORD size = static_cast<DWORD>(buffer.size());
        const BOOL ok = write ? WriteFile(device_.value, buffer.data(), size, nullptr, &overlapped)
                              : ReadFile(device_.value, buffer.data(), size, nullptr, &overlapped);
        if (!ok && GetLastError() != ERROR_IO_PENDING) ioFailed("Keypad I/O failed");
        const bool finished = WaitForSingleObject(done_.value, timeout) == WAIT_OBJECT_0;
        if (!finished) CancelIoEx(device_.value, &overlapped);
        // Wait for the kernel to let go of the buffer either way.
        DWORD moved = 0;
        if (!GetOverlappedResult(device_.value, &overlapped, &moved, TRUE)) {
            if (finished) ioFailed("Keypad I/O failed");
            return 0;
        }
        return moved;
    }

    Handle done_, device_;  // the device last, so that its error is the one reported
};

}  // namespace

std::unique_ptr<LedPort> openKeypad() {
    const auto paths = find();
    if (paths.empty()) throw Absent("No FiiO KB1 found.");
    if (paths.size() > 1) throw PortError("More than one FiiO KB1 found.");
    return std::make_unique<HidPort>(paths.front());
}

Keypad checkKeypad() {
    try {
        const auto paths = find();
        if (paths.empty()) return Keypad::NotFound;
        if (paths.size() > 1) return Keypad::MoreThanOne;
        const HidPort port(paths.front());  // asks for Info, and nothing else
        return Keypad::Connected;
    } catch (const Unsupported &) {
        return Keypad::Untested;
    } catch (const std::exception &) {
        return Keypad::Error;
    }
}

}  // namespace tl
