const std = @import("std");

pub const Scene = struct { session: u32, epoch: u32, level: i32, world: usize, root: usize, serial: u32 };
pub const Stage = enum { waiting, admitted, completed };
pub const Submission = struct { scene: Scene, stage: Stage };

// The engine owner and its Present run on the game thread. A preview device
// or another thread must never consume the main window's submission.
pub threadlocal var pending: ?Submission = null;
pub threadlocal var submitted: ?Scene = null;
pub threadlocal var displayed: ?Scene = null;

pub fn overlapsDisplayed(submission: Submission) bool {
    return submission.stage == .waiting and displayed != null and std.meta.eql(submission.scene, displayed.?);
}

pub fn arenaHandoff(scene: Scene) bool {
    const previous = submitted orelse displayed orelse return false;
    return scene.level == 12 and previous.level == scene.level and previous.session == scene.session and
        previous.epoch == scene.epoch and previous.world == scene.world and previous.root == scene.root;
}

pub fn record(scene: Scene, stage: Stage) void {
    pending = .{ .scene = scene, .stage = stage };
    // The arena presents the scene before returning to the owner that publishes
    // the receipt. Only a successful Present and a completed world update qualify.
    if (stage == .completed and submitted != null and std.meta.eql(scene, submitted.?)) displayed = scene;
}
