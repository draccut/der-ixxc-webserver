#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

                                                                    //
                                                                    // Dynamic polymorphism in C
// ================================================================ // ======================================================
struct object;                                                      // the object that owns the dynamic vector
                                                                    //
                                                                    /*
                                                                    * Polymorphic interface vtable-like,
                                                                    * similar in spirit to Linux-Kernel FD implementation.
                                                                    */
struct interface {
    int  (*interface_init)(struct object *obj, size_t expected);
    int  (*interface_push)(struct object *obj, uint64_t item);
    int  (*interface_process)(struct object *obj);
    void (*interface_free)(struct object *obj);
};

                                                                    /*
                                                                    * Container: length + capacity + data vector.
                                                                    * data is a uint64_t* 64bit generic pointer vector
                                                                    * each element may hold a pointer cast to uint64_t,
                                                                    * that is the memmory address of object
                                                                    */
struct object {
    size_t length;                                                  /* number of used slots */
    size_t capacity;                                                /* allocated slots */
    uint64_t *data;                                                 /* dynamic vector of uint64_t */
    const struct interface *ops;                                    /* bound operations */
    void *private_data;                                             /* backend-private state is here NULL */
};

/*
 * 1. Implement four static functions matching the signatures.
 * 2. Create another const struct interface with those pointers.
 * 3. Set obj.ops = &interface_b before object_init.
 *
 * Call sites stay identical; behavior changes with ops  that is the
 * dynamic polymorphism, analogous to different fops on Linux file
 * descriptors. Or common pattern in OO languages
 *
 * Notes on data:
 *   --> Here data is uint64_t* for simplicity values or tagged handles).
 *   --> For arbitrary structs, store pointers cast to uintptr_t/uint64_t,
 *       or keep a parallel void** / typed array in userdata and only keep
 *       indices in data. Always free nested allocations inside interface_free.
 *   --> push doubles capacity when length == capacity (amortized O(1)).
 *
 * interface_init
 *   --> Allocates the data vector with the caller-supplied expected capacity.
 *       expected is the initial number of slots to reserve not a magic value
 *       beyond how many entries you roughly need. Returns 0 on success,
 *       negative errno-style code on failure.
 */
static int default_init(struct object *obj, size_t expected)
{
    if (!obj) {
        return -EINVAL;
    }
    if (expected == 0) {
        expected = 1;
    }
    obj->data = calloc(expected, sizeof(*obj->data));
    if (!obj->data) return -ENOMEM;
    obj->length   = 0;
    obj->capacity = expected;
    return 0;
}

/*
 * interface_push appends one uint64_t item.
 * If the vector is full, doubles capacity
 * or sets it to 1 if it was 0 via realloc.
 * @return 0 on success,
 * negative code on failure does not free existing data on realloc fail.
 */
static int default_push(struct object *obj, uint64_t item)
{
    if (!obj) {
         return -EINVAL;
    }
    if (obj->length >= obj->capacity) {
        size_t new_cap = obj->capacity ? obj->capacity * 2 : 1;
        uint64_t *tmp = realloc(obj->data, new_cap * sizeof(*obj->data));
        if (!tmp) {
            return -ENOMEM;
        }
        obj->data = tmp;
        obj->capacity = new_cap;
    }
    obj->data[obj->length++] = item;
    return 0;
}

/*
 * interface_process
 * Example "process" hook: walks the vector and prints each slot.
 * Replace with your real work (dispatch per-element struct, checksum, etc.).
 * Returns 0 on success.
 */
static int default_process(struct object *obj)
{
    size_t i;
    if (!obj || !obj->data) {
        return -EINVAL;
    }
    for (i = 0; i < obj->length; i++) {
        printf("slot[%zu] = 0x%llx\n", i, (unsigned long long)obj->data[i]);
    }
    return 0;
}

/*
 * interface_free
 * Releases the data vector and resets length/capacity. Does not free
 * obj itself (caller owns the struct object). If you stored real heap
 * pointers inside data[], free those here before freeing the vector.
 */
static void default_free(struct object *obj)
{
    if (!obj) {
        return;
    }
    free(obj->data);
    obj->data     = NULL;
    obj->length   = 0;
    obj->capacity = 0;
    obj->private_data = NULL;
}

/*
 * static vtable instance
 */
static const struct interface default_ops = {
    .interface_init    = default_init,
    .interface_push    = default_push,
    .interface_process = default_process,
    .interface_free    = default_free,
};

static void object_bind(struct object *obj, const struct interface *ops)
{
    if (!obj) {
        return;
    }
    memset(obj, 0, sizeof(*obj));
    obj->ops = ops;
}

/*
 * object_init
 * Forwards to ops->interface_init
 * with the expected initial capacity
 */
static int object_init(struct object *obj, size_t expected)
{
    if (!obj || !obj->ops || !obj->ops->interface_init) {
        return -EINVAL;
    }
    return obj->ops->interface_init(obj, expected);
}

/*
 * object_push
 * Forwards to ops->interface_push
 * action: grows by doubling when full
 */
static int object_push(struct object *obj, uint64_t item)
{
    if (!obj || !obj->ops || !obj->ops->interface_push) {
        return -EINVAL;
    }
    return obj->ops->interface_push(obj, item);
}

/*
 * object_process
 * Forwards to ops->interface_process.
 */
static int object_process(struct object *obj)
{
    if (!obj || !obj->ops || !obj->ops->interface_process) {
        return -EINVAL;
    }
    return obj->ops->interface_process(obj);
}

static void object_free(struct object *obj)
{
    if (!obj || !obj->ops || !obj->ops->interface_free) {
        return;
    }
    obj->ops->interface_free(obj);
}


#ifdef _UNIT_TEST

/* gcc -D_UNIT_TEST poly_interface.c -o poly */

int main(void)
{
    struct object obj;
    size_t expected = 2;
    int rc;
    size_t i;
    object_bind(&obj, &default_ops);
    rc = object_init(&obj, expected);
    if (rc) {
        fprintf(stderr, "init failed: %d\n", rc);
        return 1;
    }
    for (i = 0; i < 5; i++) {
        rc = object_push(&obj, (uint64_t)(0x1000 + i));
        if (rc) {
            fprintf(stderr, "push failed: %d\n", rc);
            object_free(&obj);
            return 1;
        }
    }
    object_process(&obj);
    printf("length=%zu capacity=%zu\n", obj.length, obj.capacity);
    object_free(&obj);
    return 0;
}

#endif
