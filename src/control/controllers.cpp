// SPDX-License-Identifier: GPL-3.0-or-later
#include "control/controllers.h"

namespace synth {

void Controllers::use(const std::vector<std::string>& devices, const MapChoices& choices) {
    if (devices == devices_ && choices == choices_) return;
    devices_ = devices;
    choices_ = choices;
    apply();
}

void Controllers::apply() {
    std::map<std::string, ControlMap> next;
    for (const std::string& device : devices_) {
        const auto choice = choices_.find(device);
        if (choice != choices_.end() && choice->second == kNoMap) continue;
        // A chosen map that was deleted since counts as no choice.
        const MapStore::Entry* entry = choice == choices_.end() ? nullptr : store_.find(choice->second);
        if (!entry) entry = store_.forPort(device);
        if (entry) next[device] = entry->map;
    }
    inUse_ = std::move(next);
    mapper_.use(inUse_);
}

const ControlMap* Controllers::mapOf(const std::string& device) const {
    const auto it = inUse_.find(device);
    return it == inUse_.end() ? nullptr : &it->second;
}

std::string Controllers::controlsFor(const std::string& target) const {
    std::string out;
    for (const auto& [device, map] : inUse_) {
        for (const std::string& id : {target, ControlTargets::forSlot(target)}) {
            const std::string names = id.empty() ? std::string{} : map.controlsFor(id);
            if (!names.empty()) out += (out.empty() ? "" : ", ") + names;
        }
    }
    return out;
}

std::optional<std::string> Controllers::assign(const HeardControl& heard, const std::string& target, MapChoices& choices) {
    const auto it = inUse_.find(heard.port);
    ControlMap map;
    if (it != inUse_.end()) {
        map = it->second;
    } else {
        map.name = heard.port;
        map.ports = {heard.port};
        map.playsNotes = true;  // it may well be a keyboard
        if (const MapStore::Entry* old = store_.find(map.name)) map = old->map;
        choices.erase(heard.port);
    }
    map = assigned(std::move(map), heard.input, target);
    const std::string control = map.find(heard.input)->name;
    const bool saved = store_.save(map);
    choices_ = choices;
    apply();
    return saved ? std::optional(control) : std::nullopt;
}

bool Controllers::unassign(const std::string& target) {
    bool ok = true;
    const std::string slot = ControlTargets::forSlot(target);
    for (const auto& [device, map] : inUse_)
        if (!map.controlsFor(target).empty() || (!slot.empty() && !map.controlsFor(slot).empty())) ok = store_.save(unassigned(unassigned(map, target), slot)) && ok;
    apply();
    return ok;
}

bool Controllers::change(const ControlMap& map) {
    const bool ok = store_.save(map);
    apply();
    return ok;
}

bool Controllers::restore(const std::string& device) {
    const auto it = inUse_.find(device);
    const bool ok = it != inUse_.end() && store_.remove(it->second.name);
    apply();
    return ok;
}

bool Controllers::add(const ControlMap& map) {
    if (store_.find(map.name) || !store_.save(map)) return false;
    apply();
    return true;
}

void Controllers::reload() {
    store_.scan();
    apply();
}

std::vector<std::vector<uint8_t>> Controllers::startMessages(const std::string& device) const {
    const ControlMap* map = mapOf(device);
    return map ? map->start : std::vector<std::vector<uint8_t>>{};
}

}  // namespace synth
