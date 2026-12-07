const std = @import("std");
const s = @import("cadence_state.zig");
const hooks = @import("hook_transaction.zig");
extern fn native_script_shoot_dispatch_install() c_int;
pub export var character_velocity_native: usize = 0xa08380;
pub export var cadence_resume: usize = 0x96d954;
pub export var fire_task_gate_allow: usize = 0x42fe42;
pub export var fire_task_gate_skip: usize = 0x42fff6;
pub export var attack_support_resume: usize = 0x8789f7;
pub export const attack_support_skip: usize = 0x878c4f;
pub export var breakup_visible_resume: usize = 0x968a9c;
pub export var breakup_hidden_resume: usize = 0x968d4b;
pub export var death_breakup_resume: usize = 0x968f1c;
pub export var fall_visible_resume: usize = 0x9c49b9;
pub export var fall_hidden_resume: usize = 0x9c4a09;
pub export var aim_task_input_resume: usize = 0x899f3c;
pub export var aim_task_visible_resume: usize = 0x89a09d;
pub export var aim_task_hidden_resume: usize = 0x89a179;
pub export var rts_competitor_input_resume: usize = 0x541186;
pub export var aim_base_input_resume: usize = 0x899ed8;
pub export var force_target_visible_resume: usize = 0x7f8181;
pub export var force_target_hidden_resume: usize = 0x7f83b1;
pub export var force_distance_native: usize = 0x574ec0;
pub export var spellit_prepare_resume: usize = 0x7da946;
pub export var spellit_first_heading_resume: usize = 0x7da950;
pub export var spellit_second_heading_resume: usize = 0x7da96f;
pub export var spellit_height_resume: usize = 0x7daa83;
pub export var spellit_distance_native: usize = 0x574f60;
pub export var spellit_node_resume: usize = 0x7daa71;
pub export var script_shoot_visible_resume: usize = 0x963cb4;
pub export var script_shoot_hidden_resume: usize = 0x963cab;
pub export var primary_perception_resume: usize = 0x9ddc1f;
pub export var script_attack_target_resume: usize = 0x899b50;
pub export var script_assigned_target_resume: usize = 0x9dde1e;
pub export var spellit_admission_state_continue: usize = 0x857eca;
pub export var spellit_admission_state_skip: usize = 0x857f84;
pub export var spellit_admission_hint_continue: usize = 0x857ede;
pub export var spellit_admission_hint_skip: usize = 0x857f52;
extern fn spellit_admission_state_thunk() void;
extern fn spellit_admission_hint_thunk() void;
extern fn cadence_period_thunk() void;
extern fn fire_task_gate_thunk() void;
extern fn attack_support_thunk() void;
extern fn breakup_visibility_thunk() void;
extern fn death_breakup_thunk() void;
extern fn fall_visibility_thunk() void;
extern fn aim_task_input_thunk() void;
extern fn aim_task_visibility_thunk() void;
extern fn rts_competitor_input_thunk() void;
extern fn force_target_visibility_thunk() void;
extern fn primary_perception_thunk() void;
extern fn script_attack_target_thunk() void;
extern fn script_assigned_target_thunk() void;
extern fn aim_base_input_thunk() void;
extern fn script_shoot_visibility_thunk() void;
extern fn spellit_prepare_thunk() void;
extern fn spellit_first_heading_thunk() void;
extern fn spellit_second_heading_thunk() void;
extern fn spellit_height_thunk() void;
extern fn spellit_node_thunk() void;
extern fn force_geometry_input_thunk() void;
extern fn spellit_position_thunk() void;
extern fn character_motion_thunk() void;
extern fn spellit_actor_eligible(usize) u32;
extern fn spellit_action_matches(usize, i32) u32;
export var spellit_action100_continue: usize = 0x857cc8;
export var spellit_action100_skip: usize = 0x858066;
extern fn spellit_action100_thunk() void;
export var spellit_sentinel_continue: usize = 0x857cec;
export var spellit_sentinel_nonempty: usize = 0x857ca1;
extern fn spellit_sentinel_thunk() void;
pub export var spellit_manager_force_resume: usize = 0x857e16;
pub export var spellit_manager_special_resume: usize = 0x857e29;
extern fn spellit_manager_force_thunk() void;
extern fn spellit_manager_special_thunk() void;
pub export var hazard_death_continue: usize = 0x437e4a;
pub export var hazard_death_skip: usize = 0x437e73;
extern fn hazard_death_thunk() void;
pub export var rider_fire_visible_resume: usize = 0x4395fb;
pub export var rider_fire_hidden_resume: usize = 0x4397ef;
extern fn rider_fire_visibility_thunk() void;
extern fn arena_run_random_thunk() void;
extern fn zillo_support_throw_thunk() void;
pub fn patches() [79]hooks.Patch {
    return [_]hooks.Patch{
        .{ .address = 0x44495d, .expected = "\x83\xb8\xec\x00\x00\x00\x00\x0f\x84\xe5\x01\x00\x00", .target = @intFromPtr(&@import("gor_grab_support.zig").gor_grab_support_thunk) },
        .{ .address = 0x9ed2c8, .expected = "\x83\xf8\xff\x74\x20", .target = @intFromPtr(&@import("gor_environment_contact.zig").gor_environment_query_thunk) },
        .{ .address = 0x9ed2ed, .expected = "\x8b\x44\x24\x10\x40", .target = @intFromPtr(&@import("gor_environment_contact.zig").gor_environment_actor_end_thunk) },
        .{ .address = 0x442ae7, .expected = "\x38\x5c\x24\x16\x0f\x84\xcd\x00\x00\x00", .target = @intFromPtr(&@import("gor_environment_contact.zig").gor_crush_hit_thunk) },
        .{ .address = 0x442cd2, .expected = "\x8b\x44\x24\x2c\x40", .target = @intFromPtr(&@import("gor_environment_contact.zig").gor_crush_actor_end_thunk) },
        .{ .address = 0x82ce21, .expected = "\x84\xc0\x74\x6f\x8b\x44\x24\x68\x8b\x4c\x24\x6c", .target = @intFromPtr(&@import("lair_box_aim.zig").lair_box_aim_thunk) },
        .{ .address = 0x99a39b, .expected = "\x33\x8a\x68\x02\x00\x00", .target = @intFromPtr(&@import("barc_suspension.zig").barc_suspension_thunk) },
        .{ .address = 0x9977c9, .expected = "\xe8\xc2\x4a\xff\xff", .target = @intFromPtr(&@import("barc_alignment.zig").barc_alignment_thunk), .opcode = 0xe8 },
        .{ .address = 0x464b3f, .expected = "\xe8\x0c\x99\x32\x00", .target = @intFromPtr(&arena_run_random_thunk), .opcode = 0xe8 },
        .{ .address = 0x464b6c, .expected = "\xe8\xdf\x98\x32\x00", .target = @intFromPtr(&arena_run_random_thunk), .opcode = 0xe8 },
        .{ .address = 0x449313, .expected = "\xe8\x58\x2d\x10\x00", .target = @intFromPtr(&zillo_support_throw_thunk), .opcode = 0xe8 },
        .{ .address = 0x670def, .expected = "\xe8\x5c\xf2\xff\xff", .target = @intFromPtr(&@import("zillo_support_hooks.zig").zillo_support_register_thunk), .opcode = 0xe8 },
        .{ .address = 0x4395f1, .expected = "\x80\x78\x42\x00\x0f\x84\xf4\x01\x00\x00", .target = @intFromPtr(&rider_fire_visibility_thunk) },
        .{ .address = 0x857c94, .expected = "\x0f\xb7\x8f\xf4\x02\x00\x00\x66\x83\xf9\xff\x74\x4b", .target = @intFromPtr(&spellit_sentinel_thunk) },
        .{ .address = 0x857cc2, .expected = "\x0f\x84\x9e\x03\x00\x00", .target = @intFromPtr(&spellit_action100_thunk) },
        .{ .address = 0x857e10, .expected = "\x8b\x42\x64\x57\xff\xd0", .target = @intFromPtr(&spellit_manager_force_thunk) },
        .{ .address = 0x857e23, .expected = "\x57\x0f\x95\xc3\xff\xd0", .target = @intFromPtr(&spellit_manager_special_thunk) },
        .{ .address = 0x857e5a, .expected = "\xe8\xb1\xa7\x06\x00", .target = @intFromPtr(&spellit_actor_eligible), .opcode = 0xe8 },
        .{ .address = 0x857e6e, .expected = "\xe8\xdd\xf7\x19\x00", .target = @intFromPtr(&spellit_action_matches), .opcode = 0xe8 },
        .{ .address = 0x437e45, .expected = "\xf6\xc4\x41\x75\x29", .target = @intFromPtr(&hazard_death_thunk) },
        .{ .address = 0x96d94a, .expected = "\x8b\x4c\x24\x14\x88\x8f\x8e\x13\x00\x00", .target = @intFromPtr(&cadence_period_thunk) },
        .{ .address = 0x42fe2b, .expected = "\x8b\x43\x08\x85\xc0\x74\x06\x80\x78\x42\x00\x75\x0a\xf6\x46\x04\x08\x0f\x84\xb4\x01\x00\x00", .target = @intFromPtr(&fire_task_gate_thunk) },
        .{ .address = 0x8789f0, .expected = "\x8b\x74\x24\x54\x8b\x4d\x24", .target = @intFromPtr(&attack_support_thunk) },
        .{ .address = 0x968a94, .expected = "\x84\xdb\x0f\x85\xaf\x02\x00\x00", .target = @intFromPtr(&breakup_visibility_thunk) },
        .{ .address = 0x991d01, .expected = "\x80\xb8\xde\x0d\x00\x00\x00\x0f\x8f\xab\x02\x00\x00", .target = @intFromPtr(&@import("ryloth_fighter_death.zig").ryloth_fighter_death_thunk) },
        .{ .address = 0x427a2f, .expected = "\xf7\xc6\x00\x00\x00\x40", .target = @intFromPtr(&@import("geonosis_vehicle_death.zig").geonosis_vehicle_death_thunk) },
        .{ .address = 0x968f14, .expected = "\x83\xbc\x24\xa0\x00\x00\x00\x00", .target = @intFromPtr(&death_breakup_thunk) },
        .{ .address = 0x9c49b3, .expected = "\x80\x7a\x42\x00\x74\x50", .target = @intFromPtr(&fall_visibility_thunk) },
        .{ .address = 0x899f37, .expected = "\x8b\x4f\x10\x85\xc9", .target = @intFromPtr(&aim_task_input_thunk) },
        .{ .address = 0x89a093, .expected = "\x80\x78\x42\x00\x0f\x84\xdc\x00\x00\x00", .target = @intFromPtr(&aim_task_visibility_thunk) },
        .{ .address = 0x541180, .expected = "\x55\x8b\xec\x83\xe4\xf0", .target = @intFromPtr(&rts_competitor_input_thunk) },
        .{ .address = 0x7f8177, .expected = "\x80\x78\x42\x00\x0f\x84\x30\x02\x00\x00", .target = @intFromPtr(&force_target_visibility_thunk) },
        .{ .address = 0x84b2fd, .expected = "\x3b\xd1\x0f\x85\x46\x09\x00\x00", .target = @intFromPtr(&@import("force_request.zig").force_request_begin_thunk) },
        .{ .address = 0x84bc7f, .expected = "\x80\x7e\x56\x00\x75\x18\x8b\x15\x20\x4a\xfb\x00\x56\x52\xe8\x5e\x2d\x08\x00\x83\xc4\x08\x84\xc0\x0f\x84\xd1\x01\x00\x00", .target = @intFromPtr(&@import("force_request.zig").force_request_eligible_thunk) },
        .{ .address = 0x84bc9d, .expected = "\x0f\xb7\x86\xf4\x02\x00\x00\x66\x83\xf8\xff\x74\x2f\x8b\x15\xf8\x5e\xe7\x00\x0f\xbf\xc8\x8b\xc1\xc1\xe0\x04\x8b\x44\x10\x08\x83\xe0\x04\x33\xd2\x0b\xc2\x75\x14\x3b\x0d\xcc\xae\xe6\x00\x74\x0c\x3b\x0d\xd0\xae\xe6\x00\x0f\x85\x95\x01\x00\x00", .target = @intFromPtr(&@import("force_request.zig").force_request_action_thunk) },
        .{ .address = 0x84bcfd, .expected = "\x85\xc0\x74\x30\x8b\x03", .target = @intFromPtr(&@import("force_request.zig").force_request_available_thunk) },
        .{ .address = 0x84bd0d, .expected = "\x85\xc0\x75\x10\x8b\x03", .target = @intFromPtr(&@import("force_request.zig").force_request_first_target_thunk) },
        .{ .address = 0x865bf9, .expected = "\x8b\x96\x08\x0f\x00\x00\xf7\x42\x14\x10\x20\x00\x00\x0f\x85\x83\x05\x00\x00", .target = @intFromPtr(&@import("force_locomote.zig").force_locomote_search_thunk) },
        .{ .address = 0x86606f, .expected = "\x8b\xf8\x85\xff\x74\x4e", .target = @intFromPtr(&@import("force_locomote.zig").force_locomote_owner_thunk) },
        .{ .address = 0x86608e, .expected = "\x85\xc0\x74\x31\x8b\x48\x18", .target = @intFromPtr(&@import("force_locomote.zig").force_locomote_node_thunk) },
        .{ .address = 0x84adc6, .expected = "\xf6\xc4\x01\x0f\x85\xc9\x04\x00\x00", .target = @intFromPtr(&@import("force_request.zig").force_release_expired_thunk) },
        .{ .address = 0x7bf8d4, .expected = "\xf6\xc4\x05\x7b\xcf", .target = @intFromPtr(&@import("force_request.zig").force_throw_admission_thunk) },
        .{ .address = 0x804aa5, .expected = "\x85\xc0\x0f\x85\x2d\x02\x00\x00", .target = @intFromPtr(&@import("tube_contact.zig").tube_hold_thunk) },
        .{ .address = 0x804b6a, .expected = "\x85\xc0\x75\x1c\x83\xbe\xd4\x02\x00\x00\x05\x75\x08\x39\x86\xdc\x02\x00\x00\x75\x0b", .target = @intFromPtr(&@import("tube_contact.zig").tube_entry_thunk) },
        .{ .address = 0x804b25, .expected = "\x84\xc0\x0f\x84\xac\x01\x00\x00", .target = @intFromPtr(&@import("tube_contact.zig").tube_search_thunk) },
        .{ .address = 0x804b40, .expected = "\x0f\xb7\x47\x62\x84\xc3\x74\x37\xd0\xe8\x84\xc3\x74\x31\x80\x7f\x73\x00\x75\x2b\x84\x9f\xa0\x00\x00\x00\x75\x23", .target = @intFromPtr(&@import("tube_contact.zig").tube_candidate_thunk) },
        .{ .address = 0x92ad5d, .expected = "\x85\xc0\x0f\x84\xce\x05\x00\x00", .target = @intFromPtr(&@import("melee_contact.zig").melee_contact_thunk) },
        .{ .address = 0x744046, .expected = "\xf6\x83\x5c\x01\x00\x00\x04\x74\x21", .target = @intFromPtr(&@import("melee_contact.zig").melee_impact_thunk) },
        .{ .address = 0x92ac80, .expected = "\xd9\x44\x24\x28\xd9\x46\x3c", .target = @intFromPtr(&@import("melee_contact.zig").melee_bounds_thunk) },
        .{ .address = 0x81ecf0, .expected = "\x8b\x5d\x14\x8b\x45\x10", .target = @intFromPtr(&@import("projectile_actor_branch.zig").projectile_actor_reflect_thunk) },
        .{ .address = 0x81f08e, .expected = "\x8b\x47\x14\x8b\x48\x74", .target = @intFromPtr(&@import("projectile_actor_branch.zig").projectile_actor_damage_thunk) },
        .{ .address = 0x436cd2, .expected = "\x80\x3d\x49\x19\xe9\x00\x00", .target = @intFromPtr(&@import("geonosis_contact_visibility.zig").geonosis_contact_visibility_thunk) },
        .{ .address = 0x81f27a, .expected = "\xe8\x41\xb2\x14\x00", .target = @intFromPtr(&@import("projectile_actor_branch.zig").projectile_player_hit_thunk) },
        .{ .address = 0x96a953, .expected = "\x83\xe0\x04\x33\xc9\x0b\xc8", .target = @intFromPtr(&@import("projectile_actor_branch.zig").projectile_hit_action_thunk) },
        .{ .address = 0x81f382, .expected = "\x8b\x87\x60\x01\x00\x00", .target = @intFromPtr(&@import("projectile_actor_branch.zig").projectile_actor_followup_thunk) },
        .{ .address = 0x8cd570, .expected = "\x80\xbb\x5d\x02\x00\x00\x00", .target = @intFromPtr(&@import("saber_target.zig").saber_target_queue_thunk) },
        .{ .address = 0x8cd6a6, .expected = "\x8a\x83\x5e\x02\x00\x00\x3a\x83\x5c\x02\x00\x00", .target = @intFromPtr(&@import("saber_contact_observe.zig").saber_contact_observe_thunk) },
        .{ .address = 0x9b7058, .expected = "\xe8\xc3\xd9\xe4\xff", .target = @intFromPtr(&@import("tube_contact.zig").tube_update_trace_thunk), .opcode = 0xe8 },
        .{ .address = 0x9b831c, .expected = "\xe8\xff\xc6\xe4\xff", .target = @intFromPtr(&@import("tube_contact.zig").tube_update_trace_thunk), .opcode = 0xe8 },
        .{ .address = 0x4518ba, .expected = "\xe8\x21\x68\x3a\x00", .target = @intFromPtr(&@import("force_query_observe.zig").force_query_observe_thunk), .opcode = 0xe8 },
        .{ .address = 0x9ddc19, .expected = "\x8b\x86\x64\x01\x00\x00", .target = @intFromPtr(&primary_perception_thunk) },
        .{ .address = 0x899b48, .expected = "\x89\x86\xb8\x00\x00\x00\x85\xc0", .target = @intFromPtr(&script_attack_target_thunk) },
        .{ .address = 0x875cfb, .expected = "\x8b\xd8\x83\xc4\x3c\x85\xdb", .target = @intFromPtr(&@import("cadence_perception.zig").paired_action_target_thunk) },
        .{ .address = 0x899af9, .expected = "\x83\xbe\xb8\x00\x00\x00\x00", .target = @intFromPtr(&@import("cadence_perception.zig").swamp_script_fallback_thunk) },
        .{ .address = 0x9dde18, .expected = "\x8b\x86\x14\x0e\x00\x00", .target = @intFromPtr(&script_assigned_target_thunk) },
        .{ .address = 0x899ed0, .expected = "\xd9\x44\x24\x14\x8b\x44\x24\x0c", .target = @intFromPtr(&aim_base_input_thunk) },
        .{ .address = 0x963ca5, .expected = "\x80\x78\x42\x00\x75\x09", .target = @intFromPtr(&script_shoot_visibility_thunk) },
        .{ .address = 0x7da941, .expected = "\x8b\x46\x08\x85\xc0", .target = @intFromPtr(&spellit_prepare_thunk) },
        .{ .address = 0x7da948, .expected = "\x0f\xb7\x40\x40\xeb\x02", .target = @intFromPtr(&spellit_first_heading_thunk) },
        .{ .address = 0x7da967, .expected = "\x0f\xb7\x46\x40\xeb\x02", .target = @intFromPtr(&spellit_second_heading_thunk) },
        .{ .address = 0x7daa7c, .expected = "\xd9\x40\x28\x89\x4c\x24\x2c", .target = @intFromPtr(&spellit_height_thunk) },
        .{ .address = 0x7daa69, .expected = "\x8b\x44\x24\x70\x8b\x4c\x24\x74", .target = @intFromPtr(&spellit_node_thunk) },
        .{ .address = 0x7f8310, .expected = "\xe8\xab\xcb\xd7\xff", .target = @intFromPtr(&force_geometry_input_thunk), .opcode = 0xe8 },
        .{ .address = 0x7daaeb, .expected = "\xe8\x70\xa4\xd9\xff", .target = @intFromPtr(&spellit_position_thunk), .opcode = 0xe8 },
        .{ .address = 0x9c43d1, .expected = "\xe8\xaa\x3f\x04\x00", .target = @intFromPtr(&character_motion_thunk), .opcode = 0xe8 },
        .{ .address = 0x857ec2, .expected = "\x85\xc0\x0f\x85\xba\x00\x00\x00", .target = @intFromPtr(&spellit_admission_state_thunk) },
        .{ .address = 0x857ed4, .expected = "\x85\xc0\x74\x7a\x8b\x86\x00\x04\x00\x00", .target = @intFromPtr(&spellit_admission_hint_thunk) },
    } ++ @import("zillo_island_order.zig").patches();
}
pub fn install() c_int {
    if (s.clonewars_cadence_installed == 1) return 1;
    s.clonewars_cadence_installed = -1;
    const patch_set = patches();
    for (patch_set) |patch| if (!s.valid(patch.address, patch.expected.len) or !std.mem.eql(u8, @as([*]const u8, @ptrFromInt(patch.address))[0..patch.expected.len], patch.expected)) return 0;
    if (native_script_shoot_dispatch_install() == 0 or !hooks.apply(&patch_set)) return 0;
    s.clonewars_cadence_installed = 1;
    return 1;
}
comptime {
    _ = @import("arena_run_random.zig");
    _ = @import("spellit_eligibility.zig");
    _ = @import("rider_fire_input.zig");
    asm (@import("rider_fire_bridge.zig").code);
    asm (@import("hazard_death_bridge.zig").code);
    _ = @import("cadence_bridges.zig");
    asm (@import("spellit_admission_bridge.zig").code(0));
    asm (@import("spellit_admission_bridge.zig").code(1));
    asm (@import("spellit_admission_bridge.zig").managerCode(false));
    asm (@import("spellit_admission_bridge.zig").managerCode(true));
    asm (@import("spellit_admission_bridge.zig").actionSkip(false));
    asm (@import("spellit_admission_bridge.zig").actionSkip(true));
}
