const std = @import("std");
const p = @import("protocol.zig");
const s = @import("model_state.zig");
const t = @import("model_types.zig");
const input = @import("model_input.zig");
const request = @import("model_request.zig");
const Token = @import("cohort_types.zig").Token;
const win = @import("win32.zig");
const support = @import("native_test_support.zig");
const check = support.check;
pub const std_options: std.Options = .{ .enable_segfault_handler = false };
export var image: [0x1200000]u8 linksection(".text") = @splat(0);
comptime {
    _ = @import("context.zig");
    _ = @import("model.zig");
    _ = @import("model_producer_bridge.zig");
    asm (@import("seh_finally.zig").code("model_producer_c", "model_producer_enter", "model_producer_inner", "model_producer_leave"));
}
extern fn producer_hook(usize) void;
const actor: usize = 0x20000000;
const controller: usize = 0x20010000;
const provider: usize = 0x20020000;
const model_object: usize = 0x20030000;
const resource: usize = 0x20040000;
const definition: usize = 0x20050000;
const base: usize = 0x20060000;
const frame: *p.SyncFrame = @ptrFromInt(0x21000000);
var mode: u32 = 0;
var valid = true;
var fault: c_int = 0;
var cancel_bits: u32 = 0;
var generation: u32 = 19;
var updates: u32 = 0;
var describes: u32 = 0;
var resolves: u32 = 0;
var saved: [32]u32 = @splat(0);
var fx: [512]u8 align(16) = @splat(0);
var native_mode: u32 = 0;
var native_depth: u32 = 0;
var native_calls: u32 = 0;
export fn coherent_frame_valid(_: *const Token, _: u32) c_int {
    return @intFromBool(valid);
}
export fn coherent_frame_cancel_atomic(bits: u32) void {
    cancel_bits |= bits;
}
export fn game_sync_native_fault(value: c_int) void {
    fault = value;
}
export fn entities_update() void {
    updates += 1;
}
export fn entities_describe(out: *p.SyncActor, value: usize) void {
    check(@src(), value == actor);
    describes += 1;
    out.* = std.mem.zeroes(p.SyncActor);
    out.generation = generation;
    out.spawn_tag = 23;
    out.spawn_source = .{ .producer = switch (mode) {
        80, 81 => 0xa26339a4,
        82, 83, 85...89 => 0xf4bd883d,
        90, 91, 93, 94, 97...105, 110, 111 => 0x4e94c587,
        95, 106, 108, 109 => 0xb5709066,
        else => 29,
    }, .serial = 31 };
    out.spawn_position[0] = 3;
}
export fn entities_slot(_: usize) c_int {
    return 7;
}
export fn entities_observed_generation(_: usize) u32 {
    return generation;
}
export fn entities_observed_identity(_: usize, slot: *u32, gen: *u32) c_int {
    slot.* = 7;
    gen.* = generation;
    return 1;
}
export fn entities_resolve_reference(reference: *const p.SyncActor) usize {
    resolves += 1;
    if ((mode == 22 and reference.slot == 8) or (mode == 23 and reference.slot == 7)) return actor + 1;
    return if (mode == 13) 0 else actor;
}
fn put(address: usize, value: u32) void {
    win.store(u32, address, value);
}
fn bytes(address: usize, length: usize) []u8 {
    return @as([*]u8, @ptrFromInt(address))[0..length];
}
fn setup() void {
    valid = true;
    fault = 0;
    cancel_bits = 0;
    updates = 0;
    describes = 0;
    resolves = 0;
    generation = 19;
    for ([_]usize{ actor, controller, provider, model_object, resource, definition, base }) |a| @memset(bytes(a, if (a == actor) 0x2000 else 0x1000), 0);
    saved = @splat(0);
    fx = @splat(0);
    @memset(std.mem.asBytes(frame), 0);
    put(actor + 8, model_object);
    put(actor + 0x50, 3);
    put(actor + 0x6cc, controller);
    win.store(u8, actor + 0x1dd, 255);
    put(actor + 0xf08, resource);
    put(actor + 0xc08, base);
    win.store(i16, actor + 0xdc0, 12);
    win.store(u8, actor + 0x138e, 2);
    win.store(u8, actor + 0x57, 1);
    win.store(f32, actor + 0xe28, 0.5);
    win.store(u16, actor + 0x76, 3);
    put(model_object + 0x34, provider);
    put(resource + 0x2c, definition);
    put(provider + 0xb0, 1);
    win.store(f32, definition + 0x2c, 1);
    win.store(f32, controller + 0x28, 0.25);
    win.store(f32, controller + 0x2c, 1);
    win.store(f32, controller + 0x38, 0.125);
    win.store(u16, controller + 0x26, 71);
    for ([_]usize{ 0xfb4940, 0xfb4944, 0xfc0e80, 0xfb32a8, 0xe63e14, 0xfbcb88 }) |a| put(a, 0);
    put(0xfb4b6c, 43);
    win.store(u16, @intFromPtr(&fx), 0x37f);
    put(@intFromPtr(&fx) + 24, 0x1f80);
    frame.epoch = 100 + mode;
    frame.sequence = 83;
    saved[2] = 0x123456;
    saved[4] = actor;
    saved[7] = provider;
    saved[8] = 0x246;
    saved[12] = provider;
    saved[16] = controller;
    saved[17] = 0x3f000000;
    saved[19] = 0x3f800000;
}
const Snapshot = extern struct {
    begin: c_int,
    finish: c_int,
    abort: c_int,
    cancelled: c_int,
    fault: c_int,
    cancel_bits: u32,
    updates: u32,
    describes: u32,
    resolves: u32,
    x: u32,
    z: u32,
    mode: u32,
    priority: u32,
    visibility: u32,
    cf4: u32,
    debug: [16]u32,
    failure: [16]u32,
    correction: [8]u32,
    visibility_debug: [4]u32,
    outcome: t.Outcome,
    projection_count: u32,
    projection: t.Projection,
    input: p.SyncModelInput,
    failed_host: p.SyncModelInput,
    failed_local: p.SyncModelInput,
    corrected_host: p.SyncModelInput,
    corrected_local: p.SyncModelInput,
    effective: p.SyncModelInput,
};
fn enter(b: *t.Bridge) void {
    @memset(std.mem.asBytes(b), 0);
    b.actor = actor;
    input.model_producer_enter(b);
}
fn source() void {
    request.request_mode_source_checkpoint(&saved, &fx);
}
fn consumers(out: *Snapshot) void {
    if (mode == 6) return;
    if (mode != 2 and mode != 3 and (mode < 75 or mode == 78 or (mode >= 80 and mode != 95 and mode != 96 and mode != 106 and mode != 107))) _ = request.request_mode_cmp_checkpoint(&saved, &out.mode);
    saved[7] = win.load(u32, provider + 0xb0);
    if (mode != 7) _ = request.request_mode_mov_checkpoint(&saved, &out.mode);
    if (mode == 8) _ = request.request_mode_mov_checkpoint(&saved, &out.mode);
    _ = request.request_priority_checkpoint(&saved, &out.priority);
    if ((mode == 41 or mode == 78 or mode == 87) and s.journal.host == 0 and s.journal.failed == 0) {
        var hidden: u32 = 2;
        check(@src(), request.request_hidden_model_checkpoint(&saved, &hidden) == 1 and hidden == @intFromBool(mode == 41));
    }
    saved[7] = model_object;
    _ = request.request_visibility_checkpoint(&saved, &out.visibility);
    if (mode != 9) request.request_mode_join_checkpoint(&saved, &fx);
}
fn tokenFor() Token {
    var token = std.mem.zeroes(Token);
    token.owner = actor;
    token.owner_nonce = 1;
    token.cohort_nonce = 2;
    token.thread = win.GetCurrentThreadId();
    token.release = mode + 1;
    token.epoch = frame.epoch;
    token.sequence = frame.sequence;
    token.frame = @intFromPtr(frame);
    return token;
}
fn run() Snapshot {
    setup();
    var out: Snapshot = undefined;
    @memset(std.mem.asBytes(&out), 0);
    s.clonewars_model_input_debug = @splat(0);
    s.clonewars_model_input_failure = @splat(0);
    s.clonewars_model_input_first_correction = @splat(0);
    s.clonewars_model_visibility_debug = @splat(0);
    s.clonewars_model_input_first_outcome = std.mem.zeroes(t.Outcome);
    @memset(std.mem.asBytes(&s.clonewars_model_projection_records), 0);
    s.clonewars_model_projection_count = 0;
    s.clonewars_model_projection_enabled = 1;
    var token = tokenFor();
    var lease: t.Lease = undefined;
    check(@src(), input.model_input_bind_cohort(&token) != 0 and input.model_input_frame_lease_get(&lease) != 0);
    out.begin = input.model_input_begin(frame, 1);
    check(@src(), out.begin != 0);
    var b: t.Bridge = undefined;
    if (mode == 2 or mode == 3 or (mode >= 75 and mode <= 77) or mode == 79) {
        saved[17] = 0;
        saved[19] = if (mode == 3) 0x80000000 else 0;
    }
    if (mode == 4) put(actor + 0x50, 0x203);
    if (mode == 5) win.store(u8, actor + 0x138e, 0);
    if (mode >= 18) {
        frame.level = switch (mode) {
            80, 81 => 3,
            82...89 => 36,
            20 => 63,
            24...28, 33...35, 39...49, 53, 54, 59, 61, 62, 64...69, 71, 72, 78, 79 => 73,
            29, 32, 37, 50, 58, 60 => 71,
            31 => 74,
            73, 74 => 104,
            75 => 7,
            76, 77, 90...111 => 37,
            36, 38, 51, 52, 55, 56, 57, 63, 70 => 70,
            else => 64,
        };
        put(actor + 0x4c, if (mode == 78 or mode == 87 or mode == 88) 0 else 0x400);
        if (mode >= 24) win.store(i16, actor + 0xdc0, switch (mode) {
            24...27, 33, 34, 43, 45, 53, 54, 59, 67...69, 79 => 201,
            35, 37, 40, 42, 47...49, 56, 61, 64, 65, 70, 71, 72 => 333,
            46, 57 => 337,
            73, 74 => 170,
            80 => 194,
            81 => 166,
            76, 77, 82...111 => 338,
            else => 321,
        });
        win.store(u16, actor + 0x2f4, switch (mode) {
            24, 27, 33 => 29,
            34, 38, 41, 67, 69 => 10,
            44, 58, 60, 103, 106, 107 => 1,
            25, 52, 68, 79 => 92,
            53, 59, 82...86, 95, 96, 100, 104, 105, 108, 109 => 11,
            55, 63, 76, 77, 80, 81, 90...92, 99 => 0,
            29, 75 => 114,
            32 => 13,
            40, 64, 65, 71, 72 => 102,
            47 => 47,
            48, 50, 61, 62, 66, 78 => 27,
            49 => 0x29,
            else => 0xffff,
        });
    }
    if (mode == 41) put(provider + 0xb0, 4);
    if (mode == 70 or mode == 55 or mode == 60 or mode == 61 or mode == 62) put(provider + 0xb0, 3);
    if (mode == 71 or mode == 72) win.store(u8, actor + 0x2fa, 1);
    if (mode == 71 or mode == 72 or mode == 58 or mode == 59 or mode >= 73) put(provider + 0xb0, 1);
    if (mode == 78 or mode == 80 or mode == 81) put(provider + 0xb0, 3);
    if (mode >= 82 and mode <= 84) put(provider + 0xb0, 4);
    if (mode == 85) {
        saved[17] = 0xbf3292c7;
        saved[19] = 0x3f376ec7;
    }
    if (mode == 86) {
        put(provider + 0xb0, 3);
        saved[17] = 0xbda299ff;
        saved[19] = 0x3f7f311e;
    }
    if (mode == 87 or mode == 88) {
        put(provider + 0xb0, 3);
        win.store(u8, model_object + 0x42, 1);
        saved[17] = 0x3ca57400;
        saved[19] = 0xbe8cfa80;
    }
    if (mode == 89) {
        saved[17] = 0xbeeaf3c0;
        saved[19] = 0x3e4771c0;
    }
    if (mode == 110 or mode == 111) {
        saved[17] = 0x3dd09200;
        saved[19] = 0xbebe9c40;
    } else if (mode == 108 or mode == 109) {
        put(provider + 0xb0, 4);
        saved[17] = 0xbf76e56e;
        saved[19] = 0xbe875365;
    } else if (mode == 104 or mode == 105) {
        put(provider + 0xb0, 3);
        saved[17] = 0xbe1eb1fa;
        saved[19] = 0x3f7ce836;
    } else if (mode == 103) {
        saved[17] = 0x3dc7fd00;
        saved[19] = 0x3e4fbc00;
    } else if (mode == 101 or mode == 102) {
        put(provider + 0xb0, 4);
        saved[17] = 0x3f7af4ae;
        saved[19] = 0x3e4a468b;
    } else if (mode == 100) {
        saved[17] = 0x3e85bf80;
        saved[19] = 0x3e143200;
    } else if (mode == 99) {
        put(provider + 0xb0, 3);
        saved[17] = 0x3f3b01e7;
        saved[19] = 0xbf2ed387;
    } else if (mode == 97 or mode == 98) {
        saved[17] = 0x3ebc3c40;
        saved[19] = 0xbcc94c00;
    } else if (mode == 95 or mode == 96 or mode == 106 or mode == 107) {
        saved[17] = 0;
        saved[19] = 0;
    } else if (mode >= 93) {
        put(provider + 0xb0, 3);
        saved[17] = 0xbf7c3f74;
        saved[19] = 0xbe2ead78;
    } else if (mode >= 90) {
        saved[17] = 0x3dd7ba00;
        saved[19] = 0x3d2da600;
    }
    enter(&b);
    source();
    if (mode == 10) source();
    if (mode == 11) generation += 1;
    consumers(&out);
    input.model_producer_leave(&b, @intFromBool(mode == 12));
    out.input = frame.model_inputs[0];
    out.finish = input.model_input_finish();
    out.abort = input.model_input_abort_frame(&lease);
    if (mode >= 13) {
        token.release += 1;
        frame.sequence += 1;
        token.sequence = frame.sequence;
        check(@src(), input.model_input_bind_cohort(&token) != 0 and input.model_input_frame_lease_get(&lease) != 0 and input.model_input_begin(frame, 0) != 0);
        saved[7] = provider;
        saved[17] = 0x3e800000;
        saved[19] = 0x3f000000;
        if (mode == 76 or mode == 77) {
            frame.model_inputs[0].generation = 21;
            saved[17] = 0;
            saved[19] = 0;
        }
        if (mode == 79) {
            saved[17] = 0;
            saved[19] = 0;
            put(0xe63e14, 0x3f800000);
        }
        put(provider + 0xb0, if (mode >= 47) @as(u32, 1) else 2);
        if (mode == 75) put(provider + 0xb0, 4);
        if (mode >= 75 and mode <= 77) put(0xe63e14, 0x3f800000);
        if (mode == 55 or mode == 61 or mode == 62 or mode == 70 or mode == 80 or mode == 81) put(provider + 0xb0, 3);
        if (mode >= 82) {
            if (mode <= 84) put(provider + 0xb0, 4);
            if (mode == 86) put(provider + 0xb0, 3);
            saved[17] = @bitCast(frame.model_inputs[0].input_x);
            saved[19] = @bitCast(frame.model_inputs[0].input_z);
            put(0xe63e14, 0x3f800000);
        }
        if (mode == 93 or mode == 94 or mode == 99 or mode == 104 or mode == 105) put(provider + 0xb0, 3);
        if (mode == 108 or mode == 109) put(provider + 0xb0, 4);
        if (mode == 91 or mode == 94 or mode == 98 or mode == 105 or mode == 109 or mode == 111) saved[19] += 1;
        if (mode == 101 or mode == 102) {
            put(provider + 0xb0, 4);
            saved[17] = 0x3f7af72c;
            saved[19] = if (mode == 101) 0x3e4a1509 else 0x3e570000;
        }
        win.store(u16, actor + 0x76, 5);
        put(actor + 0xcf4, 0x3f000000);
        win.store(u8, model_object + 0x42, 1);
        if (mode == 14) put(actor + 0x4c, 0x400);
        if (mode == 41) {
            put(actor + 0x4c, 0);
            put(provider + 0xb0, 4);
        }
        if (mode == 78) {
            put(actor + 0x4c, 0x400);
            put(provider + 0xb0, 3);
        }
        if (mode == 71 or mode == 72) win.store(u8, actor + 0x2fa, if (mode == 71) 0 else 2);
        if (mode == 15) put(0xfb4b6c, 44);
        if (mode == 16) frame.model_input_count = 0;
        if (mode >= 18) win.store(u16, actor + 0x2f4, switch (mode) {
            18, 27, 54, 63, 76, 90...92 => 1,
            19, 20, 33, 39, 46, 64, 66, 78 => 10,
            65 => 47,
            24, 25, 29, 40, 41, 47...50, 52, 55, 61, 62, 75, 80...82, 84...86, 95, 96, 99, 100, 104, 105, 108, 109 => 0xffff,
            28, 30, 31, 32, 35, 37, 58, 60 => 114,
            34, 53 => 29,
            42, 71, 72 => 102,
            43, 67, 73, 79, 87...89, 97, 98, 101, 102 => 11,
            74 => 12,
            93, 94, 103, 106, 107 => 0,
            77 => 2,
            110, 111 => 5,
            44 => 114,
            45, 59, 68 => 20,
            51, 56, 69 => 92,
            36, 38, 57, 70 => 22,
            else => 0x29,
        });
        if (mode == 87 or mode == 88) {
            put(actor + 0x4c, 0x400);
            put(actor + 0xcf4, 0x3f800000);
            put(0xe63e14, 0);
            win.store(u8, model_object + 0x42, 0);
            put(provider + 0xb0, 3);
            if (mode == 88) saved[19] += 1;
        }
        enter(&b);
        source();
        consumers(&out);
        input.model_producer_leave(&b, 0);
        out.finish = input.model_input_finish();
        out.abort = input.model_input_abort_frame(&lease);
    }
    out.cancelled = input.model_input_cancelled();
    out.fault = fault;
    out.cancel_bits = cancel_bits;
    out.updates = updates;
    out.describes = describes;
    out.resolves = resolves;
    out.x = saved[17];
    out.z = saved[19];
    out.cf4 = win.load(u32, actor + 0xcf4);
    out.debug = s.clonewars_model_input_debug;
    out.failure = s.clonewars_model_input_failure;
    out.correction = s.clonewars_model_input_first_correction;
    out.visibility_debug = s.clonewars_model_visibility_debug;
    out.outcome = s.clonewars_model_input_first_outcome;
    out.projection_count = s.clonewars_model_projection_count;
    out.projection = s.clonewars_model_projection_records[0];
    out.failed_host = s.clonewars_model_input_failed_host;
    out.failed_local = s.clonewars_model_input_failed_local;
    out.corrected_host = s.clonewars_model_input_corrected_host;
    out.corrected_local = s.clonewars_model_input_corrected_local;
    out.effective = s.clonewars_model_input_effective;
    out.correction[6..8].* = .{ 0, 0 };
    out.outcome.qpc = .{ 0, 0 };
    out.projection.qpc = .{ 0, 0 };
    if (out.projection.thread != 0) {
        check(@src(), out.projection.thread == win.GetCurrentThreadId());
        out.projection.thread = 0;
    }
    return out;
}
fn droidModelInputOrder(level: i32, first_character: i16) void {
    mode = 22;
    setup();
    frame.level = level;
    win.store(i16, actor + 0xdc0, if (level == 16) 344 else 321);
    var token = tokenFor();
    var lease: t.Lease = undefined;
    var bridge: t.Bridge = undefined;
    var output = std.mem.zeroes(Snapshot);
    check(@src(), input.model_input_bind_cohort(&token) != 0 and input.model_input_frame_lease_get(&lease) != 0 and input.model_input_begin(frame, 1) != 0);
    enter(&bridge);
    source();
    consumers(&output);
    input.model_producer_leave(&bridge, 0);
    check(@src(), input.model_input_finish() != 0 and input.model_input_abort_frame(&lease) != 0);
    frame.model_inputs[1] = frame.model_inputs[0];
    frame.model_inputs[0].slot = 8;
    frame.model_inputs[0].character = first_character;
    frame.model_input_count = 2;

    token.release += 1;
    check(@src(), input.model_input_bind_cohort(&token) != 0 and input.model_input_frame_lease_get(&lease) != 0 and input.model_input_begin(frame, 0) != 0);
    saved[7] = provider;
    enter(&bridge);
    source();
    check(@src(), s.scope.?.ordinal == 1 and s.scope.?.request.slot == 7 and s.journal.cursor == 0);
    consumers(&output);
    input.model_producer_leave(&bridge, 0);

    mode = 23;
    win.store(i16, actor + 0xdc0, first_character);
    saved[7] = provider;
    enter(&bridge);
    source();
    check(@src(), s.scope.?.ordinal == 0 and s.scope.?.request.slot == 8 and s.journal.cursor == 2);
    consumers(&output);
    input.model_producer_leave(&bridge, 0);
    check(@src(), input.model_input_finish() != 0 and input.model_input_abort_frame(&lease) != 0 and fault == 0);
}

