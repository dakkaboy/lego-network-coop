const std = @import("std");
const p = @import("protocol.zig");
const s = @import("cadence_state.zig");
pub export var clonewars_spellit_admission_debug: [4]u32 = @splat(0);
pub export var clonewars_spellit_eligibility_debug: [10]u32 = @splat(0);
pub export var clonewars_spellit_manager_debug: [10]u32 = @splat(0);
pub export var clonewars_rookies_spellit_skip_count: u32 = 0;

pub export fn spellit_action100_skip_required(actor: usize, native_skip: u32) u32 {
    if (native_skip != 0) return @intFromBool(spellit_action100_admitted(actor) == 0);
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    var op: s.Lease = undefined;
    if (!s.ready(&op) or s.journal.host != 0) return 0;
    const frame = s.journal.frame.?;
    const cursor = s.fire_task_cursor;
    if (frame.level != 16 or cursor == 0 or cursor >= frame.fire_task_gate_count or
        (actor != s.read(usize, 0xfb4940) and actor != s.read(usize, 0xfb4944)) or !s.valid(actor, 0x1440) or
        s.read(i32, 0xe6afb8) != 100) return 0;
    const action = s.read(u16, actor + 0x2f4);
    if (action != 10 and action != 0xffff) return 0;
    const character = s.read(i16, actor + 0xdc0);
    if (character != 156 and character != 160) return 0;
    const previous = &frame.fire_task_gates[cursor - 1];
    const next = &frame.fire_task_gates[cursor];
    const clock = s.read(u32, 0xfb4b6c);
    if (previous.kind != p.SYNC_ACTOR_CHARACTER_MOTION or previous.character != character or previous.payload.character_motion.clock != clock or
        next.kind != p.SYNC_ACTOR_CHARACTER_MOTION or next.slot == previous.slot or next.payload.character_motion.clock != clock) return 0;
    if (s.entities_resolve_reference(&s.reference(previous)) != actor or !s.live(&op)) return 0;
    const next_actor = s.entities_resolve_reference(&s.reference(next));
    if (!s.live(&op) or next_actor == actor or !s.valid(next_actor, 0x1440) or s.read(i16, next_actor + 0xdc0) != next.character) return 0;
    // At action 100 the host skips the manager and moves on to the next actor.
    for (frame.fire_task_gates[cursor..frame.fire_task_gate_count]) |*entry| {
        if (entry.kind == p.SYNC_ACTOR_SPELLIT_ADMISSION and entry.flags >= 4 and entry.slot == previous.slot and
            entry.generation == previous.generation and entry.payload.state.repeat == clock) return 0;
    }
    clonewars_rookies_spellit_skip_count +%= 1;
    return 1;
}

pub export fn spellit_action100_admitted(actor: usize) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    var op: s.Lease = undefined;
    if (!s.ready(&op) or s.journal.host != 0) return 0;
    const frame = s.journal.frame.?;
    const cursor = s.fire_task_cursor;
    if (cursor == 0 or !s.valid(actor, 0x1440) or s.read(i16, actor + 0x2f4) != 100 or s.read(i32, 0xe6afb8) != 100) return 0;
    const character = s.read(i16, actor + 0xdc0);
    const clock = s.read(u32, 0xfb4b6c);
    const previous = &frame.fire_task_gates[cursor - 1];
    if (previous.kind != p.SYNC_ACTOR_CHARACTER_MOTION or previous.character != character or previous.payload.character_motion.clock != clock) return 0;
    const identity = s.reference(previous);
    const outcomes: []const c_int = switch (frame.level) {
        24 => if (character == 176 and actor == s.read(usize, 0xfb4944)) &.{ 0, 1, 1 } else return 0,
        74 => blk: {
            if (character != 188 or actor != s.read(usize, 0xfb4940)) return 0;
            const x = s.read(f32, actor + 0x24);
            const z = s.read(f32, actor + 0x2c);
            if (x < -7 and z > 13 and frame.fire_task_gate_count == cursor + 4) break :blk &.{ 0, 1, 0, 0 };
            if (!(x < -17 and z > 24) or cursor + 8 >= frame.fire_task_gate_count) return 0;
            const query = &frame.fire_task_gates[cursor + 5];
            const partner = &frame.fire_task_gates[cursor + 6];
            if (query.kind != p.SYNC_ACTOR_SPELLIT_QUERY or query.value != 0 or
                query.payload.spellit.clock != clock or query.payload.spellit.manager_class != 0x84c2ac or
                query.payload.spellit.caller_site != 0x457f0a or s.early_actor_gates.isSet(cursor + 5) or
                !@import("validation.zig").equal(&identity, &s.reference(query))) return 0;
            const obi_wan = s.read(usize, 0xfb4944);
            if (partner.kind != p.SYNC_ACTOR_CHARACTER_MOTION or partner.character != 181 or partner.slot == previous.slot or
                partner.payload.character_motion.clock != clock or
                !@import("cadence_gate.zig").followedByManagerChecks(frame, cursor + 6, partner, clock, 1) or
                obi_wan == 0 or s.entities_resolve_reference(&s.reference(partner)) != obi_wan) return 0;
            break :blk &.{ 0, 1, 1, 0, 1 };
        },
        else => return 0,
    };
    if (cursor + outcomes.len > frame.fire_task_gate_count) return 0;
    const stages: []const u16 = if (outcomes.len == 5) &.{ 4, 5, 2, 0, 1 } else &.{ 4, 5, 2, 3 };
    for (stages[0..outcomes.len], outcomes, cursor..) |stage, outcome, index| {
        const entry = &frame.fire_task_gates[index];
        const kind: u16 = if (stage < 2) 0x24 else 0;
        if (s.early_actor_gates.isSet(index) or entry.kind != p.SYNC_ACTOR_SPELLIT_ADMISSION or entry.flags != stage or entry.action != kind or
            entry.value != outcome or entry.payload.state.repeat != clock or
            !@import("validation.zig").equal(&identity, &s.reference(entry))) return 0;
    }
    return @intFromBool(s.entities_resolve_reference(&identity) == actor and s.live(&op));
}

