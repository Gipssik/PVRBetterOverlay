/*
 * PVRBetterOverlay plugin protocol, version 1. Public domain / CC0: copy it into your plugin.
 *
 * A plugin is a program the overlay starts. For each widget listed in its plugin.json, the overlay creates
 * a named shared-memory section:
 *
 *     Local\PVRBetterOverlay.Plugin.<plugin id>.<widget id>
 *
 * holding a 64-byte header followed by the widget's pixels: width * height * 4 bytes, rows top to bottom,
 * BGRA, 8 bits per channel, premultiplied alpha, sRGB-encoded (what Direct2D, GDI+, Skia, Cairo, Qt and PIL
 * produce by default, once premultiplied). Transparent pixels show the game.
 *
 * Writing a frame (a seqlock, so the overlay never shows a torn image):
 *   1. frame_seq += 1          (now odd: writing)
 *   2. write the pixels
 *   3. frame_seq += 1          (now even: complete)
 * Only write a frame when something changed; the overlay copies it when frame_seq is even and has changed.
 *
 * The overlay tells the plugin what's going on through host_flags (read them any time):
 *   PVRBO_SHOWN    the widget is on screen (skip drawing while it isn't)
 *   PVRBO_EDITING  the user is arranging widgets (show something even without data)
 *   PVRBO_DRIVING  a supported sim is running and the player is on track
 *
 * The plugin is started with its folder as the working directory, the arguments from plugin.json followed by
 * "--pvrbo-protocol 1 --pvrbo-plugin <plugin id>", and the environment variables PVRBO_PROTOCOL=1,
 * PVRBO_PLUGIN_ID and PVRBO_SECTION_PREFIX (the section name without the widget id). It is stopped (its
 * process is terminated) when the overlay exits or the plugin is switched off. If a section doesn't exist yet
 * when the plugin starts, retry once a second.
 */
#ifndef PVRBO_PLUGIN_H
#define PVRBO_PLUGIN_H

#include <stdint.h>

#define PVRBO_PROTOCOL_VERSION 1
#define PVRBO_MAGIC 0x57425650u /* "PVBW" little-endian */

#define PVRBO_MAX_SHORTCUTS 6

#define PVRBO_SHOWN 0x1u
#define PVRBO_EDITING 0x2u
#define PVRBO_DRIVING 0x4u

typedef struct PvrboFrameHeader {
    uint32_t magic;               /* PVRBO_MAGIC, set by the overlay */
    uint32_t version;             /* PVRBO_PROTOCOL_VERSION */
    uint32_t width;               /* pixels, from plugin.json */
    uint32_t height;
    uint32_t stride;              /* bytes per row: width * 4 */
    volatile uint32_t host_flags; /* PVRBO_SHOWN | PVRBO_EDITING | PVRBO_DRIVING, written by the overlay */
    volatile uint32_t frame_seq;  /* written by the plugin: odd while writing, even when a frame is complete */
    volatile uint32_t settings_seq; /* bumped by the overlay each time it rewrites the settings file
                                       (PVRBO_SETTINGS_FILE): read it again when this changes */
    volatile uint32_t shortcut_presses[PVRBO_MAX_SHORTCUTS]; /* bumped by the overlay each time the user presses
                                       the shortcut at that place in plugin.json's "shortcuts". Every widget's
                                       header gets it: watch one. Remember the value you start with */
    uint32_t reserved[2];
} PvrboFrameHeader;               /* 64 bytes; the pixels follow */

#ifdef __cplusplus
static_assert(sizeof(PvrboFrameHeader) == 64, "header is 64 bytes");
#endif

#endif /* PVRBO_PLUGIN_H */
