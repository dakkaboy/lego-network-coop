const std = @import("std");
const s = @import("sync_state.zig");
const t = @import("tick_state.zig");
const sites = @import("tick_sites.zig");
const spawn = @import("spawn_observation.zig");
const actor_state = @import("entity_state.zig");

const Request = extern struct { character: u32, position: [3]f32 };
const EnvironmentRequest = extern struct { template_key: u64, id: u32, position: [3]f32 };
comptime {
    std.debug.assert(@sizeOf(EnvironmentRequest) == 24);
}
const ProxyTick = *const fn () callconv(.c) void;

var pending: ?Request = null;
var pending_epoch: u32 = 0;
var notify: ?ProxyTick = null;
var inspect: ?ProxyTick = null;
var inspect_epoch: ?*const fn (u32, u32) callconv(.c) void = null;
var core_resolved = false;
var pending_collider: ?u64 = null;
var pending_environment: ?struct { request: EnvironmentRequest, site: u32 } = null;
var notifying = false;
pub export var clonewars_sdk_collider_debug: [6]u32 = @splat(0);
pub export var clonewars_sdk_spawn_debug: [8]u32 = @splat(0);
pub export var clonewars_sdk_environment_debug: [6]u32 = @splat(0);

pub export fn clonewars_sdk_veto_v1(identity: u64, callback: *const fn (?*anyopaque) callconv(.c) c_int, context: ?*anyopaque) callconv(.c) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    if (s.win.GetCurrentThreadId() != s.tick_thread or !s.running or !s.live()) return 0;
    return t.sdkVeto(identity, callback, context);
}

fn valid(request: Request) bool {
    if (request.character >= 600) return false;
    for (request.position) |axis| if (!std.math.isFinite(axis) or @abs(axis) > 8192) return false;
    return true;
}

pub export fn clonewars_sdk_queue_spawn(request: *const Request) callconv(.c) c_int {
    if (s.win.GetCurrentThreadId() != s.tick_thread or !s.running or !s.live() or s.core.host == 0) return 0;
    if (!valid(request.*) or pending != null) return 0;
    pending = request.*;
    pending_epoch = s.working.epoch;
    return 1;
}

pub export fn clonewars_sdk_queue_collider_v1(key: u64) callconv(.c) c_int {
    if (s.win.GetCurrentThreadId() != s.tick_thread or !s.running or !s.live() or !t.ready() or !t.host) return 0;
    if (!notifying or key == 0 or pending_collider != null) return 0;
    pending_collider = key;
    return 1;
}

pub export fn clonewars_sdk_queue_environment_v1(request: *const EnvironmentRequest) callconv(.c) c_int {
    return queueEnvironment(request, sites.SDK_ENVIRONMENT);
}

pub export fn clonewars_sdk_queue_glb_environment_v1(request: *const EnvironmentRequest) callconv(.c) c_int {
    return queueEnvironment(request, sites.SDK_GLB_ENVIRONMENT);
}

fn queueEnvironment(request: *const EnvironmentRequest, site: u32) c_int {
    if (s.win.GetCurrentThreadId() != s.tick_thread or !s.running or !s.live() or !t.ready() or !t.host) return 0;
    if (!notifying or pending_environment != null or request.template_key == 0 or request.id == 0) return 0;
    for (request.position) |axis| if (!std.math.isFinite(axis) or @abs(axis) > 8192) return 0;
    pending_environment = .{ .request = request.*, .site = site };
    return 1;
}

pub fn environmentTick() bool {
    var machine: s.Machine = undefined;
    machine.capture();
    defer machine.restore();
    if (!t.ready()) return true;
    var site: u32 = undefined;
    var fields: [6]u32 = @splat(0);
    if (t.host) {
        const command = pending_environment orelse return true;
        const request = command.request;
        site = command.site;
        pending_environment = null;
        if (!t.capacity(7, site)) return false;
        fields = .{ @truncate(request.template_key), @truncate(request.template_key >> 32), request.id, @bitCast(request.position[0]), @bitCast(request.position[1]), @bitCast(request.position[2]) };
    } else {
        const first = t.firstExpected() orelse return true;
        if (first.site != sites.SDK_ENVIRONMENT and first.site != sites.SDK_GLB_ENVIRONMENT) return true;
        site = first.site;
    }
    for (&fields, 0..) |*field, index| field.* = t.decision(site + @as(u32, @intCast(index)), field.*);
    if (!t.ready()) return false;
    const result_site = site + 6;
    if (!t.host) {
        const receipt = t.firstExpected();
        if (receipt == null or receipt.?.site != result_site or receipt.?.clock != t.clock() or receipt.?.value > 1) {
            t.fail(2, result_site, t.clock(), receipt);
            return false;
        }
        if (receipt.?.value == 0) {
            _ = t.decision(result_site, 0);
            clonewars_sdk_environment_debug = .{ s.working.epoch, s.working.sequence, fields[2], 0, 0, 0 };
            return t.ready();
        }
    }
    const request = EnvironmentRequest{
        .template_key = @as(u64, fields[1]) << 32 | fields[0],
        .id = fields[2],
        .position = .{ @bitCast(fields[3]), @bitCast(fields[4]), @bitCast(fields[5]) },
    };
    const address = s.win.coreExport(if (site == sites.SDK_GLB_ENVIRONMENT) "lego_core_spawn_glb_environment_v1" else "lego_core_spawn_environment_v1");
    const apply: ?*const fn (*const EnvironmentRequest) callconv(.c) c_int = if (address == 0) null else @ptrFromInt(address);
    const result: u32 = @intFromBool(if (apply) |call| call(&request) == 1 else false);
    const expected = t.decision(result_site, result);
    clonewars_sdk_environment_debug = .{ s.working.epoch, s.working.sequence, request.id, result, expected, 0 };
    if (expected != result) t.fail(2, result_site, t.clock(), null);
    return t.ready();
}

