const std = @import("std");
const p = @import("protocol.zig");
const s = @import("cadence_state.zig");
const Reader = @import("memory_reader.zig").Reader;
const Hash = @import("fingerprint.zig").Hash;

pub extern fn force_locomote_owner_thunk() void;
pub extern fn force_locomote_node_thunk() void;
pub extern fn force_locomote_search_thunk() void;
export const force_locomote_owner_continue: usize = 0x866075;
export const force_locomote_node_continue: usize = 0x866095;
export const force_locomote_unavailable: usize = 0x8660c3;
export const force_locomote_search_continue: usize = 0x865c0c;
export const force_locomote_search_exit: usize = 0x86618f;
export const force_locomote_search_native: usize = 0x866058;
pub export var clonewars_force_locomote_debug: [2][4]u32 = @splat(@splat(0));
pub export var clonewars_force_locomote_retargets: [2]u32 = @splat(0);

const Stage = p.SyncForceLocomoteStage;

fn landingPlayer(caster: usize, level: i32) bool {
    if (level != 37 or !s.valid(caster, 0x1440) or
        (caster != s.read(usize, 0xfb4940) and caster != s.read(usize, 0xfb4944))) return false;
    const character = s.read(u16, caster + 0xdc0);
    return character == 197 or character == 198;
}

pub export fn force_locomote_search_required(caster: usize) c_int {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    var lease: s.Lease = undefined;
    if (!s.ready(&lease) or s.journal.host != 0 or !landingPlayer(caster, s.journal.frame.?.level) or
        s.read(u32, caster + 0x50) & 0x200 == 0) return 0;
    const frame = s.journal.frame.?;
    const cursor = s.fire_task_cursor;
    if (cursor + 1 >= frame.fire_task_gate_count) return 0;
    const clock = s.read(u32, 0xfb4b6c);
    const owner = &frame.fire_task_gates[cursor];
    const node = &frame.fire_task_gates[cursor + 1];
    if (owner.slot != node.slot or owner.generation != node.generation) return 0;
    for ([_]*const p.SyncFireTaskGate{ owner, node }, [_]Stage{ .owner, .node }) |entry, stage| {
        if (entry.kind != p.SYNC_ACTOR_FORCE_ELIGIBILITY or entry.flags != @backingInt(stage) or entry.action != 0 or
            entry.value != 1 or entry.payload.force_locomote.clock != clock) return 0;
    }
    // Both selections immediately precede the game's normal queue operation.
    return @intFromBool(s.entities_resolve_reference(&s.reference(owner)) == caster and s.live(&lease));
}

fn registryHead(read: *Reader) usize {
    const world = s.read(usize, 0xfb4a20);
    const registry = s.read(usize, 0xe90184);
    const provider = s.read(usize, 0xe901fc);
    if (!read.readable(world, 0x404) or !read.readable(registry, 0x2c) or !read.readable(provider, 0x3c)) return 0;
    const count = s.read(u32, registry + 0x28);
    const index = s.read(u32, provider + 0x38);
    const handle = s.read(usize, world + 0x400);
    if (count > 4096 or index >= count or !read.readable(handle, 4)) return 0;
    const table = s.read(usize, handle);
    if (!read.readable(table, count * 4)) return 0;
    const manager = s.read(usize, table + index * 4);
    return if (read.readable(manager, 0x28) and s.read(usize, manager) == 0xad9b0c) s.read(usize, manager + 0x24) else 0;
}

fn ownerKey(read: *Reader, owner: usize) ?[2]u32 {
    if (!read.readable(owner, 0x50) or s.read(usize, owner) != 0xada0ec) return null;
    var hash: Hash = .{};
    if (!hash.text(read, owner + 0x30, 32, true, true)) return null;
    return hash.words[0..2].*;
}

fn nodeKey(read: *Reader, owner: usize, node: usize) ?[2]u32 {
    if (!read.readable(node, 0x1c)) return null;
    const behavior = s.read(usize, node + 0x18);
    const model = s.read(usize, node + 8);
    if (!read.readable(behavior, 0x374) or s.read(usize, behavior) != 0xada2d0 or s.read(usize, behavior + 0x370) != owner or
        !read.readable(model, 0x40)) return null;
    const receiver = s.read(usize, model + 0x3c);
    if (!read.readable(receiver, 0x1a4)) return null;
    const body = s.read(usize, receiver + 0x1a0);
    if (!read.readable(body, 0x30) or s.read(usize, body + 0x28) != receiver) return null;
    var hash: Hash = .{};
    if (!hash.text(read, s.read(usize, body + 0x1c), 64, true, true)) return null;
    return hash.words[0..2].*;
}

fn nodeHead(read: *Reader, owner: usize) usize {
    if (!read.readable(owner, 0x84) or s.read(usize, owner) != 0xada0ec) return 0;
    const props = s.read(usize, owner + 0x80);
    return if (read.readable(props, 0x30)) s.read(usize, props + 0x2c) else 0;
}

