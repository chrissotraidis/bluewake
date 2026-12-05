// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_IDENTITY_H
#define BLUEWAKE_COOP_IDENTITY_H

#include <stdbool.h>
#include <stdint.h>

#define BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS 0x00000001u
#define BLUEWAKE_COOP_IDENTITY_ACTOR_SYSTEM_HEAP 0x00000002u
#define BLUEWAKE_COOP_IDENTITY_ACTOR_EXPANDED_HEAP 0x00000004u
#define BLUEWAKE_COOP_IDENTITY_ACTOR_EXTENDED_HEAP 0x00000008u
#define BLUEWAKE_COOP_IDENTITY_LOCAL_RUNTIME_MASK \
    (BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS | \
     BLUEWAKE_COOP_IDENTITY_ACTOR_SYSTEM_HEAP | \
     BLUEWAKE_COOP_IDENTITY_ACTOR_EXPANDED_HEAP | \
     BLUEWAKE_COOP_IDENTITY_ACTOR_EXTENDED_HEAP)
#define BLUEWAKE_COOP_HOST_ABI_VERSION 4u

#ifdef __cplusplus
extern "C" {
#endif

bool bluewake_coop_hash_file(const char* path, uint8_t digest_out[32]);
bool bluewake_coop_parse_actor_mode(const char* setting,
                                    uint32_t* coop_features_out);
bool bluewake_coop_parse_actor_heap_mode(const char* setting,
                                         uint32_t* coop_features_out);
bool bluewake_coop_hash_build(const char* host_path, const char* module_path,
                              const char* dol_path, const char* rels_directory,
                              const char* disc_path, const char* enabled_mods,
                              const char* gameplay_options,
                              uint32_t coop_features,
                              uint8_t digest_out[32]);

#ifdef __cplusplus
}
#endif

#endif