pub fn colliderTick() bool {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    if (!t.ready()) return true;
    const site = sites.SDK_COLLIDER;
    var key: u64 = 0;
    if (t.host) {
        key = pending_collider orelse return true;
        pending_collider = null;
        if (!t.capacity(3, site)) return false;
    } else {
        const first = t.firstExpected() orelse return true;
        if (first.site != site) return true;
    }
    const low = t.decision(site, @truncate(key));
    const high = t.decision(site + 1, @truncate(key >> 32));
    key = @as(u64, high) << 32 | low;
    if (!t.ready() or key == 0) return false;
    if (!t.host) {
        const receipt = t.firstExpected();
        if (receipt == null or receipt.?.site != site + 2 or receipt.?.clock != t.clock() or receipt.?.value > 1) {
            t.fail(2, site + 2, t.clock(), receipt);
            return false;
        }
        if (receipt.?.value == 0) {
            _ = t.decision(site + 2, 0);
            clonewars_sdk_collider_debug = .{ s.working.epoch, s.working.sequence, low, high, 0, 0 };
            return t.ready();
        }
    }
    const apply_addr = s.win.coreExport("lego_core_apply_live_collider_v1");
    const apply: ?*const fn (u64) callconv(.c) c_int = if (apply_addr == 0) null else @ptrFromInt(apply_addr);
    var machine: s.Machine = undefined;
    machine.capture();
    const result: u32 = @intFromBool(if (apply) |call| call(key) == 1 else false);
    machine.restore();
    const witnessed = t.decision(site + 2, result);
    clonewars_sdk_collider_debug = .{ s.working.epoch, s.working.sequence, low, high, result, witnessed };
    if (witnessed != result) t.fail(2, site + 2, t.clock(), null);
    return t.ready();
}

pub export fn clonewars_sdk_scene_inspect_supported_v1() callconv(.c) c_int {
    return 1;
}

pub export fn clonewars_sdk_effect_birth_v1(body: usize, output: *[3]u32) callconv(.c) c_int {
    if (s.win.GetCurrentThreadId() != s.tick_thread or !t.ready()) return 0;
    var birth: [2]u32 = undefined;
    if (@import("physics_effects.zig").physics_effect_ordering_source(body, &birth) == 0) return 0;
    output.* = .{ s.working.epoch, birth[0], birth[1] };
    return 1;
}

const SceneBodyReader = struct {
    pub fn word(_: SceneBodyReader, pointer: usize, out: *u32) bool {
        if (!t.readable(pointer, 4)) return false;
        out.* = t.load(u32, pointer);
        return true;
    }

    pub fn address(_: SceneBodyReader, pointer: usize) usize {
        return pointer;
    }
};

fn matchesSceneActor(actor: usize, character: u16, expected: []const u8) bool {
    if (t.load(u32, actor + 0x50) & 1 == 0 or t.load(u16, actor + 0xdc0) != character) return false;
    const name = t.load(usize, actor + 0x14);
    return t.readable(name, expected.len) and
        std.mem.eql(u8, @as([*]const u8, @ptrFromInt(name))[0..expected.len], expected);
}

fn zilloPadTurret(actor: usize, slot: usize) bool {
    const entry = &actor_state.local[slot];
    const origin = if (actor_state.pool == actor_state.nativePool() and
        entry.origin_ready != 0 and entry.model == t.load(usize, actor + 8))
        entry.origin
    else
        t.load([3]f32, actor + 0x24);
    // RTSPadObject92 in ZilloBeast_A_RTS.LED. A second AAT rig can
    // exist at the origin while the mission is returning to gameplay.
    return @abs(origin[0] - 80.0) < 9.5 and @abs(origin[2] + 20.0) < 9.5;
}

