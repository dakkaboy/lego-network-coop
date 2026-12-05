const std = @import("std");
const s = @import("constructor_query_state.zig");
const t = s.t;
const BoundReader = struct {
    binding: *const s.Binding,

    pub fn word(self: BoundReader, pointer: usize, out: *u32) bool {
        return s.word(self.binding, pointer, out);
    }

    pub fn address(_: BoundReader, pointer: usize) usize {
        return s.address(pointer);
    }
};
fn chain(binding: *const s.Binding, value: *t.Collider) u32 {
    const reason = @import("actor_collider_links.zig").resolve(BoundReader{ .binding = binding }, value);
    if (reason != t.CCI_NONE) return reason;
    if (!s.bindingLive(binding)) return t.CCI_CANCELLED;
    value.actor_local_generation = s.api.entities_observed_generation(value.actor_local);
    if (value.actor_local_generation == 0) return t.CCI_UNOBSERVED_ACTOR;
    if (!s.bindingLive(binding) or s.api.entities_allocation_live(value.actor_local, value.actor_local_generation) == 0) return t.CCI_ALLOCATION_NOT_LIVE;
    if (!s.word(binding, value.actor_local + 8, &value.actor_model_local)) return t.CCI_UNREADABLE;
    if (value.actor_model_local != value.api_local) return t.CCI_API_MISMATCH;
    if (!s.span(binding, value.actor_local + 0xdc0, 2)) return t.CCI_UNREADABLE;
    value.actor_character = s.win.load(u16, value.actor_local + 0xdc0);
    if (s.api.entities_observed_identity(value.actor_local, &value.actor_network_slot, &value.actor_network_generation) == 0 or value.actor_network_generation == 0 or value.actor_network_slot >= @import("protocol.zig").SYNC_MAX_ACTORS) return t.CCI_UNMAPPED;
    return if (s.bindingLive(binding)) t.CCI_NONE else t.CCI_CANCELLED;
}
pub fn capture(binding: *const s.Binding, record: *t.Record) void {
    const value = &record.collider_identity;
    value.* = std.mem.zeroes(t.Collider);
    value.actor_network_slot = 0xffffffff;
    value.clock_before = s.clock();
    value.sample_release_serial = binding.lease.serial;
    if (record.native_eax & 255 == 0 or record.valid_mask & t.CQ_DESCRIPTOR == 0) {
        value.reason = t.CCI_NOT_ACCEPTED;
        return;
    }
    value.valid_mask = 1;
    value.descriptor_local = record.selected_descriptor_local;
    value.reason = chain(binding, value);
    if (value.reason != 0) return;
    if (record.selected_descriptor_raw[0] != 0xc69eac or record.selected_descriptor_raw[6] & 255 != 1 or record.selected_descriptor_raw[12] != value.wrapper_local) {
        value.reason = t.CCI_CHANGED;
        return;
    }
    value.allocation_live_before = 1;
    value.valid_mask |= 64;
    var again = std.mem.zeroes(t.Collider);
    again.descriptor_local = value.descriptor_local;
    again.valid_mask = 1;
    const reason = chain(binding, &again);
    value.clock_after = s.clock();
    if (reason != 0) {
        value.reason = reason;
        return;
    }
    const first = std.mem.asBytes(value);
    const second = std.mem.asBytes(&again);
    const start = @offsetOf(t.Collider, "descriptor_local");
    if (!std.mem.eql(u8, first[start..][0 .. 13 * 4], second[start..][0 .. 13 * 4]) or value.clock_before != value.clock_after or record.clock_before != value.clock_before) {
        value.reason = t.CCI_CHANGED;
        return;
    }
    if (!s.bindingLive(binding) or s.api.entities_allocation_live(value.actor_local, value.actor_local_generation) == 0 or s.api.entities_observed_generation(value.actor_local) != value.actor_local_generation) {
        value.reason = t.CCI_ALLOCATION_NOT_LIVE;
        return;
    }
    value.allocation_live_after = 1;
    value.association_kind = 1;
    value.valid_mask = 0x1ff;
    value.status = 1;
}
