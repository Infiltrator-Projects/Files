// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * InfiltratorOS | File provider ABIs v1
 *
 * Each exported C entry point returns an immutable table of functions.
 * A module can export several tables. A NULL function is unavailable.
 * Each table and its strings live until unload.
 *
 * The module exports only the entries it implements.
 * See docs/Provider-ABIs-v1.md for call order, ownership and return values.
 */
#ifndef INFILTRATR_FILE_PROVIDERS_V1_H
#define INFILTRATR_FILE_PROVIDERS_V1_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The existing pixel buffer is defined in <infiltratr/graphics.h>. */
struct InfiltratrSurface;

#define INFILTRATR_FILE_OK               0
#define INFILTRATR_FILE_NO_MATCH         1
#define INFILTRATR_FILE_END              2
#define INFILTRATR_FILE_INVALID          (-1)
#define INFILTRATR_FILE_UNSUPPORTED      (-2)
#define INFILTRATR_FILE_DAMAGED          (-3)
#define INFILTRATR_FILE_IO_ERROR         (-4)
#define INFILTRATR_FILE_LIMIT            (-5)
#define INFILTRATR_FILE_CANCELLED        (-6)
#define INFILTRATR_FILE_NO_MEMORY        (-7)
#define INFILTRATR_FILE_NOT_APPLICABLE   (-8)
#define INFILTRATR_FILE_UNKNOWN          UINT64_MAX

/* Optional progress callback. A nonzero result stops the operation. */
typedef int32_t (*InfiltratrFileProgressV1)(void *context, uint64_t done, uint64_t total);

/* All byte ranges are exact. The host owns storage and enforces bounds.
 * A source can be a file, a memory buffer or an embedded file. */
typedef struct InfiltratrFileSourceV1 {
    void *context;
    uint64_t size_bytes;
    int32_t (*read_at)(void *context, uint64_t offset, void *data, size_t bytes);
    InfiltratrFileProgressV1 progress; /* optional */
} InfiltratrFileSourceV1;

typedef struct InfiltratrFileSinkV1 {
    void *context;
    int32_t (*write_at)(void *context, uint64_t offset, const void *data, size_t bytes);
    InfiltratrFileProgressV1 progress; /* optional */
} InfiltratrFileSinkV1;

typedef int32_t (*InfiltratrFileProbeV1)(const InfiltratrFileSourceV1 *source);
typedef void (*InfiltratrFileCloseV1)(void *reader);

/* Dimensions are in pixels. The caller supplies all output surfaces. */
typedef struct InfiltratrPictureSizeV1 {
    uint32_t width;
    uint32_t height;
} InfiltratrPictureSizeV1;

/* Shared signatures for properties and integrity checks.
 * Repairs always write a separate result. */
typedef struct InfiltratrFileTagV1 {
    const char *key;
    const char *value;
} InfiltratrFileTagV1;

typedef int32_t (*InfiltratrReadTagV1)(
    void *reader, uint32_t index, InfiltratrFileTagV1 *tag);
typedef int32_t (*InfiltratrEditTagsV1)(
    void *reader, const InfiltratrFileTagV1 *changes, size_t count,
    const InfiltratrFileSinkV1 *destination);
typedef int32_t (*InfiltratrCheckFileV1)(
    const InfiltratrFileSourceV1 *source, const InfiltratrFileSinkV1 *report);
typedef int32_t (*InfiltratrRepairFileV1)(
    const InfiltratrFileSourceV1 *source, const InfiltratrFileSinkV1 *destination,
    const InfiltratrFileSinkV1 *report);
typedef int32_t (*InfiltratrPreviewV1)(
    void *reader, struct InfiltratrSurface *destination);
typedef int32_t (*InfiltratrSeekTimeV1)(void *reader, uint64_t time_us);
typedef int32_t (*InfiltratrClipV1)(
    void *reader, uint64_t start_us, uint64_t end_us,
    const InfiltratrFileSinkV1 *destination);
typedef int32_t (*InfiltratrReadFrameV1)(
    void *reader, struct InfiltratrSurface *destination,
    uint64_t *start_us, uint64_t *duration_us);
typedef int32_t (*InfiltratrMarkerV1)(
    void *reader, uint32_t index, uint64_t *time_us, const char **label);

/* Images | /System/Resources/DataTypes/Images */
#define INFILTRATR_IMAGE_PROVIDER_ABI 1U
#define INFILTRATR_IMAGE_PROVIDER_SYMBOL "infiltratr_image_provider_v1"

