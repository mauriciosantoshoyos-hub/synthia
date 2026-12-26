// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>

#include <string>

namespace synth {

/// @brief Return the name that macOS shows for a device's port, or nothing when the device isn't connected.
///
/// macOS remembers devices that were taken away, and may still list them.
inline std::string macPortName(MIDIEndpointRef port) {
    SInt32 offline = 0;
    if (port == 0 || (MIDIObjectGetIntegerProperty(port, kMIDIPropertyOffline, &offline) == noErr && offline != 0)) return {};
    CFStringRef name = nullptr;
    if (MIDIObjectGetStringProperty(port, kMIDIPropertyDisplayName, &name) != noErr || !name) return {};
    std::string out(static_cast<std::size_t>(CFStringGetMaximumSizeForEncoding(CFStringGetLength(name), kCFStringEncodingUTF8)) + 1, '\0');
    const bool ok = CFStringGetCString(name, out.data(), static_cast<CFIndex>(out.size()), kCFStringEncodingUTF8);
    CFRelease(name);
    return ok ? std::string(out.c_str()) : std::string{};
}

}  // namespace synth
