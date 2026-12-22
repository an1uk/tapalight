// The user's own lighting, kept on disk, and the painting of status looks over it. Writes to the keypad
// only what it can later recognise as its own, so the user's lighting is never taken for a status colour.
#pragma once
#include <array>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <vector>

#include "core/looks.h"
#include "core/port.h"

namespace tl {

struct Saved {
    bool painted;  // a status colour may still be on the keypad
    std::array<Record, kLeds> originals;
    std::array<std::vector<Record>, kLeds> written;  // everything written since the last restore
};

// A lighting file cannot be trusted. From LightingStore, what() is that file's path.
struct Damaged : std::runtime_error {
    using std::runtime_error::runtime_error;
};
// A file could not be read or written just now.
struct FileError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class LightingStore {
public:
    explicit LightingStore(std::filesystem::path folder);

    // Nothing if there is no file. Takes over the file of 0.1.0. Throws Damaged or FileError.
    std::optional<Saved> load();
    void save(const Saved &saved);
    // Every look ever written, the defaults included. A damaged file gives the defaults alone.
    std::vector<Look> everWritten();
    void remember(Look look);
    std::filesystem::path location() const;

private:
    std::filesystem::path folder_;
};

class KeypadLights {
public:
    explicit KeypadLights(LightingStore &store);

    // The looks now configured: a key showing one is not trusted when the saved lighting is damaged.
    void setConfiguredLooks(std::vector<Look> looks);
    // True also if the file cannot be read, since a restore may still be owed.
    bool painted();
    // Nothing restores the user's own lighting.
    void apply(LedPort &port, std::optional<Look> look);

private:
    LightingStore &store_;
    std::vector<Look> configured_;
};

}  // namespace tl
