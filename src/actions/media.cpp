// Media keys. The keypad may be able to send them by itself, hence the codes; if not, Windows' own are sent.
#include <windows.h>

#include "actions/action.h"

namespace tl::media {

namespace {

constexpr const wchar_t *kGroup = L"Media";
constexpr uint8_t kMute = 8, kVolumeUp = 10, kVolumeDown = 11, kPlay = 12, kPrevious = 14, kNext = 15;

template <uint16_t VirtualKey> void send(const Call &call) { tap(call.world, {{VirtualKey}}); }

void volume(const Call &call) {
    call.right ? send<VK_VOLUME_UP>(call) : send<VK_VOLUME_DOWN>(call);
}
void tracks(const Call &call) {
    call.right ? send<VK_MEDIA_NEXT_TRACK>(call) : send<VK_MEDIA_PREV_TRACK>(call);
}

constexpr Action kActions[] = {
    {.id = "media-play", .name = L"Play or pause", .group = kGroup, .kind = Kind::Key, .media = {kPlay},
     .press = send<VK_MEDIA_PLAY_PAUSE>},
    {.id = "media-next", .name = L"Next track", .group = kGroup, .kind = Kind::Key, .media = {kNext},
     .press = send<VK_MEDIA_NEXT_TRACK>},
    {.id = "media-previous", .name = L"Previous track", .group = kGroup, .kind = Kind::Key, .media = {kPrevious},
     .press = send<VK_MEDIA_PREV_TRACK>},
    {.id = "media-mute", .name = L"Mute", .group = kGroup, .kind = Kind::Key, .media = {kMute},
     .press = send<VK_VOLUME_MUTE>},
    {.id = "volume", .name = L"Volume", .group = kGroup, .kind = Kind::Turn, .media = {kVolumeDown, kVolumeUp},
     .press = volume},
    {.id = "tracks", .name = L"Previous and next track", .group = kGroup, .kind = Kind::Turn,
     .media = {kPrevious, kNext}, .press = tracks},
};

}  // namespace

extern constinit const std::span<const Action> actions{kActions};

}  // namespace tl::media
