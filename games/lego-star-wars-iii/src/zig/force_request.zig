const p = @import("protocol.zig");
const s = @import("cadence_state.zig");

pub extern fn force_request_eligible_thunk() void;
pub extern fn force_request_begin_thunk() void;
pub extern fn force_request_action_thunk() void;
pub extern fn force_request_available_thunk() void;
pub extern fn force_request_first_target_thunk() void;
pub extern fn force_release_expired_thunk() void;
pub extern fn force_throw_admission_thunk() void;
export var force_release_expired_continue: usize = 0x84adcf;
export var force_release_wait: usize = 0x84b298;
export var force_request_eligible_continue: usize = 0x84bc9d;
export var force_request_action_continue: usize = 0x84bcd9;
export var force_request_available_continue: usize = 0x84bd03;
export var force_request_eligible_skip: usize = 0x84be6e;
export const force_request_begin_continue: usize = 0x84b305;
export const force_request_begin_new: usize = 0x84bc4b;
export var force_request_available_skip: usize = 0x84bd31;
export const force_request_first_target_continue: usize = 0x84bd13;
export const force_request_first_target_skip: usize = 0x84bd21;
pub export var clonewars_force_eligibility_debug: [5][4]u32 = @splat(@splat(0));
pub export var clonewars_landing_force_request_debug: [4]u32 = @splat(0);

const Stage = enum(u16) { area, action, available, release_expired, first_target, throw_admission, landing_request };
fn landingPlayer(actor: usize, level: i32, character: u16) bool {
    return level == 37 and (character == 197 or character == 198) and
        (actor == s.read(usize, 0xfb4940) or actor == s.read(usize, 0xfb4944));
}

pub export fn force_request_begin(actor: usize) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    var lease: s.Lease = undefined;
    if (!s.ready(&lease) or s.journal.host != 0 or !s.valid(actor, 0x1440) or s.read(u16, actor + 0xdc0) != 184 or
        s.read(u32, actor + 0x50) & 0x200 == 0) return 0;
    const gate = @import("cadence_gate.zig");
    const clock = s.read(u32, 0xfb4b6c);
    if (gate.labForceRequestAdmission(clock)) |owner| {
        if (s.entities_resolve_reference(&owner) != actor or !s.live(&lease)) return 0;
        if (gate.labForceRequestOwner(clock) != null) return 1;
        if (gate.labForceRequestFollowedByCompanion(clock)) return -1;
    }
    return if (gate.labCompanionMovesWithoutForceRequest(clock)) -1 else 0;
}

pub export fn force_request_entry(actor: usize, native_new: c_int) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    var lease: s.Lease = undefined;
    if (s.ready(&lease) and s.valid(actor, 0x1440) and s.read(u32, actor + 0x50) & 0x200 != 0 and
        landingPlayer(actor, s.journal.frame.?.level, s.read(u16, actor + 0xdc0)))
    {
        if (s.journal.host == 0) skipEmptyLandingSearch(&lease, actor);
        const new = @import("cadence_gate.zig").apply(actor, p.SYNC_ACTOR_FORCE_ELIGIBILITY, @backingInt(Stage.landing_request), 0, native_new, null, &clonewars_landing_force_request_debug);
        return if (!s.live(&lease)) 0 else if (new != 0) 1 else -1;
    }
    return force_request_begin(actor);
}

fn skipEmptyLandingSearch(lease: *const s.Lease, actor: usize) void {
    const frame = s.journal.frame.?;
    const cursor = s.fire_task_cursor;
    if (cursor + 1 >= frame.fire_task_gate_count) return;
    const search = &frame.fire_task_gates[cursor];
    const request = &frame.fire_task_gates[cursor + 1];
    if (search.kind != p.SYNC_ACTOR_FORCE_ELIGIBILITY or search.flags != @backingInt(p.SyncForceLocomoteStage.owner) or
        search.action != 0 or search.value != 0 or search.payload.force_locomote.clock != s.read(u32, 0xfb4b6c) or
        request.kind != p.SYNC_ACTOR_FORCE_ELIGIBILITY or request.flags != @backingInt(Stage.landing_request) or request.action != 0 or
        search.slot != request.slot or search.generation != request.generation) return;
    if (s.entities_resolve_reference(&s.reference(request)) == actor and s.live(lease)) s.fire_task_cursor += 1;
}