fn missingManagerStage(op: *const s.Lease, actor: usize, stage: u32, clock: u32) bool {
    const frame = s.journal.frame.?;
    const cursor = s.fire_task_cursor;
    if (s.journal.host != 0 or (frame.level != 24 and frame.level != 71 and frame.level != 74) or
        stage < 4 or cursor == 0 or cursor > frame.fire_task_gate_count) return false;
    const previous = &frame.fire_task_gates[cursor - 1];
    if (previous.kind != p.SYNC_ACTOR_CHARACTER_MOTION or previous.payload.character_motion.clock != clock) return false;
    const character = s.read(u16, actor + 0xdc0);
    if (cursor == frame.fire_task_gate_count) {
        if (cursor < 2 or previous.character != character) return false;
        const first_player = s.read(usize, 0xfb4940);
        const second_player = s.read(usize, 0xfb4944);
        if (frame.level == 74 and character == 188 and actor == first_player and cursor >= 4 and
            s.valid(second_player, 0x1440) and s.read(u16, second_player + 0xdc0) == 181 and
            s.read(f32, actor + 0x24) < -7 and s.read(f32, actor + 0x2c) > 13)
        {
            const anakin = &frame.fire_task_gates[cursor - 4];
            if (anakin.kind != p.SYNC_ACTOR_CHARACTER_MOTION or anakin.character != 184 or
                anakin.payload.character_motion.clock != clock or anakin.slot == previous.slot) return false;
            for (frame.fire_task_gates[cursor - 3 .. cursor - 1], 4..) |entry, part| {
                if (entry.kind != p.SYNC_ACTOR_SPELLIT_ADMISSION or entry.flags != part or entry.action != 0 or entry.value != 0 or
                    entry.slot != anakin.slot or entry.generation != anakin.generation or entry.payload.state.repeat != clock) return false;
            }
            return s.entities_resolve_reference(&s.reference(previous)) == actor and s.live(op);
        }
        if (actor != second_player) return false;
        const query = &frame.fire_task_gates[cursor - 2];
        if (frame.level == 71) {
            // The corridor panel can leave a trailing manager check on Rex after the door has opened.
            if (character != 156 or query.kind != p.SYNC_ACTOR_SPELLIT_ADMISSION or query.character != 191 or
                query.flags != 5 or query.action != 0 or query.value != 0 or query.payload.state.repeat != clock or
                query.slot == previous.slot or !(s.read(f32, actor + 0x24) > 1 and s.read(f32, actor + 0x2c) > 15)) return false;
            return s.entities_resolve_reference(&s.reference(previous)) == actor and s.live(op);
        }
        if (frame.level != 74 or character != 188) return false;
        if (query.kind != p.SYNC_ACTOR_SPELLIT_QUERY or query.character != 199 or query.payload.state.repeat != clock or query.slot == previous.slot) return false;
        const padme = s.reference(previous);
        const jar_jar = s.reference(query);
        // In the bomb room the host may finish the tick with Padme's motion after Jar Jar's query.
        return first_player != 0 and s.entities_resolve_reference(&padme) == actor and
            s.entities_resolve_reference(&jar_jar) == first_player and s.live(op);
    }
    const next = &frame.fire_task_gates[cursor];
    if (previous.slot == next.slot) return false;
    const player_one = s.read(usize, 0xfb4940);
    const player_two = s.read(usize, 0xfb4944);
    if (frame.level == 71) {
        if (stage > 5 or actor != player_two or character != 156 or previous.character != 156 or
            !(s.read(f32, actor + 0x2c) > 18.5) or next.kind != p.SYNC_ACTOR_CHARACTER_MOTION or
            next.character != 181 or next.payload.character_motion.clock != clock or cursor + 2 >= frame.fire_task_gate_count) return false;
        for (frame.fire_task_gates[cursor + 1 .. cursor + 3], 4..) |entry, part| {
            if (entry.kind != p.SYNC_ACTOR_SPELLIT_ADMISSION or entry.flags != part or entry.action != 0 or entry.value != 1 or
                entry.slot != next.slot or entry.generation != next.generation or entry.payload.state.repeat != clock) return false;
        }
        return player_one != 0 and s.entities_resolve_reference(&s.reference(previous)) == actor and
            s.entities_resolve_reference(&s.reference(next)) == player_one and s.live(op);
    }
    const partner = if (actor == player_one) player_two else if (actor == player_two) player_one else 0;
    const garden = s.read(f32, actor + 0x24) < (if (actor == player_one) @as(f32, -6) else -7) and
        s.read(f32, actor + 0x2c) > 13;
    const motion_order = if (frame.level == 74)
        character == 188 and (next.character == 199 or (next.character == 181 and
            garden and partner != 0 and s.entities_resolve_reference(&s.reference(next)) == partner) or
            (next.character == 184 and actor == player_one and s.valid(player_two, 0x1440) and s.read(i16, player_two + 0xdc0) == 181 and
                garden))
    else
        character == 176;
    const next_motion = motion_order and next.kind == p.SYNC_ACTOR_CHARACTER_MOTION and next.payload.character_motion.clock == clock;
    const next_tick = frame.level == 24 and character == 138 and next.kind == p.SYNC_ACTOR_RTS_COMPETITOR and next.payload.competitor.clock == clock +% 1;
    if (!next_motion and !next_tick) return false;
    const identity = s.reference(previous);
    if (s.entities_resolve_reference(&identity) != actor or !s.live(op)) return false;
    // The host moved on after this actor's motion without a manager update.
    for (frame.fire_task_gates[cursor..frame.fire_task_gate_count]) |entry| {
        if (entry.kind == p.SYNC_ACTOR_SPELLIT_ADMISSION and entry.flags >= 4 and entry.slot == previous.slot and
            entry.generation == previous.generation and entry.payload.state.repeat == clock) return false;
    }
    return true;
}

