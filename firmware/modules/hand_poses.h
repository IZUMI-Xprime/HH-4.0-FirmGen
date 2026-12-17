/* Bounded RAM-only pose library; targets are closure fractions in finger order. */
#ifndef HAND_POSES_H
#define HAND_POSES_H
#include <stdbool.h>
#include <stdint.h>
#define HAND_POSE_CAPACITY (14U)
#define HAND_POSE_NAME_BYTES (24U)
typedef struct
{
    char name[HAND_POSE_NAME_BYTES];
    float fractions[5];
    bool occupied;
} hand_pose_t;
/**
 * @brief Initializes six built-ins and clears eight custom RAM slots.
 * @param[out] poses Caller-owned array of 14 entries; NULL ignored.
 * @note Call once before library use; single-owner task. No persistence.
 */
void hand_poses_init(hand_pose_t poses[HAND_POSE_CAPACITY]);
/**
 * @brief Looks up a pose by exact case-sensitive name.
 * @param[in] poses Borrowed initialized array of 14 entries.
 * @param[in] name NUL-terminated name, at most 23 characters.
 * @return Borrowed pose pointer or NULL for absent/invalid arguments.
 */
const hand_pose_t *hand_poses_find(const hand_pose_t poses[HAND_POSE_CAPACITY], const char *name);
/**
 * @brief Inserts or replaces a custom pose without modifying built-ins.
 * @param[in,out] poses Initialized array of 14 entries.
 * @param[in] name Name matching [A-Za-z0-9_-]{1,23}.
 * @param[in] fractions Five finite closure fractions in 0..1, copied on success.
 * @return 0 success, 1 invalid argument/name, 2 immutable built-in, 3 storage full.
 * @note Validation completes before any library mutation; no allocation.
 */
uint32_t hand_poses_save(hand_pose_t poses[HAND_POSE_CAPACITY], const char *name, const float fractions[5]);
/**
 * @brief Removes a custom pose, never a built-in.
 * @param[in,out] poses Initialized array of 14 entries.
 * @param[in] name Exact NUL-terminated name.
 * @return True if removed; false if absent, immutable or invalid arguments.
 */
bool hand_poses_delete(hand_pose_t poses[HAND_POSE_CAPACITY], const char *name);
#endif /* HAND_POSES_H */
