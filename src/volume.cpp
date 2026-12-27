#include "volume.h"
#include "common.h"
#include <algorithm>
#include <mmdeviceapi.h>
#include <endpointvolume.h>

bool changeVolume(float by, float& level, bool& muted) {
    // Asked for anew each time: headphones come and go.
    Com<IMMDeviceEnumerator> all;
    Com<IMMDevice> device;
    Com<IAudioEndpointVolume> v;
    BOOL quiet = FALSE;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), all.pv())) ||
        FAILED(all->GetDefaultAudioEndpoint(eRender, eConsole, device.put())) ||
        FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, v.pv())) || FAILED(v->GetMasterVolumeLevelScalar(&level))) return false;
    level = std::clamp(level + by, 0.f, 1.f);
    v->SetMasterVolumeLevelScalar(level, nullptr);
    if (by > 0) v->SetMute(FALSE, nullptr);
    v->GetMute(&quiet);
    muted = quiet;
    return true;
}
