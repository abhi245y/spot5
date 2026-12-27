// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
struct spot5_asset {
    const char* name;
    const unsigned char* data;
    unsigned int size;
};
extern const struct spot5_asset spot5_assets[];
extern const unsigned int spot5_asset_count;
#ifdef __cplusplus
}
#endif