pub fn landingRequestWithoutBuild(lease: *const s.Lease, actor: usize, stage: u32, clock: u32) bool {
    const frame = s.journal.frame.?;
    const cursor = s.fire_task_cursor;
    if (s.journal.host != 0 or stage < 4 or cursor == 0 or cursor + 2 >= frame.fire_task_gate_count or
        !landingPlayer(actor, frame.level, s.read(u16, actor + 0xdc0))) return false;
    const motion = &frame.fire_task_gates[cursor - 1];
    if (motion.kind != p.SYNC_ACTOR_CHARACTER_MOTION or motion.payload.character_motion.clock != clock) return false;
    for ([_]Stage{ .landing_request, .area, .action }, [_]c_int{ 1, 1, 0 }, frame.fire_task_gates[cursor .. cursor + 3]) |flag, value, *entry| {
        if (entry.kind != p.SYNC_ACTOR_FORCE_ELIGIBILITY or entry.flags != @backingInt(flag) or entry.action != 0 or entry.value != value or
            entry.slot != motion.slot or entry.generation != motion.generation) return false;
    }
    for (frame.fire_task_gates[cursor + 3 .. frame.fire_task_gate_count]) |*entry| {
        if (entry.kind == p.SYNC_ACTOR_SPELLIT_ADMISSION and entry.slot == motion.slot and
            entry.generation == motion.generation and entry.payload.state.repeat == clock) return false;
    }
    return s.entities_resolve_reference(&s.reference(motion)) == actor and s.live(lease);
}

pub fn eligible(actor: usize, stage: Stage, local: bool) bool {
    var lease: s.Lease = undefined;
    if (!s.ready(&lease) or !s.valid(actor, 0x1440) or s.read(u32, actor + 0x50) & 0x200 == 0) return local;
    const level = s.journal.frame.?.level;
    const character = s.read(u16, actor + 0xdc0);
    const upper_corridor = level == 71 and character == 181 and s.read(f32, actor + 0x28) > 5.5;
    const landing = landingPlayer(actor, level, character);
    if (level != 64 and !(level == 73 and character == 184) and !upper_corridor and !landing) return local;
    if (stage == .first_target and (level == 64 or landing)) return local;
    const index = @backingInt(stage);
    return @import("cadence_gate.zig").apply(actor, p.SYNC_ACTOR_FORCE_ELIGIBILITY, index, 0, @intFromBool(local), null, &clonewars_force_eligibility_debug[index]) != 0;
}

export fn force_request_eligible(actor: usize, _: u32) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    const native: *const fn (usize, usize) callconv(.c) u8 = @ptrFromInt(0x8ce9f0);
    const local = s.read(u8, actor + 0x56) != 0 or native(s.read(usize, 0xfb4a20), actor) != 0;
    return @intFromBool(eligible(actor, .area, local));
}

export fn force_request_action(actor: usize, _: u32) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    const action: i32 = s.read(i16, actor + 0x2f4);
    const table = s.read(usize, 0xe75ef8);
    const offset: usize = @bitCast(@as(isize, action) * 16);
    const local = action == -1 or s.read(u32, table +% offset +% 8) & 4 != 0 or
        action == s.read(i32, 0xe6aecc) or action == s.read(i32, 0xe6aed0);
    return @intFromBool(eligible(actor, .action, local));
}

export fn force_request_available(actor: usize, local: u32) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    return @intFromBool(eligible(actor, .available, local != 0));
}