fn resolve(read: *Reader, stage: Stage, owner: usize, key: [2]u32) usize {
    var current = if (stage == .owner) registryHead(read) else nodeHead(read, owner);
    const next: usize = if (stage == .owner) 0x24 else 4;
    var found: usize = 0;
    var remaining: usize = 4096;
    while (current != 0 and remaining != 0) : (remaining -= 1) {
        if (!read.readable(current +% next, 4)) return 0;
        const candidate = if (stage == .owner) ownerKey(read, current) else nodeKey(read, owner, current);
        if (candidate) |name| {
            if (std.meta.eql(name, key)) {
                if (found != 0) return 0;
                found = current;
            }
        }
        current = s.read(usize, current + next);
    }
    return if (current == 0) found else 0;
}

fn select(caster: usize, owner: usize, local: usize, stage: Stage) usize {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    var lease: s.Lease = undefined;
    if (!s.ready(&lease) or !landingPlayer(caster, s.journal.frame.?.level)) return local;
    var reader = Reader.init();
    var choice: p.SyncForceLocomoteChoice = .{ .clock = s.read(u32, 0xfb4b6c) };
    const index = @backingInt(stage) - @backingInt(Stage.owner);
    if (s.journal.host == 0 and stage == .owner) {
        const frame = s.journal.frame.?;
        const pending = frame.fire_task_gates[s.fire_task_cursor..frame.fire_task_gate_count];
        var slot: u32 = 0;
        var generation: u32 = 0;
        if (s.entities_observed_identity(caster, &slot, &generation) != 0 and s.live(&lease)) {
            // A guest may reach this search while the host is checking another Force action.
            for (pending) |*entry| {
                if (entry.kind == p.SYNC_ACTOR_FORCE_ELIGIBILITY and entry.flags == @backingInt(stage) and
                    entry.slot == slot and entry.generation == generation and entry.payload.force_locomote.clock == choice.clock) break;
            } else return 0;
        }
    }
    if (s.journal.host != 0 and local != 0) {
        choice.name = (if (stage == .owner) ownerKey(&reader, local) else nodeKey(&reader, owner, local)) orelse
            return reject(&lease, caster, index);
    }
    const selected = @import("cadence_gate.zig").apply(caster, p.SYNC_ACTOR_FORCE_ELIGIBILITY, @backingInt(stage), 0, @intFromBool(local != 0), @ptrCast(&choice), &clonewars_force_locomote_debug[index]);
    if (!s.live(&lease) or s.journal.failed != 0) return 0;
    if (s.journal.host != 0) return local;
    const target = if (selected == 0) 0 else resolve(&reader, stage, owner, choice.name);
    if (selected != 0 and target == 0) return reject(&lease, caster, index);
    clonewars_force_locomote_retargets[index] +%= @intFromBool(target != local);
    return target;
}

fn reject(lease: *const s.Lease, caster: usize, index: usize) usize {
    if (s.live(lease)) {
        s.journal.failed = 11;
        clonewars_force_locomote_debug[index][3] +%= 1;
        s.failed(lease, caster, null, 11);
    }
    return 0;
}

pub export fn force_locomote_owner(caster: usize, local: usize) usize {
    return select(caster, 0, local, .owner);
}

pub export fn force_locomote_node(caster: usize, owner: usize, local: usize) usize {
    return select(caster, owner, local, .node);
}

fn bridge(comptime name: []const u8, comptime owner: bool) []const u8 {
    return ".text\n.globl _" ++ name ++ "_thunk\n_" ++ name ++ "_thunk:\n" ++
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
    ++ (if (owner) "\n    subl $8,%esp\n    pushl 28(%edx)" else "\n    subl $4,%esp\n    pushl 28(%edx)\n    pushl 0(%edx)") ++
        "\n    pushl 4(%edx)\n    call _" ++ name ++ "\n" ++
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    movl %eax,28(%esp)
        \\    popal
        \\    popfl
    ++ (if (owner) "\n    movl %eax,%edi\n    testl %edi,%edi" else "\n    testl %eax,%eax") ++
        "\n    jz 1f\n" ++ (if (owner) "" else "    movl 24(%eax),%ecx\n") ++
        "    jmp *_" ++ name ++ "_continue\n1:  jmp *_force_locomote_unavailable\n";
}

comptime {
    asm (bridge("force_locomote_owner", true));
    asm (bridge("force_locomote_node", false));
    asm (
        \\.text
        \\.globl _force_locomote_search_thunk
        \\_force_locomote_search_thunk:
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
        \\    pushl 4(%edx)
        \\    call _force_locomote_search_required
        \\    addl $16,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    testl %eax,%eax
        \\    jnz 1f
        \\    popal
        \\    popfl
        \\    movl 0xf08(%esi),%edx
        \\    testl $0x2010,0x14(%edx)
        \\    jnz 2f
        \\    jmp *_force_locomote_search_continue
        \\1:  popal
        \\    popfl
        \\    jmp *_force_locomote_search_native
        \\2:  jmp *_force_locomote_search_exit
    );
}