typedef struct InfiltratrImageInfoV1 {
    InfiltratrPictureSizeV1 size;
    uint32_t frame_count; /* 1 for a still */
    uint32_t bits_per_channel;
    uint32_t has_alpha;
} InfiltratrImageInfoV1;

typedef struct InfiltratrImageRegionV1 {
    uint32_t x, y, width, height;
} InfiltratrImageRegionV1;

typedef struct InfiltratrImageProviderV1 {
    size_t struct_size;
    uint32_t abi_version;
    const char *id;
    const char *name;
    const char *extensions;
    InfiltratrFileProbeV1 probe;
    int32_t (*open)(const InfiltratrFileSourceV1 *source, void **reader,
                    InfiltratrImageInfoV1 *info);
    int32_t (*render)(void *reader, struct InfiltratrSurface *destination);
    InfiltratrFileCloseV1 close;
    /* Optional jobs */
    InfiltratrPreviewV1 thumbnail;
    int32_t (*render_region)(void *reader, const InfiltratrImageRegionV1 *region,
                             struct InfiltratrSurface *destination);
    int32_t (*render_frame)(void *reader, uint32_t index, struct InfiltratrSurface *destination,
                            uint64_t *duration_us);
    int32_t (*write_frames)(const InfiltratrImageInfoV1 *info, void *context,
                            InfiltratrReadFrameV1 next_frame, const InfiltratrFileSinkV1 *destination);
    int32_t (*write)(const struct InfiltratrSurface *picture,
                     const InfiltratrFileSinkV1 *destination);
    InfiltratrReadTagV1 tag;
    InfiltratrEditTagsV1 edit_tags;
    InfiltratrCheckFileV1 check;
    InfiltratrRepairFileV1 repair;
} InfiltratrImageProviderV1;

typedef const InfiltratrImageProviderV1 *(*InfiltratrImageProviderEntryV1)(void);
const InfiltratrImageProviderV1 *infiltratr_image_provider_v1(void);

/* Video | /System/Resources/DataTypes/Video */
#define INFILTRATR_VIDEO_PROVIDER_ABI 1U
#define INFILTRATR_VIDEO_PROVIDER_SYMBOL "infiltratr_video_provider_v1"

typedef struct InfiltratrVideoInfoV1 {
    InfiltratrPictureSizeV1 picture;
    uint64_t duration_us;
    uint64_t frame_count;
    uint32_t rate_numerator, rate_denominator; /* 0/0 for variable or unknown */
} InfiltratrVideoInfoV1;

typedef struct InfiltratrVideoProviderV1 {
    size_t struct_size;
    uint32_t abi_version;
    const char *id;
    const char *name;
    const char *extensions;
    InfiltratrFileProbeV1 probe;
    int32_t (*open)(const InfiltratrFileSourceV1 *source, void **reader,
                    InfiltratrVideoInfoV1 *info);
    InfiltratrReadFrameV1 read_frame;
    InfiltratrFileCloseV1 close;
    /* Optional jobs */
    InfiltratrSeekTimeV1 seek;
    InfiltratrPreviewV1 thumbnail;
    int32_t (*frame_at)(void *reader, uint64_t time_us, struct InfiltratrSurface *destination,
                        uint64_t *start_us, uint64_t *duration_us);
    InfiltratrMarkerV1 chapter;
    InfiltratrClipV1 clip;
    int32_t (*write)(const InfiltratrVideoInfoV1 *info, void *context,
                     InfiltratrReadFrameV1 next_picture, const InfiltratrFileSinkV1 *destination);
    InfiltratrReadTagV1 tag;
    InfiltratrEditTagsV1 edit_tags;
    InfiltratrCheckFileV1 check;
    InfiltratrRepairFileV1 repair;
} InfiltratrVideoProviderV1;

typedef const InfiltratrVideoProviderV1 *(*InfiltratrVideoProviderEntryV1)(void);
const InfiltratrVideoProviderV1 *infiltratr_video_provider_v1(void);

/* Audio | /System/Resources/DataTypes/Audio */
#define INFILTRATR_AUDIO_PROVIDER_ABI 1U
#define INFILTRATR_AUDIO_PROVIDER_SYMBOL "infiltratr_audio_provider_v1"

typedef struct InfiltratrAudioInfoV1 {
    uint32_t rate_hz;
    uint32_t channels;
    uint32_t valid_bits;
    uint64_t total_frames;
} InfiltratrAudioInfoV1;

/* One frame contains one signed, left-aligned 32-bit sample per channel. */
typedef int32_t (*InfiltratrReadAudioV1)(
    void *reader, int32_t *samples, size_t capacity_frames,
    size_t *frames_read, uint64_t *start_us);

