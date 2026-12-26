// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi/win_output.h"

#include "core/files.h"
#include "midi/win_input.h"

#include <windows.h>
#include <mmsystem.h>

namespace synth {

void WinMidiOutput::Closer::operator()(HMIDIOUT__* h) const {
    // No reset: that would send a note-off for every key, and switch lights on or off that nobody asked for.
    midiOutClose(h);
}

HMIDIOUT__* WinMidiOutput::find(const std::string& device) {
    if (const auto it = open_.find(device); it != open_.end()) return it->second.get();
    HMIDIOUT handle = nullptr;
    const std::string wanted = outputNameFor(device);
    for (UINT i = 0; i < midiOutGetNumDevs() && !handle; ++i) {
        MIDIOUTCAPSW caps{};
        if (midiOutGetDevCapsW(i, &caps, sizeof caps) != MMSYSERR_NOERROR || narrow(caps.szPname) != wanted) continue;
        if (midiOutOpen(&handle, i, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) handle = nullptr;
    }
    return open_.emplace(device, handle).first->second.get();
}

void WinMidiOutput::send(const std::string& device, const MidiEvent& e) {
    if (HMIDIOUT const out = find(device)) midiOutShortMsg(out, static_cast<DWORD>(e.status | (e.data1 << 8) | (e.data2 << 16)));
}

void WinMidiOutput::send(const std::string& device, const std::vector<uint8_t>& sysEx) {
    HMIDIOUT const out = find(device);
    if (!out || sysEx.empty()) return;
    std::vector<uint8_t> bytes = sysEx;  // Windows asks for memory that it could write to
    MIDIHDR header{};
    header.lpData = reinterpret_cast<LPSTR>(bytes.data());
    header.dwBufferLength = header.dwBytesRecorded = static_cast<DWORD>(bytes.size());
    if (midiOutPrepareHeader(out, &header, sizeof header) != MMSYSERR_NOERROR) return;
    // Start messages are a few bytes long, so this takes a few milliseconds. The memory must stay until it is sent.
    if (midiOutLongMsg(out, &header, sizeof header) == MMSYSERR_NOERROR)
        for (int i = 0; i < 200 && !(static_cast<volatile DWORD&>(header.dwFlags) & MHDR_DONE); ++i) Sleep(1);
    if (!(header.dwFlags & MHDR_DONE)) midiOutReset(out);  // it hangs; this makes the driver let go of the memory
    midiOutUnprepareHeader(out, &header, sizeof header);
}

}  // namespace synth
