const t = @import("constructor_query_types.zig");

pub fn userdata(reader: anytype, value: *t.Collider, tag: *u32) u32 {
    var word: u32 = 0;
    const descriptor = value.descriptor_local;
    if (!reader.word(descriptor, &word)) return t.CCI_UNREADABLE;
    if (word != 0xc69eac or !reader.word(descriptor + 0x18, &word) or word & 255 != 1) return t.CCI_UNSUPPORTED_BODY;
    value.valid_mask |= 2;
    if (!reader.word(descriptor + 0x30, &value.wrapper_local)) return t.CCI_UNREADABLE;
    if (value.wrapper_local == 0) return t.CCI_NO_WRAPPER;
    if (!reader.word(value.wrapper_local, &value.wrapper_vtable_local)) return t.CCI_UNREADABLE;
    if (value.wrapper_vtable_local != 0xc1ed6c) return t.CCI_UNSUPPORTED_WRAPPER;
    if (!reader.word(reader.address(value.wrapper_vtable_local + 0x2c), &value.wrapper_class_method_local)) return t.CCI_UNREADABLE;
    if (value.wrapper_class_method_local != 0xa32dc0) return t.CCI_UNSUPPORTED_WRAPPER;
    value.valid_mask |= 4;
    if (!reader.word(value.wrapper_local + 0x10, &value.nuanim_local) or value.nuanim_local == 0) return t.CCI_UNREADABLE;
    value.valid_mask |= 8;
    if (!reader.word(value.nuanim_local + 0x122c, &value.api_local) or value.api_local == 0) return t.CCI_UNREADABLE;
    value.valid_mask |= 16;
    if (!reader.word(value.api_local + 0x30, &value.userdata_local) or value.userdata_local == 0) return t.CCI_UNREADABLE;
    if (!reader.word(value.userdata_local, tag)) return t.CCI_UNREADABLE;
    return t.CCI_NONE;
}

pub fn resolve(reader: anytype, value: *t.Collider) u32 {
    var tag: u32 = undefined;
    const reason = userdata(reader, value, &tag);
    if (reason != t.CCI_NONE) return reason;
    if (tag & 255 != 0) return t.CCI_BAD_USERDATA;
    if (!reader.word(value.userdata_local + 4, &value.actor_local) or value.actor_local == 0) return t.CCI_UNREADABLE;
    value.valid_mask |= 32;
    return t.CCI_NONE;
}
