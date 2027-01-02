// SPDX-License-Identifier: GPL-3.0-or-later
#include "control/mapper.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace synth {
namespace {

/// Return the control that a message comes from, or nothing for a bend, a wheel or a release.
std::optional<ControlInput> inputOf(const MidiEvent& e) {
    if (e.isNoteOn()) return ControlInput{ControlInput::Kind::Note, e.channel() + 1, e.data1};
    // 120 and up aren't controllers but orders, such as "all notes off".
    if (e.type() == 0xB0 && e.data1 < 120) return ControlInput{ControlInput::Kind::Control, e.channel() + 1, e.data1};
    return std::nullopt;
}

/// Return the MIDI value of a color. A map without the color gets its white, or else full brightness.
int colorValue(const ControlMap& map, const std::string& name) {
    const auto it = map.colors.find(name);
    if (it != map.colors.end()) return it->second;
    const auto white = map.colors.find("white");
    return white != map.colors.end() ? white->second : 127;
}

}  // namespace

void ControlMapper::use(std::map<std::string, ControlMap> mapByPort) {
    std::vector<Device> devices;
    std::map<const Target*, std::string> ids;
    for (const auto& [port, map] : mapByPort) {
        Device d{port, map.playsNotes, map.pickup, {}};
        for (const DeviceControl& c : map.controls) {
            Bound b;
            b.input = c.input;
            b.name = c.name;
            const auto a = map.assignments.find(c.name);
            b.target = a == map.assignments.end() ? nullptr : targets_.find(a->second.target);
            if (b.target) ids[b.target] = a->second.target;
            const auto style = map.lights.find(c.light);
            b.hasLight = style != map.lights.end();
            if (b.hasLight) b.style = style->second;
            const std::string color = a != map.assignments.end() && !a->second.color.empty() ? a->second.color
                                      : b.target                                             ? b.target->color
                                                                                             : "white";
            b.color = colorValue(map, color);
            const bool own = a != map.assignments.end() && !a->second.color.empty();
            b.colorBehind = b.target && !own && !b.target->colorBehind.empty() ? colorValue(map, b.target->colorBehind) : b.color;
            b.activeColor = colorValue(map, "white");
            if (b.target || b.hasLight) d.controls.push_back(std::move(b));
        }
        devices.push_back(std::move(d));
    }
    const std::lock_guard lock(mutex_);
    // A fader keeps its place, and a light what it shows, when only something else in the map changed.
    for (Device& d : devices)
        for (const Device& old : devices_) {
            if (old.port != d.port) continue;
            for (Bound& b : d.controls)
                for (const Bound& o : old.controls) {
                    if (!(o.input == b.input)) continue;
                    b.last = o.last;
                    b.sent = o.sent;
                    if (o.target == b.target) b.wrote = o.wrote;
                }
        }
    devices_ = std::move(devices);
    ids_ = std::move(ids);
}

/// Move a target to where its fader is. With `pickup`, the fader first has to reach the value that the target
/// has, or touching it after loading a setup would make the sound jump.
void ControlMapper::moveFader(Bound& b, float x, bool pickup) {
    const float now = b.target->position();
    const float before = b.last;
    b.last = x;
    constexpr float kNear = 0.02f;
    const bool ours = b.wrote >= 0.f && std::fabs(now - b.wrote) < 0.001f;
    const bool crossed = before >= 0.f && (before - now) * (x - now) <= 0.f;
    if (pickup && !ours && !crossed && std::fabs(x - now) > kNear) {
        waiting_ = WaitingFader{b.name, b.target->name, now > x};
        return;
    }
    b.target->move(x);
    b.wrote = b.target->position();  // whole steps may end up somewhere else than asked
    waiting_.reset();
}

bool ControlMapper::handle(const MidiEvent& e, const std::string& port) {
    const std::lock_guard lock(mutex_);
    const auto input = inputOf(e);
    if (listening_ && input) {
        // A fader sends a stream of values, and a button also when it is let go. One report is enough.
        if (input->kind == ControlInput::Kind::Note || e.data2 > 0) heard_ = HeardControl{port, *input};
        return true;
    }
    const auto device = std::find_if(devices_.begin(), devices_.end(), [&](const Device& d) { return d.port == port; });
    if (device == devices_.end()) return false;
    if (!input) return !device->playsNotes;
    const auto b = std::find_if(device->controls.begin(), device->controls.end(),
                                [&](const Bound& c) { return c.target && c.input == *input; });
    if (b == device->controls.end()) return !device->playsNotes;

    const Target& t = *b->target;
    if (t.light() == Light::Dark) return true;  // such as the button of a track that isn't there
    const bool isButton = input->kind == ControlInput::Kind::Note;
    const float x = static_cast<float>(e.data2) / 127.f;
    if (!isButton && (t.kind == Target::Kind::Value || t.kind == Target::Kind::Choice)) {
        moveFader(*b, x, device->pickup && t.kind == Target::Kind::Value);
        return true;
    }
    // Some buttons send controller messages: 127 when pressed and 0 when let go.
    const bool pressed = isButton || (x >= 0.5f && b->last < 0.5f);
    b->last = x;
    if (!pressed) return true;
    if (t.onPanel) presses_.push_back(ids_[&t]);
    else t.press();
    return true;
}

void ControlMapper::listen(bool on) {
    const std::lock_guard lock(mutex_);
    if (listening_ == on) return;  // what was heard since the last call still has to be taken
    listening_ = on;
    heard_.reset();
}

std::optional<HeardControl> ControlMapper::takeHeard() {
    const std::lock_guard lock(mutex_);
    return std::exchange(heard_, std::nullopt);
}

std::vector<std::string> ControlMapper::takePresses() {
    const std::lock_guard lock(mutex_);
    return std::exchange(presses_, {});
}

std::optional<WaitingFader> ControlMapper::takeWaiting() {
    const std::lock_guard lock(mutex_);
    return std::exchange(waiting_, std::nullopt);
}

MidiEvent ControlMapper::lightEvent(const Bound& b, Light state) const {
    const LightMessage& m = b.style[static_cast<std::size_t>(state)];
    const int value = !m.useColor ? m.value : state == Light::Active ? b.activeColor : targets_.bank() ? b.colorBehind : b.color;
    const int status = (b.input.kind == ControlInput::Kind::Note ? 0x90 : 0xB0) | (m.channel - 1);
    return {static_cast<uint8_t>(status), static_cast<uint8_t>(b.input.number), static_cast<uint8_t>(value)};
}

std::vector<DeviceMessage> ControlMapper::lightChanges(std::size_t most) {
    const std::lock_guard lock(mutex_);
    std::vector<DeviceMessage> out;
    for (Device& d : devices_)
        for (Bound& b : d.controls) {
            if (!b.hasLight) continue;
            const MidiEvent e = lightEvent(b, b.target ? b.target->light() : Light::Dark);
            const int packed = e.status << 8 | e.data2;
            if (packed == b.sent) continue;
            if (out.size() == most) return out;
            b.sent = packed;
            out.push_back({d.port, e});
        }
    return out;
}

void ControlMapper::forgetLights() {
    const std::lock_guard lock(mutex_);
    for (Device& d : devices_)
        for (Bound& b : d.controls) b.sent = -1;
}

std::vector<DeviceMessage> ControlMapper::allDark() const {
    const std::lock_guard lock(mutex_);
    std::vector<DeviceMessage> out;
    for (const Device& d : devices_)
        for (const Bound& b : d.controls)
            if (b.hasLight) out.push_back({d.port, lightEvent(b, Light::Dark)});
    return out;
}

}  // namespace synth