pub export fn force_request_first_target(actor: usize, target: usize) usize {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    var lease: s.Lease = undefined;
    if (!s.ready(&lease)) return target;
    const level = s.journal.frame.?.level;
    if (s.valid(actor, 0x1440) and s.read(u32, actor + 0x50) & 0x200 != 0 and
        ((level == 73 and s.read(u16, actor + 0xdc0) == 184) or
            (level == 71 and s.read(u16, actor + 0xdc0) == 181 and s.read(f32, actor + 0x28) > 5.5)))
    {
        const primary = @import("force_primary_target.zig");
        const clock = s.read(u32, 0xfb4b6c);
        const local_target = if (primary.usable(target)) target else 0;
        var reference: primary.Target = if (s.journal.host != 0) primary.describe(local_target, clock) else .{ .clock = clock };
        const index = @backingInt(Stage.first_target);
        const accepted = @import("cadence_gate.zig").apply(actor, p.SYNC_ACTOR_FORCE_ELIGIBILITY, index, 0, @intFromBool(local_target != 0), @ptrCast(&reference), &clonewars_force_eligibility_debug[index]);
        if (accepted == 0 or !s.live(&lease)) return 0;
        if (s.journal.host != 0) return local_target;
        if (local_target != 0 and (reference.kind == .none or reference.kind == .unbound)) return local_target;
        const expected = primary.resolve(reference);
        if (primary.usable(expected) and s.live(&lease)) return expected;
    } else {
        if (!eligible(actor, .first_target, target != 0)) return 0;
        if (target != 0) return target;
    }
    if (s.live(&lease)) {
        s.journal.failed = 11;
        s.failed(&lease, actor, null, 11);
    }
    return 0;
}

pub export fn force_release_expired(actor: usize, status: u32) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    const expired: c_int = @intFromBool(status & 0x100 == 0);
    var lease: s.Lease = undefined;
    if (!s.ready(&lease) or !s.valid(actor, 0x1440)) return expired;
    const level = s.journal.frame.?.level;
    if (level != 7 and level != 71 and level != 73 and level != 74) return expired;
    const character = s.read(u16, actor + 0xdc0);
    if (character != 321 and character != 333) return expired;
    if ((level == 74 or (level == 73 and character == 321) or level == 71) and
        s.journal.host == 0 and s.fire_task_cursor != 0)
    {
        const frame = s.journal.frame.?;
        const cursor = s.fire_task_cursor;
        const last = &frame.fire_task_gates[cursor - 1];
        const previous = if (cursor >= 2 and last.kind == p.SYNC_FIRE_ATTACK_SUPPORT)
            &frame.fire_task_gates[cursor - 2]
        else
            last;
        if (cursor < frame.fire_task_gate_count and previous.kind == p.SYNC_ACTOR_CHARACTER_MOTION and
            previous.slot == last.slot and previous.generation == last.generation and
            previous.payload.character_motion.clock == s.read(u32, 0xfb4b6c))
        {
            const next = &frame.fire_task_gates[cursor];
            const identity = s.reference(previous);
            if (next.kind == p.SYNC_ACTOR_CHARACTER_MOTION and next.slot != previous.slot and
                next.payload.character_motion.clock == previous.payload.character_motion.clock and
                s.entities_resolve_reference(&identity) == actor and s.live(&lease)) return 0;
        }
    }
    const stage = @backingInt(Stage.release_expired);
    return @import("cadence_gate.zig").apply(actor, p.SYNC_ACTOR_FORCE_ELIGIBILITY, stage, 0, expired, null, &clonewars_force_eligibility_debug[stage]);
}

export const force_throw_continue: usize = 0x7bf8d9;
export const force_throw_decline: usize = 0x7bf8a8;
pub export var clonewars_force_throw_debug: [4]u32 = @splat(0);

