const p = @import("protocol.zig");
const check = @import("native_test_support.zig").check;
extern fn clonewars_zig_wire_abi(u32) u32;
comptime {
    _ = @import("abi_probe.zig");
}
pub fn main() void {
    sdkSpawnWire();
    check(@src(), @sizeOf(usize) == 4 and p.SYNC_LAYOUT_VERSION == 55 and p.SYNC_WIRE_VERSION == 250);
    const free_play = p.freePlayEntry(181, 184).?;
    const party = p.freePlayParty(free_play).?;
    check(@src(), p.transitionEntryValid(free_play) and party[0] == 181 and party[1] == 184);
    check(@src(), p.freePlayEntry(-1, 184) == null and p.freePlayEntry(181, 600) == null and !p.transitionEntryValid(free_play | 0x80000000));
    const expected = [_]u32{
        1935308937,
        1663980093,
        200670193,
        1317947217,
        3405619753,
        1663980093,
        3863375373,
        1558373681,
        2106419497,
        3001729220,
        1402590589,
        2937786925,
        2923216733,
        4121862657,
        4100531477,
        3266438701,
        1347589526,
        1493444565,
        635958681,
        3973605881,
        3826387157,
        2137445229,
        3246761681,
        1991187533,
        1350538401,
        3163436477,
        3777078501,
        15154065,
        3246761681,
        3246761681,
        2182505649,
        2299221005,
        2226255845,
        31944109,
        1234826737,
        1658352185,
        2017474833,
        214928565,
        511881315,
        2580209293,
        429836273,
        3784353521,
        2329054233,
        2064810737,
        2531122171,
        487316829,
        3997075201,
        25459077,
        3295820737,
        4106166677,
        2292204497,
        4020041089,
        684243693,
        3777078501,
        670857137,
        387317581,
    };
    for (expected, 0..) |value, index| check(@src(), clonewars_zig_wire_abi(@intCast(index)) == value);
    check(@src(), clonewars_zig_wire_abi(expected.len) == 0);
}

fn sdkSpawnWire() void {
    const sites = @import("tick_sites.zig");
    const validation = @import("tick_validation.zig");
    var gates = [_]p.SyncTickGate{
        .{ .site = sites.SDK_SPAWN, .clock = 42, .value = 184 },
        .{ .site = sites.SDK_SPAWN + 1, .clock = 42, .value = @bitCast(@as(f32, 1.6)) },
        .{ .site = sites.SDK_SPAWN + 2, .clock = 42, .value = @bitCast(@as(f32, 0.1)) },
        .{ .site = sites.SDK_SPAWN + 3, .clock = 42, .value = @bitCast(@as(f32, 0.25)) },
        .{ .site = sites.SDK_SPAWN_RESULT, .clock = 42, .value = 1 },
    };
    check(@src(), validation.streamValid(&gates));
    check(@src(), !validation.streamValid(gates[0..3]));
    gates[0].value = 600;
    check(@src(), !validation.streamValid(&gates));
    gates[0].value = 184;
    gates[1].value = 0x7f800000;
    check(@src(), !validation.streamValid(&gates));

    var collider = [_]p.SyncTickGate{
        .{ .site = sites.SDK_COLLIDER, .clock = 42, .value = 0x97c4f3c4 },
        .{ .site = sites.SDK_COLLIDER + 1, .clock = 42, .value = 0x1b132d05 },
        .{ .site = sites.SDK_COLLIDER + 2, .clock = 42, .value = 1 },
    };
    check(@src(), validation.streamValid(&collider));
    check(@src(), !validation.streamValid(collider[0..2]));
    collider[2].value = 2;
    check(@src(), !validation.streamValid(&collider));
    collider[2].value = 0;
    check(@src(), validation.streamValid(&collider));
    collider[0].value = 0;
    collider[1].value = 0;
    check(@src(), !validation.streamValid(&collider));

    var environment = [_]p.SyncTickGate{
        .{ .site = sites.SDK_ENVIRONMENT, .clock = 47, .value = 0x97c4f3c4 },
        .{ .site = sites.SDK_ENVIRONMENT + 1, .clock = 47, .value = 0x1b132d05 },
        .{ .site = sites.SDK_ENVIRONMENT + 2, .clock = 47, .value = 17 },
        .{ .site = sites.SDK_ENVIRONMENT + 3, .clock = 47, .value = @bitCast(@as(f32, 1.25)) },
        .{ .site = sites.SDK_ENVIRONMENT + 4, .clock = 47, .value = @bitCast(@as(f32, 0.35)) },
        .{ .site = sites.SDK_ENVIRONMENT + 5, .clock = 47, .value = @bitCast(@as(f32, 3.75)) },
        .{ .site = sites.SDK_ENVIRONMENT + 6, .clock = 47, .value = 1 },
    };
    check(@src(), validation.streamValid(&environment));
    check(@src(), !validation.streamValid(environment[0..6]));
    environment[2].value = 0;
    check(@src(), !validation.streamValid(&environment));
    environment[2].value = 17;
    environment[4].value = 0x7f800000;
    check(@src(), !validation.streamValid(&environment));
}
