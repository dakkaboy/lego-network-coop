const std = @import("std");
const s = @import("cadence_state.zig");
const p = @import("protocol.zig");

pub extern fn force_query_observe_thunk() void;
export var force_query_original: usize = 0x7f80e0;
pub export var clonewars_force_query_history: [257]u32 = @splat(0);
pub export var clonewars_blue_shadow_force_queries: [321]u32 = @splat(0);
const Scan = struct {
    lease: s.Lease,
    start: u32,
    query: p.SyncForceQueryState,
};
threadlocal var force_scan: ?Scan = null;

pub export fn finish_empty_force_scan(result: usize) void {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    const scan = force_scan orelse return;
    force_scan = null;
    if (result != 0 or !s.live(&scan.lease) or s.journal.failed != 0 or s.read(u32, 0xfb4b6c) != scan.query.clock) return;
    const frame = s.journal.frame.?;
    if (scan.start >= frame.fire_task_gate_count) return;
    // The target search returned null, and every record belongs to its visibility-only scan.
    const records = frame.fire_task_gates[scan.start..frame.fire_task_gate_count];
    for (records) |*entry| {
        if (entry.kind != p.SYNC_ACTOR_FORCE_VISIBILITY) return;
        const query = &entry.payload.force;
        if (query.caster_slot != scan.query.caster_slot or query.caster_generation != scan.query.caster_generation or
            query.mode != scan.query.mode or query.clock != scan.query.clock) return;
    }
    @memset(records, std.mem.zeroes(p.SyncFireTaskGate));
    frame.fire_task_gate_count = scan.start;
}

pub export fn force_query_observe(caster: usize, mode: u32, caller: usize) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    var lease: s.Lease = undefined;
    // A nested native search invalidates the outer span.
    const nested = force_scan != null;
    force_scan = null;
    if (!s.ready(&lease) or !s.valid(caster, 0x1440)) return 0;
    const frame = s.journal.frame.?;
    const character = s.read(u16, caster + 0xdc0);
    const player_one = s.read(usize, 0xfb4940);
    const player_two = s.read(usize, 0xfb4944);
    const geonosis_player = frame.level == 79 and ((character == 209 and player_one == caster) or (character == 197 and player_two == caster));
    const resolute_player = frame.level == 3 and character == 197 and player_one == caster;
    const lair_free_play = (frame.level == 34 or frame.level == 35) and (player_one == caster or player_two == caster) and
        s.read(u32, 0xfb4c94) != 0;
    const lair_scan = lair_free_play and (frame.level == 35 or
        (@abs(s.read(f32, caster + 0x24)) < 1.5 and s.read(f32, caster + 0x2c) > 2.8 and s.read(f32, caster + 0x2c) < 3.95));
    const lair_boss_player = frame.level == 36 and (character == 197 or character == 198) and
        (caster == player_one or caster == player_two);
    const lair_boss_scan = lair_boss_player and s.read(f32, caster + 0x24) > -33 and s.read(f32, caster + 0x24) < -25 and
        s.read(f32, caster + 0x2c) > -19.2 and s.read(f32, caster + 0x2c) < -11.3;
    if (!nested and s.journal.host != 0 and (geonosis_player or resolute_player or lair_scan or lair_boss_scan) and (mode == 1 or mode == 2)) {
        var query: p.SyncForceQueryState = .{
            .caster_slot = 0,
            .caster_generation = 0,
            .mode = mode,
            .clock = s.read(u32, 0xfb4b6c),
            .reserved = @splat(0),
        };
        if (s.entities_observed_identity(caster, &query.caster_slot, &query.caster_generation) != 0 and s.live(&lease)) {
            force_scan = .{ .lease = lease, .start = frame.fire_task_gate_count, .query = query };
            return 1;
        }
    }
    if ((frame.level == 73 and character == 184) or
        (frame.level == 71 and character == 181 and s.read(f32, caster + 0x28) > 5.5))
    {
        const controller = s.read(usize, caster + 0x6cc);
        const flags = if (s.valid(controller, 0x5d)) @as(u32, s.read(u8, controller + 0x5c)) else 0xffffffff;
        const history = &clonewars_blue_shadow_force_queries;
        const count = history[0];
        history[1 + count % 32 * 10 ..][0..10].* = .{
            frame.epoch,                                      frame.sequence,              s.read(u32, 0xfb4b6c), @truncate(caster),
            mode,                                             @truncate(caller),           s.fire_task_cursor,    flags,
            @intFromBool(s.read(usize, caster + 0x758) != 0), s.read(u16, caster + 0x2f4),
        };
        history[0] = count +% 1;
    }
    if (frame.level != 64) return 0;
    const count = clonewars_force_query_history[0];
    const record = clonewars_force_query_history[1 + count % 32 * 8 ..][0..8];
    record.* = .{ frame.epoch, frame.sequence, s.read(u32, 0xfb4b6c), @truncate(caster), s.read(u16, caster + 0xdc0), mode, @truncate(caller), s.fire_task_cursor };
    clonewars_force_query_history[0] = count +% 1;
    return 0;
}

comptime {
    asm (
        \\.text
        \\.globl _force_query_observe_thunk
        \\_force_query_observe_thunk:
        \\    pushfl
        \\    pushal
        \\    movl %esp,%edx
        \\    subl $544,%esp
        \\    andl $-16,%esp
        \\    movl %edx,512(%esp)
        \\    fxsave (%esp)
        \\    fninit
        \\    movl $0x1f80,516(%esp)
        \\    ldmxcsr 516(%esp)
        \\    cld
        \\    subl $4,%esp
        \\    pushl 4(%ebp)
        \\    pushl 44(%edx)
        \\    pushl 40(%edx)
        \\    call _force_query_observe
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    testl %eax,%eax
        \\    jnz 1f
        \\    popal
        \\    popfl
        \\    jmp *_force_query_original
        \\1:
        \\    popal
        \\    popfl
        \\    pushl 8(%esp)
        \\    pushl 8(%esp)
        \\    call *_force_query_original
        \\    pushfl
        \\    pushal
        \\    movl %esp,%edx
        \\    subl $544,%esp
        \\    andl $-16,%esp
        \\    movl %edx,512(%esp)
        \\    fxsave (%esp)
        \\    fninit
        \\    movl $0x1f80,516(%esp)
        \\    ldmxcsr 516(%esp)
        \\    cld
        \\    subl $12,%esp
        \\    pushl 28(%edx)
        \\    call _finish_empty_force_scan
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    popal
        \\    popfl
        \\    ret $8
    );
}