fn absentSwampBuildEligibility(op: *const s.Lease, actor: usize, stage: u32, clock: u32) bool {
    const frame = s.journal.frame.?;
    const cursor = s.fire_task_cursor;
    if (s.journal.host != 0 or frame.level != 70 or stage != 3 or cursor == 0 or
        cursor != frame.fire_task_gate_count or actor != s.read(usize, 0xfb4944) or
        s.read(i16, actor + 0xdc0) != 156) return false;
    const last = &frame.fire_task_gates[cursor - 1];
    if (last.kind != p.SYNC_ACTOR_CHARACTER_MOTION or last.character != 156 or
        last.payload.character_motion.clock != clock) return false;
    const identity = s.reference(last);
    return s.entities_resolve_reference(&identity) == actor and s.live(op);
}

pub export fn cadence_spellit_admission(actor: usize, kind: u32, stage: u32, local: u32) u32 {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    var op: s.Lease = undefined;
    if (!s.ready(&op)) return local;
    const local_valid = if (stage == 0) local == 0 or local == actor +% 0xee4 or local == actor +% 0xeec or local == actor +% 0xef0 else local <= 1;
    const valid_kind = if (stage <= 1) kind == 0x24 or kind == 0x25 else kind == 0;
    if (stage > 5 or !valid_kind or !s.valid(actor, 0x1440) or !local_valid) {
        s.journal.failed = 20;
        s.failed(&op, actor, null, 20);
        return local;
    }
    var state = std.mem.zeroes(p.SyncFireTaskState);
    state.repeat = s.read(u32, 0xfb4b6c);
    if (missingManagerStage(&op, actor, stage, state.repeat) or absentSwampBuildEligibility(&op, actor, stage, state.repeat) or
        @import("force_request.zig").landingRequestWithoutBuild(&op, actor, stage, state.repeat)) return 0;
    const result = @import("cadence_gate.zig").apply(actor, p.SYNC_ACTOR_SPELLIT_ADMISSION, @intCast(stage), @intCast(kind), @intFromBool(local != 0), @ptrCast(&state), &clonewars_spellit_admission_debug);
    if (stage >= 2 and s.live(&op) and s.journal.failed == 0) {
        const debug = if (stage >= 4) &clonewars_spellit_manager_debug else &clonewars_spellit_eligibility_debug;
        const part = if (stage >= 4) stage - 4 else stage - 2;
        debug[part] +%= 1;
        if ((local != 0) != (result != 0)) {
            debug[part + 2] +%= 1;
            if (debug[4] == 0 and s.valid(actor, 0x1440)) debug[4..10].* = .{ state.repeat, stage, s.read(u16, actor + 0xdc0), s.read(u16, actor + 0x2f4), local, @intFromBool(result != 0) };
        }
    }
    return if ((local != 0) == (result != 0)) local else @bitCast(result);
}