typedef struct InfiltratrAudioProviderV1 {
    size_t struct_size;
    uint32_t abi_version;
    const char *id;
    const char *name;
    const char *extensions;
    InfiltratrFileProbeV1 probe;
    int32_t (*open)(const InfiltratrFileSourceV1 *source, void **reader,
                    InfiltratrAudioInfoV1 *info);
    InfiltratrReadAudioV1 read_audio;
    InfiltratrFileCloseV1 close;
    /* Optional jobs */
    InfiltratrSeekTimeV1 seek;
    int32_t (*seek_frame)(void *reader, uint64_t frame);
    InfiltratrMarkerV1 cue;
    InfiltratrPreviewV1 artwork;
    int32_t (*peaks)(void *reader, uint64_t first_frame, uint64_t frame_count,
                     int32_t *min_per_channel, int32_t *max_per_channel);
    InfiltratrClipV1 clip;
    int32_t (*write)(const InfiltratrAudioInfoV1 *info, void *context,
                     InfiltratrReadAudioV1 next_sound,
                     const InfiltratrFileSinkV1 *destination);
    InfiltratrReadTagV1 tag;
    InfiltratrEditTagsV1 edit_tags;
    InfiltratrCheckFileV1 check;
    InfiltratrRepairFileV1 repair;
} InfiltratrAudioProviderV1;

typedef const InfiltratrAudioProviderV1 *(*InfiltratrAudioProviderEntryV1)(void);
const InfiltratrAudioProviderV1 *infiltratr_audio_provider_v1(void);

/* Archives | /System/Resources/DataTypes/Archives */
#define INFILTRATR_ARCHIVE_PROVIDER_ABI 1U
#define INFILTRATR_ARCHIVE_PROVIDER_SYMBOL "infiltratr_archive_provider_v1"

#define INFILTRATR_MEMBER_FILE      1U
#define INFILTRATR_MEMBER_DIRECTORY 2U

typedef struct InfiltratrArchiveMemberV1 {
    const char *path; /* relative UTF-8, NULL for an unnamed file */
    const char *media_type; /* NULL when unknown */
    uint32_t kind;
    uint64_t stored_bytes; /* INFILTRATR_FILE_UNKNOWN if unavailable */
    uint64_t size_bytes; /* expanded size or INFILTRATR_FILE_UNKNOWN */
} InfiltratrArchiveMemberV1;

typedef struct InfiltratrArchiveItemV1 {
    const char *path; /* same rule as a listed member */
    const InfiltratrFileSourceV1 *contents; /* NULL for a directory */
} InfiltratrArchiveItemV1;

typedef struct InfiltratrArchiveProviderV1 {
    size_t struct_size;
    uint32_t abi_version;
    const char *id;
    const char *name;
    const char *extensions;
    InfiltratrFileProbeV1 probe;
    int32_t (*open)(const InfiltratrFileSourceV1 *source, void **reader);
    int32_t (*list)(void *reader, uint64_t index, InfiltratrArchiveMemberV1 *member);
    int32_t (*extract)(void *reader, uint64_t index,
                       const InfiltratrFileSinkV1 *destination);
    InfiltratrFileCloseV1 close;
    /* Optional jobs */
    int32_t (*read_member)(void *reader, uint64_t index, uint64_t offset,
                           void *data, size_t bytes);
    int32_t (*test_member)(void *reader, uint64_t index);
    int32_t (*add)(void *reader, const InfiltratrArchiveItemV1 *items, size_t count,
                   const InfiltratrFileSinkV1 *destination);
    int32_t (*replace)(void *reader, uint64_t index, const InfiltratrFileSourceV1 *contents,
                       const InfiltratrFileSinkV1 *destination);
    int32_t (*rename)(void *reader, uint64_t index, const char *path,
                      const InfiltratrFileSinkV1 *destination);
    int32_t (*remove)(void *reader, uint64_t index, const InfiltratrFileSinkV1 *destination);
    int32_t (*create)(const InfiltratrArchiveItemV1 *items, size_t count,
                      const InfiltratrFileSinkV1 *destination);
    InfiltratrReadTagV1 tag;
    InfiltratrEditTagsV1 edit_tags;
    InfiltratrCheckFileV1 check;
    InfiltratrRepairFileV1 repair;
} InfiltratrArchiveProviderV1;

typedef const InfiltratrArchiveProviderV1 *(*InfiltratrArchiveProviderEntryV1)(void);
const InfiltratrArchiveProviderV1 *infiltratr_archive_provider_v1(void);