pub export fn force_throw_admission(actor: usize, caster: usize, status: u32) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    const accepted: c_int = @intFromBool(@popCount(status & 0x500) == 1);
    var lease: s.Lease = undefined;
    if (!s.ready(&lease) or !s.valid(actor, 0x1440) or !s.valid(caster, 0x1440) or
        s.read(u32, caster + 0x50) & 0x200 == 0) return accepted;
    const caster_type = s.read(u16, caster + 0xdc0);
    const level = s.journal.frame.?.level;
    const lift = level == 74 and caster_type == 181 and s.read(f32, caster + 0x24) > 35;
    const scoped = (level == 71 and caster_type == 181 and s.read(f32, caster + 0x28) > 5.5) or
        (level == 73 and caster_type == 184 and s.read(f32, caster + 0x2c) > 32) or lift;
    if (!scoped) return accepted;
    const character = s.read(u16, actor + 0xdc0);
    if (character != 321 and character != 333) return accepted;
    const stage = @backingInt(Stage.throw_admission);
    const frame = s.journal.frame.?;
    var context = [4]u32{ s.read(u32, 0xfb4b6c), 0, 0, 0 };
    if (s.journal.host != 0) {
        if (accepted == 0) return 0;
    } else {
        const cursor = s.fire_task_cursor;
        if (cursor >= frame.fire_task_gate_count) return 0;
        const entry = &frame.fire_task_gates[cursor];
        if (entry.kind != p.SYNC_ACTOR_FORCE_ELIGIBILITY or entry.flags != stage) return 0;
        const identity = s.reference(entry);
        if (s.entities_resolve_reference(&identity) != actor or !s.live(&lease)) return 0;
    }
    return @import("cadence_gate.zig").apply(actor, p.SYNC_ACTOR_FORCE_ELIGIBILITY, stage, 0, accepted, @ptrCast(&context), &clonewars_force_throw_debug);
}

fn bridge(comptime label: []const u8, comptime skip: []const u8, comptime replay: []const u8) []const u8 {
    return ".text\n.globl _" ++ label ++ "_thunk\n_" ++ label ++ "_thunk:\n" ++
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
        \\    subl $8,%esp
        \\    pushl 28(%edx)
        \\    pushl 4(%edx)
    ++ "\n    call _" ++ label ++ "\n" ++
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    testl %eax,%eax
        \\    jz 1f
        \\    popal
        \\    popfl
    ++ "\n" ++ replay ++ "\n    jmp *_" ++ label ++ "_continue\n" ++
        \\1:  popal
        \\    popfl
    ++ "\n    jmp *_" ++ skip ++ "\n";
}

comptime {
    asm (bridge("force_request_eligible", "force_request_eligible_skip", ""));
    asm (bridge("force_request_action", "force_request_eligible_skip", ""));
    asm (bridge("force_request_available", "force_request_available_skip", "movl (%ebx),%eax"));
    asm (
        \\.text
        \\.globl _force_request_begin_thunk
        \\_force_request_begin_thunk:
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
        \\    subl $8,%esp
        \\    movl 20(%edx),%eax
        \\    cmpl 24(%edx),%eax
        \\    setne %al
        \\    movzbl %al,%eax
        \\    pushl %eax
        \\    pushl 4(%edx)
        \\    call _force_request_entry
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    testl %eax,%eax
        \\    jg 2f
        \\    jl 4f
        \\    popal
        \\    popfl
        \\    cmpl %ecx,%edx
        \\    jne 3f
        \\    jmp *_force_request_begin_continue
        \\2:  popal
        \\    popfl
        \\3:  jmp *_force_request_begin_new
        \\4:  popal
        \\    popfl
        \\    jmp *_force_request_begin_continue
    );
    asm (
        \\.text
        \\.globl _force_request_first_target_thunk
        \\_force_request_first_target_thunk:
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
        \\    subl $8,%esp
        \\    pushl 28(%edx)
        \\    pushl 4(%edx)
        \\    cld
        \\    call _force_request_first_target
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    movl %eax,28(%esp)
        \\    testl %eax,%eax
        \\    jz 1f
        \\    popal
        \\    popfl
        \\    jmp *_force_request_first_target_skip
        \\1: popal
        \\    popfl
        \\    movl (%ebx),%eax
        \\    jmp *_force_request_first_target_continue
    );
    asm (bridge("force_release_expired", "force_release_wait", ""));
    asm (
        \\.text
        \\.globl _force_throw_admission_thunk
        \\_force_throw_admission_thunk:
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
        \\    pushl 28(%edx)
        \\    pushl 68(%edx)
        \\    movl 4(%edx),%eax
        \\    pushl 4(%eax)
        \\    call _force_throw_admission
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    testl %eax,%eax
        \\    jz 1f
        \\    popal
        \\    popfl
        \\    jmp *_force_throw_continue
        \\1:  popal
        \\    popfl
        \\    jmp *_force_throw_decline
    );
}