fn nativeMotion(target: usize) callconv(.c) void {
    check(@src(), target == actor and win.GetLastError() == 1234);
    native_calls += 1;
    if (native_mode == 1) win.RaiseException(0xe1459876, 0, 0, null);
    if (native_mode == 3 and native_depth == 0) {
        native_depth += 1;
        producer_hook(actor);
        native_depth -= 1;
    }
    saved[7] = provider;
    source();
    if (native_mode == 2) win.RaiseException(0xe1459876, 0, 0, null);
    var output: Snapshot = undefined;
    @memset(std.mem.asBytes(&output), 0);
    consumers(&output);
    win.SetLastError(321);
}
fn invokeProducer(_: usize) callconv(.c) c_int {
    @as(*const fn (usize) callconv(.c) void, @ptrFromInt(0x9bf280))(actor);
    return 1;
}
fn protect(address: usize, size: usize, protection: u32) void {
    var old: u32 = 0;
    check(@src(), win.VirtualProtect(address, size, protection, &old) != 0);
}
fn installedBridge() void {
    const sites = [_]usize{ 0x9bf280, 0x9bf6aa, 0x9bf6d2, 0x9bf903, 0x9bfa25, 0x9bf91c, 0x9bf9e7, 0x9bf9b8 };
    const sizes = [_]usize{ 6, 6, 7, 6, 5, 5, 6, 5 };
    const prefixes = [_][7]u8{ .{ 0x55, 0x8b, 0xec, 0x83, 0xe4, 0xf0, 0 }, .{ 0xd9, 0xc0, 0xd9, 0x44, 0x24, 0x20, 0 }, .{ 0x83, 0xb8, 0xb0, 0, 0, 0, 1 }, .{ 0x8b, 0x80, 0xb0, 0, 0, 0, 0 }, .{ 0x8b, 0x43, 8, 0x85, 0xc0, 0, 0 }, .{ 0x66, 0x83, 0x7b, 0x76, 0, 0, 0 }, .{ 0x80, 0x78, 0x42, 0, 0x75, 0x38, 0 }, .{ 0x85, 0x53, 0x4c, 0x75, 0x68, 0, 0 } };
    protect(0x9b0000, 0x10000, 0x40);
    check(@src(), input.model_input_install() == 0);
    for (sites, sizes, prefixes) |site, size, prefix| @memcpy(bytes(site, size), prefix[0..size]);
    @memcpy(bytes(0x9bf286, 4), &[_]u8{ 0x8b, 0xe5, 0x5d, 0xe9 });
    put(0x9bf28a, @intFromPtr(&nativeMotion) -% 0x9bf28e);
    protect(0x9b0000, 0x10000, 0x20);
    check(@src(), input.model_input_install() != 0 and input.model_input_ready() != 0 and input.model_input_install() != 0);
    var info: win.MemoryInfo = undefined;
    check(@src(), win.VirtualQuery(0x9bf280, &info, @sizeOf(win.MemoryInfo)) != 0 and info.protection == 0x20);
    mode = 0;
    for (0..8) |trial| for (0..4) |native_kind| {
        native_mode = @intCast(native_kind);
        setup();
        native_calls = 0;
        native_depth = 0;
        frame.epoch = @intCast(1000 + trial * 4 + native_mode);
        var token = tokenFor();
        token.cohort_nonce = 0;
        token.release = frame.epoch;
        var lease: t.Lease = undefined;
        check(@src(), input.model_input_bind_cohort(&token) != 0 and input.model_input_frame_lease_get(&lease) != 0 and input.model_input_begin(frame, 1) != 0);
        win.SetLastError(1234);
        const result = support.exceptionResult(0, invokeProducer);
        check(@src(), result.code == (if (native_mode == 1 or native_mode == 2) @as(u32, 0xe1459876) else 0));
        if (native_mode == 1 or native_mode == 2) {
            check(@src(), input.model_input_cancelled() != 0 and cancel_bits == 0x8000 and input.model_input_frame_lease_get(&lease) == 0 and input.model_input_finish() == 0);
        } else {
            check(@src(), result.last_error == 321 and frame.model_input_count == (if (native_mode == 3) @as(u32, 2) else 1) and native_calls == (if (native_mode == 3) @as(u32, 2) else 1));
            check(@src(), input.model_input_finish() != 0 and fault == 0 and input.model_input_abort_frame(&lease) != 0);
        }
    };
}
pub fn main() void {
    check(@src(), @sizeOf(Snapshot) == 1940 and @intFromPtr(&image) < 0x9b0000 and @intFromPtr(&image) + image.len > 0xfc1000);
    for ([_]usize{ 0xe60000, 0xfb0000, 0xfc0000 }) |a| protect(a, 0x10000, 4);
    for (0..7) |i| {
        const a = actor + i * 0x10000;
        check(@src(), win.VirtualAlloc(a, if (i == 0) 0x2000 else 0x1000, 0x3000, 4) == a);
    }
    check(@src(), win.VirtualAlloc(@intFromPtr(frame), @sizeOf(p.SyncFrame), 0x3000, 4) == @intFromPtr(frame));
    defer {
        for (0..7) |i| check(@src(), win.VirtualFree(actor + i * 0x10000, 0, 0x8000) != 0);
        check(@src(), win.VirtualFree(@intFromPtr(frame), 0, 0x8000) != 0);
    }
    const expected = [_]u32{ 1072922230, 2800891459, 4262244881, 3043744676, 4018126628, 3002743772, 3724998256, 776363728, 2672412612, 1172262318, 524348880, 2108500400, 704669909, 3226222591, 1697502798, 680197419, 478273277, 3623405538 };
    for (expected, 0..) |hash, i| {
        mode = @intCast(i);
        const out = run();
        var checksum: u32 = 2166136261;
        for (std.mem.asBytes(&out)) |byte| checksum = (checksum ^ byte) *% 16777619;
        if (checksum != hash) std.debug.print("model mode={d} hash={d} expected={d}\n", .{ mode, checksum, hash });
        check(@src(), checksum == hash);
        if (mode == 0 or mode == 2 or mode == 3) check(@src(), out.finish != 0 and out.projection_count == 1);
        if (mode == 17) check(@src(), out.finish != 0 and out.correction[0] != 0 and out.outcome.valid != 0 and out.cf4 == 0);
    }
    for (18..22) |variant| {
        mode = @intCast(variant);
        const out = run();
        if (mode <= 19) {
            check(@src(), out.finish != 0 and out.fault == 0);
            check(@src(), win.load(u16, actor + 0x2f4) == if (mode == 18) @as(u16, 1) else 10);
        } else check(@src(), out.finish == 0 and out.fault == 20 and out.failure[7] == 9);
    }
    for (24..27) |variant| {
        mode = @intCast(variant);
        const out = run();
        if (mode < 26) {
            check(@src(), out.finish != 0 and out.fault == 0);
            check(@src(), win.load(u16, actor + 0x2f4) == 0xffff);
        } else check(@src(), out.finish == 0 and out.fault == 20 and out.failure[7] == 9);
    }
    mode = 27;
    const landing = run();
    check(@src(), landing.finish != 0 and landing.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 1 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 33;
    const projectile_landing = run();
    check(@src(), projectile_landing.finish != 0 and projectile_landing.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 10 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 78;
    const lab_visible_b1 = run();
    check(@src(), lab_visible_b1.finish != 0 and lab_visible_b1.fault == 0 and lab_visible_b1.mode == 3);
    check(@src(), win.load(u16, actor + 0x2f4) == 10 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 34;
    const host_projectile_landing = run();
    check(@src(), host_projectile_landing.finish != 0 and host_projectile_landing.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 29 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 35;
    const lab_droid = run();
    check(@src(), lab_droid.finish != 0 and lab_droid.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 114 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 39;
    const lab_b1 = run();
    check(@src(), lab_b1.finish != 0 and lab_b1.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 10 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 40;
    const lab_b2 = run();
    check(@src(), lab_b2.finish != 0 and lab_b2.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 0xffff and win.load(u32, actor + 0x4c) == 0x400);
    mode = 42;
    const lab_b2_inverse = run();
    check(@src(), lab_b2_inverse.finish != 0 and lab_b2_inverse.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 102 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 43;
    const lab_vindi_look = run();
    check(@src(), lab_vindi_look.finish != 0 and lab_vindi_look.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 11 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 67;
    const lab_vindi_movement = run();
    check(@src(), lab_vindi_movement.finish != 0 and lab_vindi_movement.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 11);
    mode = 80;
    const ambient_hub_actor = run();
    check(@src(), ambient_hub_actor.finish != 0 and ambient_hub_actor.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 81;
    const alternate_ambient_hub_actor = run();
    check(@src(), alternate_ambient_hub_actor.finish != 0 and alternate_ambient_hub_actor.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 68;
    const lab_vindi_laugh_request = run();
    check(@src(), lab_vindi_laugh_request.finish != 0 and lab_vindi_laugh_request.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 20);
    mode = 79;
    const lab_vindi_stationary_laugh = run();
    check(@src(), lab_vindi_stationary_laugh.finish != 0 and lab_vindi_stationary_laugh.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 11);
    mode = 69;
    const lab_vindi_local_laugh = run();
    check(@src(), lab_vindi_local_laugh.finish != 0 and lab_vindi_local_laugh.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 92);
    mode = 45;
    const lab_vindi_reaction = run();
    check(@src(), lab_vindi_reaction.finish != 0 and lab_vindi_reaction.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 20 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 53;
    const lab_vindi_walk = run();
    check(@src(), lab_vindi_walk.finish != 0 and lab_vindi_walk.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 29);
    mode = 59;
    const lab_vindi_walk_reaction = run();
    check(@src(), lab_vindi_walk_reaction.finish != 0 and lab_vindi_walk_reaction.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 20);
    mode = 54;
    const lab_vindi_idle = run();
    check(@src(), lab_vindi_idle.finish != 0 and lab_vindi_idle.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 1);
    mode = 44;
    const lab_b1_motion = run();
    check(@src(), lab_b1_motion.finish != 0 and lab_b1_motion.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 114 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 46;
    const lab_post_victory_droid = run();
    check(@src(), lab_post_victory_droid.finish != 0 and lab_post_victory_droid.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 10 and win.load(u32, actor + 0x4c) == 0x400);
    for ([_]u32{ 47, 48, 50 }) |variant| {
        mode = variant;
        const hidden_droid = run();
        check(@src(), hidden_droid.finish != 0 and hidden_droid.fault == 0);
        check(@src(), win.load(u16, actor + 0x2f4) == 0xffff and win.load(u32, actor + 0x4c) == 0x400);
    }
    mode = 49;
    const lab_special_b2_action = run();
    check(@src(), lab_special_b2_action.finish == 0 and lab_special_b2_action.fault == 20 and lab_special_b2_action.failure[7] == 9);
    mode = 41;
    const lab_hidden_b1 = run();
    check(@src(), lab_hidden_b1.finish != 0 and lab_hidden_b1.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 0xffff and win.load(u32, actor + 0x4c) == 0);
    for ([_]u32{ 36, 38, 57, 70 }) |swamp_mode| {
        mode = swamp_mode;
        const swamp_droid = run();
        check(@src(), swamp_droid.finish != 0 and swamp_droid.fault == 0);
        check(@src(), win.load(u16, actor + 0x2f4) == 22 and win.load(u32, actor + 0x4c) == 0x400);
    }
    mode = 51;
    const swamp_landing = run();
    check(@src(), swamp_landing.finish != 0 and swamp_landing.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 92);
    mode = 56;
    const swamp_b2_landing = run();
    check(@src(), swamp_b2_landing.finish != 0 and swamp_b2_landing.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 92);
    mode = 52;
    const swamp_host_landing = run();
    check(@src(), swamp_host_landing.finish != 0 and swamp_host_landing.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 55;
    const swamp_zero_action = run();
    check(@src(), swamp_zero_action.finish != 0 and swamp_zero_action.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 63;
    const swamp_ground_request = run();
    check(@src(), swamp_ground_request.finish != 0 and swamp_ground_request.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 1);
    for ([_]u32{ 64, 65, 66 }, [_]u16{ 10, 47, 10 }) |variant, local_action| {
        mode = variant;
        const lab_droid_request = run();
        check(@src(), lab_droid_request.finish != 0 and lab_droid_request.fault == 0);
        check(@src(), win.load(u16, actor + 0x2f4) == local_action);
    }
    mode = 58;
    const corridor_b1_motion = run();
    check(@src(), corridor_b1_motion.finish != 0 and corridor_b1_motion.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 114);
    mode = 60;
    const corridor_b1_mode = run();
    check(@src(), corridor_b1_mode.finish != 0 and corridor_b1_mode.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 114);
    for ([_]u32{ 61, 62 }) |variant| {
        mode = variant;
        const lab_droid_mode = run();
        check(@src(), lab_droid_mode.finish != 0 and lab_droid_mode.fault == 0);
        check(@src(), win.load(u16, actor + 0x2f4) == 0xffff);
    }
    mode = 37;
    const corridor_droid = run();
    check(@src(), corridor_droid.finish != 0 and corridor_droid.fault == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 114 and win.load(u32, actor + 0x4c) == 0x400);
    for (28..33) |variant| {
        mode = @intCast(variant);
        const droid = run();
        if (mode == 30) {
            check(@src(), droid.finish == 0 and droid.fault == 20 and droid.failure[7] == 9);
        } else {
            check(@src(), droid.finish != 0 and droid.fault == 0);
            check(@src(), win.load(u16, actor + 0x2f4) == if (mode == 29) @as(u16, 0xffff) else 114);
        }
    }
    mode = 71;
    const lab_substate = run();
    check(@src(), lab_substate.finish != 0 and lab_substate.fault == 0 and win.load(u8, actor + 0x2fa) == 1);
    mode = 72;
    const unexpected_substate = run();
    check(@src(), unexpected_substate.fault == 20 and win.load(u8, actor + 0x2fa) == 2);
    mode = 73;
    const legacy_trooper = run();
    check(@src(), legacy_trooper.finish != 0 and legacy_trooper.fault == 0 and win.load(u16, actor + 0x2f4) == 11);
    mode = 74;
    const unexpected_legacy_action = run();
    check(@src(), unexpected_legacy_action.fault == 20 and unexpected_legacy_action.failure[7] == 9);
    mode = 75;
    const ambush_droid = run();
    check(@src(), ambush_droid.finish != 0 and ambush_droid.fault == 0);
    check(@src(), ambush_droid.mode == 1 and ambush_droid.x == 0 and ambush_droid.z == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 0xffff and win.load(u32, provider + 0xb0) == 4);
    mode = 76;
    const lair_droid = run();
    check(@src(), lair_droid.finish != 0 and lair_droid.fault == 0 and generation == 19);
    check(@src(), lair_droid.mode == 1 and win.load(u16, actor + 0x2f4) == 1);
    check(@src(), win.load(u8, model_object + 0x42) == 1 and win.load(u32, 0xe63e14) == 0x3f800000);
    mode = 77;
    const unexpected_lair_action = run();
    check(@src(), unexpected_lair_action.fault == 20 and unexpected_lair_action.failure[7] == 9);
    mode = 82;
    const lair_hanging_guard = run();
    check(@src(), lair_hanging_guard.finish != 0 and lair_hanging_guard.fault == 0);
    check(@src(), lair_hanging_guard.mode == 4 and win.load(u16, actor + 0x2f4) == 0xffff);
    for (83..85) |variant| {
        mode = @intCast(variant);
        const unrelated_guard_request = run();
        check(@src(), unrelated_guard_request.fault == 20 and unrelated_guard_request.failure[7] == 9);
    }
    mode = 85;
    const lair_guard_priority = run();
    check(@src(), lair_guard_priority.finish != 0 and lair_guard_priority.fault == 0);
    check(@src(), lair_guard_priority.mode == 1 and win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 86;
    const lair_guard_movement = run();
    check(@src(), lair_guard_movement.finish != 0 and lair_guard_movement.fault == 0);
    check(@src(), lair_guard_movement.mode == 3 and win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 87;
    const lair_visible_guard = run();
    check(@src(), lair_visible_guard.finish != 0 and lair_visible_guard.fault == 0);
    check(@src(), lair_visible_guard.mode == 3 and lair_visible_guard.visibility == 1 and lair_visible_guard.cf4 == 0);
    check(@src(), win.load(u16, actor + 0x2f4) == 11 and win.load(u32, actor + 0x4c) == 0x400);
    mode = 88;
    const different_guard_input = run();
    check(@src(), different_guard_input.fault == 20 and different_guard_input.failure[7] == 9);
    mode = 89;
    const lair_guard_walk_started_on_guest = run();
    check(@src(), lair_guard_walk_started_on_guest.finish != 0 and lair_guard_walk_started_on_guest.fault == 0);
    check(@src(), lair_guard_walk_started_on_guest.mode == 1 and win.load(u16, actor + 0x2f4) == 11);
    check(@src(), @as(u32, @bitCast(lair_guard_walk_started_on_guest.input.input_x)) == 0xbeeaf3c0 and
        @as(u32, @bitCast(lair_guard_walk_started_on_guest.input.input_z)) == 0x3e4771c0);
    mode = 90;
    const lair_landing_guard = run();
    check(@src(), lair_landing_guard.finish != 0 and lair_landing_guard.fault == 0);
    check(@src(), lair_landing_guard.mode == 1 and win.load(u16, actor + 0x2f4) == 1);
    for (91..93) |variant| {
        mode = @intCast(variant);
        const unrelated_landing_input = run();
        check(@src(), unrelated_landing_input.fault == 20 and unrelated_landing_input.failure[7] == 9);
    }
    mode = 93;
    const lair_landing_guard_recovery = run();
    check(@src(), lair_landing_guard_recovery.finish != 0 and lair_landing_guard_recovery.fault == 0);
    check(@src(), lair_landing_guard_recovery.mode == 3 and win.load(u16, actor + 0x2f4) == 0);
    mode = 94;
    const unrelated_landing_recovery = run();
    check(@src(), unrelated_landing_recovery.fault == 20 and unrelated_landing_recovery.failure[7] == 9);
    mode = 95;
    const lair_corridor_guard_stop = run();
    check(@src(), lair_corridor_guard_stop.finish != 0 and lair_corridor_guard_stop.fault == 0);
    check(@src(), lair_corridor_guard_stop.mode == 1 and win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 96;
    const unrelated_corridor_stop = run();
    check(@src(), unrelated_corridor_stop.fault == 20 and unrelated_corridor_stop.failure[7] == 9);
    mode = 97;
    const lair_pad_guard_walk = run();
    check(@src(), lair_pad_guard_walk.finish != 0 and lair_pad_guard_walk.fault == 0);
    check(@src(), lair_pad_guard_walk.mode == 1 and win.load(u16, actor + 0x2f4) == 11);
    mode = 98;
    const unrelated_pad_walk = run();
    check(@src(), unrelated_pad_walk.fault == 20 and unrelated_pad_walk.failure[7] == 9);
    mode = 99;
    const lair_pad_guard_recovery_on_host = run();
    check(@src(), lair_pad_guard_recovery_on_host.finish != 0 and lair_pad_guard_recovery_on_host.fault == 0);
    check(@src(), lair_pad_guard_recovery_on_host.mode == 3 and win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 100;
    const lair_pad_guard_walk_on_host = run();
    check(@src(), lair_pad_guard_walk_on_host.finish != 0 and lair_pad_guard_walk_on_host.fault == 0);
    check(@src(), lair_pad_guard_walk_on_host.mode == 1 and win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 101;
    const lair_pad_guard_steering = run();
    check(@src(), lair_pad_guard_steering.finish != 0 and lair_pad_guard_steering.fault == 0);
    check(@src(), lair_pad_guard_steering.mode == 4 and win.load(u16, actor + 0x2f4) == 11);
    mode = 102;
    const unrelated_pad_steering = run();
    check(@src(), unrelated_pad_steering.fault == 20 and unrelated_pad_steering.failure[7] == 9);
    mode = 103;
    const lair_pad_guard_motion_on_host = run();
    check(@src(), lair_pad_guard_motion_on_host.finish != 0 and lair_pad_guard_motion_on_host.fault == 0);
    check(@src(), lair_pad_guard_motion_on_host.mode == 1 and win.load(u16, actor + 0x2f4) == 0);
    mode = 104;
    const lair_pad_guard_mode3_walk = run();
    check(@src(), lair_pad_guard_mode3_walk.finish != 0 and lair_pad_guard_mode3_walk.fault == 0);
    check(@src(), lair_pad_guard_mode3_walk.mode == 3 and win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 105;
    const unrelated_mode3_walk = run();
    check(@src(), unrelated_mode3_walk.fault == 20 and unrelated_mode3_walk.failure[7] == 9);
    mode = 106;
    const lair_corridor_guard_started_motion = run();
    check(@src(), lair_corridor_guard_started_motion.finish != 0 and lair_corridor_guard_started_motion.fault == 0);
    check(@src(), lair_corridor_guard_started_motion.mode == 1 and win.load(u16, actor + 0x2f4) == 0);
    mode = 107;
    const unrelated_corridor_motion = run();
    check(@src(), unrelated_corridor_motion.fault == 20 and unrelated_corridor_motion.failure[7] == 9);
    mode = 108;
    const lair_corridor_guard_turn = run();
    check(@src(), lair_corridor_guard_turn.finish != 0 and lair_corridor_guard_turn.fault == 0);
    check(@src(), lair_corridor_guard_turn.mode == 4 and win.load(u16, actor + 0x2f4) == 0xffff);
    mode = 109;
    const unrelated_corridor_turn = run();
    check(@src(), unrelated_corridor_turn.fault == 20 and unrelated_corridor_turn.failure[7] == 9);
    mode = 110;
    const lair_pad_guard_recovery_while_idle = run();
    check(@src(), lair_pad_guard_recovery_while_idle.finish != 0 and lair_pad_guard_recovery_while_idle.fault == 0);
    check(@src(), lair_pad_guard_recovery_while_idle.mode == 1 and win.load(u16, actor + 0x2f4) == 5);
    mode = 111;
    const unrelated_pad_recovery = run();
    check(@src(), unrelated_pad_recovery.fault == 20 and unrelated_pad_recovery.failure[7] == 9);
    droidModelInputOrder(16, 344);
    droidModelInputOrder(29, 333);
    droidModelInputOrder(70, 333);
    droidModelInputOrder(70, 337);
    droidModelInputOrder(71, 321);
    installedBridge();
}
