/* Six immutable gesture fractions and eight bounded custom RAM pose slots. */
#include "hand_poses.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

static const uint32_t BUILTIN_COUNT = 6U;
static const hand_pose_t builtins[6] = {
    {"open_hand", {0,0,0,0,0}, true},
    {"closed_fist", {1,1,1,1,1}, true},
    {"pointing", {1,0,1,1,1}, true},
    {"peace", {1,0,0,1,1}, true},
    {"thumbs_up", {0,1,1,1,1}, true},
    {"pinch", {0.85F,0.85F,0.10F,0.10F,0.10F}, true}
};

/* Bound name reads and prohibit separators/control characters in pose identifiers. */
static bool hand_poses_valid_name(const char *name)
{
    if (name == NULL)
    {
        return false;
    }
    for (uint32_t index = 0U; index < HAND_POSE_NAME_BYTES; ++index)
    {
        const char character = name[index];
        if (character == '\0')
        {
            return index > 0U;
        }
        if (!(((character >= 'A') && (character <= 'Z')) ||
              ((character >= 'a') && (character <= 'z')) ||
              ((character >= '0') && (character <= '9')) ||
              (character == '_') || (character == '-')))
        {
            return false;
        }
    }
    return false;
}

void hand_poses_init(hand_pose_t poses[HAND_POSE_CAPACITY])
{
    if (poses != NULL)
    {
        memset(poses, 0, sizeof(hand_pose_t) * HAND_POSE_CAPACITY);
        memcpy(poses, builtins, sizeof(builtins));
    }
}

const hand_pose_t *hand_poses_find(const hand_pose_t poses[HAND_POSE_CAPACITY], const char *name)
{
    if ((poses == NULL) || !hand_poses_valid_name(name))
    {
        return NULL;
    }
    for (uint32_t index = 0U; index < HAND_POSE_CAPACITY; ++index)
    {
        if (poses[index].occupied && (strcmp(poses[index].name, name) == 0))
        {
            return &poses[index];
        }
    }
    return NULL;
}

uint32_t hand_poses_save(hand_pose_t poses[HAND_POSE_CAPACITY], const char *name, const float fractions[5])
{
    if ((poses == NULL) || (fractions == NULL) || !hand_poses_valid_name(name))
    {
        return 1U;
    }
    for (uint32_t index = 0U; index < 5U; ++index)
    {
        if (!isfinite(fractions[index]) || (fractions[index] < 0.0F) || (fractions[index] > 1.0F))
        {
            return 1U;
        }
    }
    uint32_t slot = HAND_POSE_CAPACITY;
    for (uint32_t index = 0U; index < HAND_POSE_CAPACITY; ++index)
    {
        if (poses[index].occupied && (strcmp(poses[index].name, name) == 0))
        {
            if (index < BUILTIN_COUNT)
            {
                return 2U;
            }
            slot = index;
            break;
        }
        if (!poses[index].occupied && (slot == HAND_POSE_CAPACITY))
        {
            slot = index;
        }
    }
    if (slot == HAND_POSE_CAPACITY)
    {
        return 3U;
    }
    memcpy(poses[slot].fractions, fractions, sizeof(poses[slot].fractions));
    memcpy(poses[slot].name, name, strlen(name) + 1U);
    poses[slot].occupied = true;
    return 0U;
}

bool hand_poses_delete(hand_pose_t poses[HAND_POSE_CAPACITY], const char *name)
{
    if ((poses == NULL) || !hand_poses_valid_name(name))
    {
        return false;
    }
    for (uint32_t index = BUILTIN_COUNT; index < HAND_POSE_CAPACITY; ++index)
    {
        if (poses[index].occupied && (strcmp(poses[index].name, name) == 0))
        {
            memset(&poses[index], 0, sizeof(poses[index]));
            return true;
        }
    }
    return false;
}
