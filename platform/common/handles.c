// Handle table: handle = (generation << 32) | (index + 1). A slot's generation grows on every
// remove, so a stale handle never matches a new object; a slot whose generation would wrap is
// retired instead of reused, which keeps "ids never reused" true for the process lifetime.
#include "common.h"

#include <stdlib.h>

typedef struct {
    void *object;
    uint32_t generation;
    uint8_t kind; /* 0 = free */
    uint8_t retired;
} Slot;

static Slot *slots;
static uint32_t slot_count, slot_capacity, live;

static Slot *slot_of(uint64_t handle) {
    uint32_t index = (uint32_t)handle;
    if (index == 0 || index > slot_count) return NULL;
    Slot *slot = &slots[index - 1];
    return slot->kind != 0 && slot->generation == (uint32_t)(handle >> 32) ? slot : NULL;
}

uint64_t lng__handle_add(int kind, void *object) {
    uint32_t index = 0;
    for (uint32_t i = 0; i < slot_count; i++) {
        if (slots[i].kind == 0 && !slots[i].retired) { index = i + 1; break; }
    }
    if (index == 0) {
        if (slot_count == UINT32_MAX - 1) return 0;
        if (slot_count == slot_capacity) {
            uint32_t capacity = slot_capacity ? slot_capacity * 2 : 16;
            Slot *grown = realloc(slots, capacity * sizeof *grown);
            if (!grown) return 0;
            slots = grown;
            slot_capacity = capacity;
        }
        slots[slot_count] = (Slot){.generation = 1};
        index = ++slot_count;
    }
    Slot *slot = &slots[index - 1];
    slot->object = object;
    slot->kind = (uint8_t)kind;
    live++;
    return ((uint64_t)slot->generation << 32) | index;
}

void *lng__handle_get(uint64_t handle, int kind) {
    Slot *slot = slot_of(handle);
    return slot && slot->kind == kind ? slot->object : NULL;
}

void lng__handle_remove(uint64_t handle) {
    Slot *slot = slot_of(handle);
    if (!slot) return;
    slot->object = NULL;
    slot->kind = 0;
    if (slot->generation == UINT32_MAX) slot->retired = 1;
    else slot->generation++;
    live--;
}

size_t lng__handle_live(void) { return live; }

void lng__handle_each(int kind, void (*visit)(uint64_t handle, void *object)) {
    for (uint32_t i = 0; i < slot_count; i++) {
        if (slots[i].kind == kind) visit(((uint64_t)slots[i].generation << 32) | (i + 1), slots[i].object);
    }
}