fn authoredRigActor(actor: usize, character: u16, level: c_int) bool {
    const pool = actor_state.nativePool();
    const count = actor_state.count();
    const stride = 0x1440;
    if (pool == 0 or count > actor_state.p.SYNC_MAX_ACTORS or actor < pool) return false;
    const offset = actor - pool;
    const native_slot = offset / stride;
    if (offset % stride != 0 or native_slot >= count) return false;
    if (character == 341 and level == 47) {
        return native_slot == 4 and matchesSceneActor(actor, character, "c3po\x00");
    }
    if (character != 397 or (level != 93 and level != 111) or
        !matchesSceneActor(actor, character, "aat_turret\x00") or !t.readable(pool, count * stride)) return false;

    if (level == 111 and !zilloPadTurret(actor, native_slot)) return false;

    // The local slot and spawn serial can both change on reload.
    for (0..count) |slot| {
        const other = pool + slot * stride;
        if (other != actor and matchesSceneActor(other, character, "aat_turret\x00") and
            (level != 111 or zilloPadTurret(other, slot))) return false;
    }
    return true;
}

const legacy_zombie_character = 231;
const legacy_zombies_a_producer = 0x19b94929;
const creature_producer_spawn_site = 0xe2788;
const LegacyRigOrigin = struct { session: u32, epoch: u32, serial: u32 };
var legacy_rig_origin: ?LegacyRigOrigin = null;

fn legacyZombieSerial(actor: usize, entry: *const actor_state.Local) ?u32 {
    const key = &entry.key;
    if (key.generation == 0 or key.spawn_tag != creature_producer_spawn_site or
        key.spawn_source.producer != legacy_zombies_a_producer) return null;
    // The constructor records the birth before the entity update samples its model.
    const model = t.load(usize, actor + 8);
    if (model == 0 or (entry.model != 0 and entry.model != model) or
        !matchesSceneActor(actor, legacy_zombie_character, "geonosian_zombie\x00")) return null;
    return key.spawn_source.serial;
}

fn firstLegacyZombieSerial() ?u32 {
    if (s.working.sequence != 1) return null;
    const count = actor_state.count();
    if (count > actor_state.local.len or !t.readable(actor_state.pool, count * 0x1440)) return null;
    var serials: [4]u32 = undefined;
    var found: usize = 0;
    for (actor_state.local[0..count], 0..) |*entry, slot| {
        const serial = legacyZombieSerial(actor_state.address(slot), entry) orelse continue;
        if (found == serials.len) return null;
        serials[found] = serial;
        found += 1;
    }
    if (found != serials.len) return null;
    std.mem.sortUnstable(u32, &serials, {}, std.sort.asc(u32));
    for (serials, 0..) |serial, index| if (serial - serials[0] != index) return null;
    return serials[0];
}

fn legacyZombieRig(actor: usize, output: *[5]u32) ?c_int {
    if (actor_state.pool != actor_state.nativePool()) return null;
    const slot = actor_state.rawSlot(actor);
    if (slot < 0 or slot >= actor_state.game_actor_count()) return null;
    const serial = legacyZombieSerial(actor, &actor_state.local[@intCast(slot)]) orelse return null;

    // The escape checkpoint can recreate ZombiesA with its producer counter
    // already advanced. Anchor the SDK identity to the first four births.
    if (legacy_rig_origin == null or legacy_rig_origin.?.session != s.core.session or
        legacy_rig_origin.?.epoch != s.working.epoch)
    {
        legacy_rig_origin = null;
        const first = firstLegacyZombieSerial() orelse return 0;
        legacy_rig_origin = .{ .session = s.core.session, .epoch = s.working.epoch, .serial = first };
    }
    const first = legacy_rig_origin.?.serial;
    if (serial < first) return 0;
    output.* = .{ legacy_zombie_character, 0, legacy_zombies_a_producer, serial - first, creature_producer_spawn_site };
    return 1;
}

