// The user's own lighting, kept on disk, and the painting of status looks over it. Writes to the keypad
// only what it can later recognise as its own, so the user's lighting is never taken for a status colour.
#pragma once
#include <array>
#include <filesystem>
#include <optional>
#include <vector>

#include "core/files.h"
#include "core/looks.h"
#include "core/port.h"

namespace tl {

struct Saved {
    bool painted;  // a status colour may still be on the keypad
    std::array<Record, kLeds> originals;
    std::array<std::vector<Record>, kLeds> written;  // everything written since the last restore
};

// What looks.json is: it exists from the first paint on, so it also tells a fresh install from a lost state.
enum class LooksFile { Missing, Good, Damaged };

class LightingStore {
public:
    explicit LightingStore(std::filesystem::path folder);

    // Nothing if there is no file. Takes over the file of 0.1.0, so may write. Throws FileError, or Damaged
    // with the path of the damaged file as its what().
    std::optional<Saved> load();
    void save(const Saved &saved);
    // Every look ever written, the defaults included. A damaged file gives the defaults alone.
    std::vector<Look> everWritten();
    void remember(Look look);
    void remember(const std::vector<Look> &looks);  // in one write
    LooksFile looksFile();
    // Throws FileError while a readable file of 0.1.0 is still there.
    void requireOldFileGone();
    std::filesystem::path location() const;
    std::filesystem::path looksPath() const;

private:
    std::filesystem::path folder_;
};

class KeypadLights {
public:
    explicit KeypadLights(LightingStore &store);

    // The looks now configured: a key showing one is not trusted when the saved lighting is damaged.
    void setConfiguredLooks(std::vector<Look> looks);
    // True also if the file cannot be read or has gone missing, since a restore may still be owed.
    // May write files.
    bool painted();
    // Nothing restores the user's own lighting. A sweeping look is not for here: see prepare() and step().
    // Overrides, including a single lit key at idle, are saved in the same write as the other lights.
    using Overrides = std::array<std::optional<Look>, kLeds>;
    void apply(LedPort &port, std::optional<Look> look, const Overrides &overrides = {});

    // Makes ready for step(): puts on disk that the keypad is painted and every record that these looks can
    // make of any light, and writes nothing to the keypad. Throws as apply() does.
    void prepare(LedPort &port, const std::vector<Look> &looks);
    // Gives one light one of the looks that were prepared. False if the light holds what someone else set, which
    // is left alone. Reads no file. Throws std::logic_error unless prepared, and PortError; after any throw,
    // prepare() is needed again.
    bool step(LedPort &port, int led, Look look);
    bool prepared() const { return prepared_.has_value(); }
    // Whether every light still holds that prepared look, or what someone else set. Reads no file.
    bool holds(LedPort &port, Look look);

private:
    // What the lights were found to hold, and what may be done with them.
    struct Found {
        std::array<Record, kLeds> current;
        Saved state;
        bool painted;
    };
    // Nothing if there is nothing to do: nothing to paint and nothing painted.
    std::optional<Found> find(LedPort &port, bool painting);
    void record(const Saved &state, bool painted, bool added, std::vector<Look> looks);

    LightingStore &store_;
    std::vector<Look> configured_;
    std::optional<Saved> prepared_;  // the state on disk, while it can be trusted without reading it
};

}  // namespace tl