/* Documents | /System/Resources/DataTypes/Documents */
#define INFILTRATR_DOCUMENT_PROVIDER_ABI 1U
#define INFILTRATR_DOCUMENT_PROVIDER_SYMBOL "infiltratr_document_provider_v1"

/* A page reference borrows an open reader from this same provider. */
typedef struct InfiltratrPageRefV1 {
    void *reader;
    uint32_t page;
    uint32_t clockwise_quarter_turns;
} InfiltratrPageRefV1;

typedef struct InfiltratrDocumentProviderV1 {
    size_t struct_size;
    uint32_t abi_version;
    const char *id;
    const char *name;
    const char *extensions;
    InfiltratrFileProbeV1 probe;
    int32_t (*open)(const InfiltratrFileSourceV1 *source, void **reader,
                    uint32_t *page_count);
    int32_t (*page_size)(void *reader, uint32_t page, InfiltratrPictureSizeV1 *size);
    int32_t (*render)(void *reader, uint32_t page, struct InfiltratrSurface *destination);
    InfiltratrFileCloseV1 close;
    /* Optional jobs */
    InfiltratrPreviewV1 thumbnail;
    int32_t (*bookmark)(void *reader, uint32_t index, const char **title, uint32_t *page);
    int32_t (*find)(void *reader, uint32_t page, const char *utf8,
                    uint64_t from_byte, uint64_t *match_byte);
    int32_t (*compose)(const InfiltratrPageRefV1 *pages, size_t count,
                       const InfiltratrFileSinkV1 *destination);
    int32_t (*write_text)(const InfiltratrFileSourceV1 *utf8,
                          const InfiltratrFileSinkV1 *destination);
    int32_t (*text)(void *reader, uint32_t page,
                    const InfiltratrFileSinkV1 *utf8);
    InfiltratrReadTagV1 tag;
    InfiltratrEditTagsV1 edit_tags;
    InfiltratrCheckFileV1 check;
    InfiltratrRepairFileV1 repair;
} InfiltratrDocumentProviderV1;

typedef const InfiltratrDocumentProviderV1 *(*InfiltratrDocumentProviderEntryV1)(void);
const InfiltratrDocumentProviderV1 *infiltratr_document_provider_v1(void);

/* Validate the original v1 extent before reading any function pointer.
 * Keep this minimum at the end of repair if optional fields are appended.
 * Individual optional jobs are selected by checking their pointers. */
static inline bool infiltratr_image_provider_v1_valid(const InfiltratrImageProviderV1 *p)
{
    return p && p->struct_size >= offsetof(InfiltratrImageProviderV1, repair) + sizeof(p->repair) &&
           p->abi_version == INFILTRATR_IMAGE_PROVIDER_ABI &&
           p->id && *p->id && p->name && *p->name && p->extensions &&
           p->probe && p->open && p->render && p->close;
}

static inline bool infiltratr_video_provider_v1_valid(const InfiltratrVideoProviderV1 *p)
{
    return p && p->struct_size >= offsetof(InfiltratrVideoProviderV1, repair) + sizeof(p->repair) &&
           p->abi_version == INFILTRATR_VIDEO_PROVIDER_ABI &&
           p->id && *p->id && p->name && *p->name && p->extensions &&
           p->probe && p->open && p->read_frame && p->close;
}

static inline bool infiltratr_audio_provider_v1_valid(const InfiltratrAudioProviderV1 *p)
{
    return p && p->struct_size >= offsetof(InfiltratrAudioProviderV1, repair) + sizeof(p->repair) &&
           p->abi_version == INFILTRATR_AUDIO_PROVIDER_ABI &&
           p->id && *p->id && p->name && *p->name && p->extensions &&
           p->probe && p->open && p->read_audio && p->close;
}

static inline bool infiltratr_archive_provider_v1_valid(const InfiltratrArchiveProviderV1 *p)
{
    return p && p->struct_size >= offsetof(InfiltratrArchiveProviderV1, repair) + sizeof(p->repair) &&
           p->abi_version == INFILTRATR_ARCHIVE_PROVIDER_ABI &&
           p->id && *p->id && p->name && *p->name && p->extensions &&
           p->probe && p->open && p->list && p->extract && p->close;
}

static inline bool infiltratr_document_provider_v1_valid(const InfiltratrDocumentProviderV1 *p)
{
    return p && p->struct_size >= offsetof(InfiltratrDocumentProviderV1, repair) + sizeof(p->repair) &&
           p->abi_version == INFILTRATR_DOCUMENT_PROVIDER_ABI &&
           p->id && *p->id && p->name && *p->name && p->extensions &&
           p->probe && p->open && p->page_size && p->render && p->close;
}

#ifdef __cplusplus
}
#endif

#endif