pub export fn clonewars_sdk_actor_part_v1(body: usize, output: *[5]u32) callconv(.c) c_int {
    if (s.win.GetCurrentThreadId() != s.tick_thread or !t.ready()) return 0;
    const types = @import("constructor_query_types.zig");
    const actors = @import("entity_registry.zig");
    const gizmos = @import("gizmo_source.zig");
    const reader: SceneBodyReader = .{};
    var source = std.mem.zeroes(types.Collider);
    source.descriptor_local = body;
    var tag: u32 = undefined;
    if (@import("actor_collider_links.zig").userdata(reader, &source, &tag) != types.CCI_NONE or
        !reader.word(source.userdata_local + 4, &source.actor_local)) return 0;
    if (tag & 255 == 1) {
        const pad = source.actor_local;
        if (!t.readable(pad, 0x80) or t.load(u32, pad) != 0xaee174) return 0;
        var original: gizmos.Source = undefined;
        if (!gizmos.native_gizmo_source_resolve(t.load(usize, pad + 0x28), pad, &original)) return 0;
        output.* = original.key ++ [_]u32{0};
        return 3;
    }
    if (tag & 255 != 0) return 0;
    if (!t.readable(source.actor_local, 0xdc2) or t.load(usize, source.actor_local + 8) != source.api_local) return 0;
    const character = t.load(u16, source.actor_local + 0xdc0);
    if (character == legacy_zombie_character and s.working.level == 107) {
        if (legacyZombieRig(source.actor_local, output)) |resolved| return resolved;
    }
    if ((character == 341 or character == 397) and
        authoredRigActor(source.actor_local, character, @import("sync_api.zig").game_current_level()))
    {
        output.* = .{ character, 0, 0, 0, 0 };
        return 2;
    }
    const local_generation = actors.entities_observed_generation(source.actor_local);
    if (actors.entities_allocation_retained(source.actor_local, local_generation) == 0) return 0;
    var slot: u32 = undefined;
    var generation: u32 = undefined;
    if (actors.entities_observed_identity(source.actor_local, &slot, &generation) == 0 or
        generation == 0 or actors.entities_actor(slot, generation) != source.actor_local) return 0;
    var site: u32 = 0;
    const origin = actors.entities_spawn_source(source.actor_local, &site);
    output.* = .{ character, slot, origin.producer, origin.serial, site };
    return 1;
}

// The native tick is the same execution point for the host and guest.
pub fn tick() bool {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    if (!t.ready()) return true;
    if (!core_resolved) {
        core_resolved = true;
        const address = s.win.coreExport("lego_core_simulation_tick_v1");
        if (address != 0) notify = @ptrFromInt(address);
        const scene_inspect_epoch = s.win.coreExport("lego_core_scene_inspect_v2");
        if (scene_inspect_epoch != 0) {
            inspect_epoch = @ptrFromInt(scene_inspect_epoch);
        } else {
            const scene_inspect = s.win.coreExport("lego_core_scene_inspect_v1");
            if (scene_inspect != 0) inspect = @ptrFromInt(scene_inspect);
        }
    }
    if (inspect_epoch != null or inspect != null) {
        var machine: s.Machine = undefined;
        machine.capture();
        if (inspect_epoch) |callback| {
            callback(s.core.session, s.working.epoch);
        } else if (inspect) |callback| callback();
        machine.restore();
        if (!t.ready()) return false;
    }

    var request: Request = undefined;
    if (t.host) {
        pending_collider = null;
        pending_environment = null;
        if (notify) |callback| {
            notifying = true;
            defer notifying = false;
            callback();
        }
        if (!t.ready()) return false;
        request = pending orelse return true;
        pending = null;
        if (pending_epoch != s.working.epoch) return true;
        if (!t.capacity(5, sites.SDK_SPAWN)) return false;
    } else {
        const first = t.firstExpected() orelse return true;
        if (first.site != sites.SDK_SPAWN) return true;
        if (t.expected(4) == null) {
            t.fail(2, sites.SDK_SPAWN, t.clock(), first);
            return false;
        }
    }

    const character = t.decision(sites.SDK_SPAWN, if (t.host) request.character else 0);
    var position: [3]f32 = undefined;
    for (&position, 0..) |*axis, i| {
        axis.* = @bitCast(t.decision(sites.SDK_SPAWN + 1 + @as(u32, @intCast(i)), if (t.host) @bitCast(request.position[i]) else 0));
    }
    const canonical = Request{ .character = character, .position = position };
    if (!t.ready() or !valid(canonical)) {
        t.fail(2, sites.SDK_SPAWN, t.clock(), t.firstExpected());
        return false;
    }
    const actor = spawn.sdkSpawn(character, &position, s.working.sequence);
    const success: u32 = @intFromBool(actor != 0);
    const expected = t.decision(sites.SDK_SPAWN_RESULT, success);
    clonewars_sdk_spawn_debug = .{
        s.working.epoch,       s.working.sequence,    character,             success,
        @bitCast(position[0]), @bitCast(position[1]), @bitCast(position[2]), expected,
    };
    if (expected != success) t.fail(2, sites.SDK_SPAWN_RESULT, t.clock(), null);
    return t.ready();
}
