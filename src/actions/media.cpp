// Media keys.
#include <windows.h>

#include "actions/action.h"

namespace tl::media {

namespace {

constexpr const wchar_t *kGroup = L"Media";

template <uint16_t Left, uint16_t Right = Left> Chord key(const Binding &, bool right) {
    return {{right ? Right : Left}};
}

constexpr auto play = key<VK_MEDIA_PLAY_PAUSE>, next = key<VK_MEDIA_NEXT_TRACK>, previous = key<VK_MEDIA_PREV_TRACK>,
               mute = key<VK_VOLUME_MUTE>, volume = key<VK_VOLUME_DOWN, VK_VOLUME_UP>,
               tracks = key<VK_MEDIA_PREV_TRACK, VK_MEDIA_NEXT_TRACK>;

constexpr Action kActions[] = {
    {.id = "media-play", .name = L"Play or pause", .group = kGroup, .kind = Kind::Key, .keys = play,
     .press = sendKeys<play>},
    {.id = "media-next", .name = L"Next track", .group = kGroup, .kind = Kind::Key, .keys = next,
     .press = sendKeys<next>},
    {.id = "media-previous", .name = L"Previous track", .group = kGroup, .kind = Kind::Key, .keys = previous,
     .press = sendKeys<previous>},
    {.id = "media-mute", .name = L"Mute", .group = kGroup, .kind = Kind::Key, .keys = mute, .press = sendKeys<mute>},
    {.id = "volume", .name = L"Volume", .group = kGroup, .kind = Kind::Turn, .keys = volume,
     .press = sendKeys<volume>, .caption = L"Volume", .common = 3},
    {.id = "tracks", .name = L"Previous and next track", .group = kGroup, .kind = Kind::Turn, .keys = tracks,
     .press = sendKeys<tracks>, .caption = L"Tracks"},
};

}  // namespace

extern constinit const std::span<const Action> actions{kActions};

}  // namespace tl::media
