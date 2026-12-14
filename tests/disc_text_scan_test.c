// SPDX-License-Identifier: GPL-3.0-or-later
// What text a disc carries (#652), against generated disc images: a USA image
// with one message archive and its font reads as English, a PAL image with the
// five numbered archives reads as five languages, and the first run's import
// records it beside the game files for the menu to read later.
//
// The images are synthetic — a real disc is the player's own — so the executable
// is accepted through BLUEWAKE_ACCEPT_DOL_SHA1, as the builder's import does for
// a disc a mod tool patched.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../apple/ios/src/disc_import.c"

// Enough members inside RELS.arc to clear the importer's "only N game modules
// were found" floor, so the import really finishes and writes its record.
#define kMembers 400
#define kMemberBytes 16

static void put_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void put_be16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

// A RARC holding kMembers members, laid out the way unpack_rels_arc() reads one.
static uint8_t* build_arc(size_t* out_size) {
    const size_t header = 0x20, info = 0x20, entries_at = header + info;
    const size_t entry_bytes = kMembers * 0x14;
    char names[kMembers][13];
    size_t strings_at = entries_at + entry_bytes;
    size_t strings_size = 0;
    size_t name_off[kMembers];
    for (int i = 0; i < kMembers; ++i) {
        snprintf(names[i], sizeof names[i], "m%03d.rel", i);
        name_off[i] = strings_size;
        strings_size += strlen(names[i]) + 1;
    }
    const size_t data_at = strings_at + strings_size;
    const size_t size = data_at + (size_t)kMembers * kMemberBytes;
    uint8_t* arc = (uint8_t*)calloc(1, size);
    assert(arc != NULL);
    memcpy(arc, "RARC", 4);
    put_be32(arc + 0x04, (uint32_t)size);
    put_be32(arc + 0x08, (uint32_t)header);
    put_be32(arc + 0x0C, (uint32_t)(data_at - header));
    put_be32(arc + 0x10, (uint32_t)(size - data_at));
    memcpy(arc + header, "INFO", 4);
    put_be32(arc + header + 0x04, (uint32_t)(info + entry_bytes + strings_size));
    put_be32(arc + header + 0x08, (uint32_t)kMembers);
    put_be32(arc + header + 0x0C, (uint32_t)(entries_at - header));
    put_be32(arc + header + 0x10, (uint32_t)(entries_at - header));
    put_be32(arc + header + 0x14, (uint32_t)(strings_at - header));
    for (int i = 0; i < kMembers; ++i) {
        uint8_t* e = arc + entries_at + (size_t)i * 0x14;
        put_be16(e + 0, 0);
        put_be16(e + 2, 0);
        e[4] = 0x01;
        e[5] = 0;
        put_be16(e + 6, (uint16_t)name_off[i]);
        put_be32(e + 8, (uint32_t)((size_t)i * kMemberBytes));
        put_be32(e + 12, kMemberBytes);
        memcpy(arc + strings_at + name_off[i], names[i], strlen(names[i]) + 1);
    }
    for (int i = 0; i < kMembers; ++i)
        memset(arc + data_at + (size_t)i * kMemberBytes, 'a' + i % 26, kMemberBytes);
    *out_size = size;
    return arc;
}

// One file table entry: a directory whose children end at `ends`, or a file of
// `size` bytes at `off`, named from the string table.
typedef struct {
    const char* name;
    int dir;
    uint32_t ends;
    uint32_t off;
    uint32_t size;
} Entry;

// Writes an image whose file table is `entries` (entry 0 is the root), with the
// generated executable and the archive laid out after it.
static void write_image(const char* path, Entry* entries, int count,
                        const uint8_t* arc, size_t arc_size, char sha[41]) {
    uint8_t header[0x440];
    memset(header, 0, sizeof header);
    memcpy(header, "GZLE01", 6);
    put_be32(header + 0x1C, BW_GC_MAGIC);
    const uint32_t dol_off = 0x440, dol_size = 0x100;
    const uint32_t fst_off = dol_off + dol_size;
    const uint32_t strings_at = (uint32_t)count * 12;
    size_t strings_size = 1;  // the root's empty name
    for (int i = 1; i < count; ++i)
        strings_size += strlen(entries[i].name) + 1;
    const size_t fst_size = strings_at + strings_size;
    // The archive sits right after the file table, wherever that lands.
    const uint32_t arc_off = fst_off + (uint32_t)fst_size;
    for (int i = 1; i < count; ++i)
        if (!entries[i].dir && strcmp(entries[i].name, "RELS.arc") == 0)
            entries[i].off = arc_off;
    uint8_t* fst = (uint8_t*)calloc(1, fst_size);
    assert(fst != NULL);
    put_be32(fst + 8, (uint32_t)count);
    size_t at = strings_at + 1;
    for (int i = 1; i < count; ++i) {
        uint8_t* e = fst + (size_t)i * 12;
        // The name offset is relative to the string table, not the entry table.
        put_be32(e, (uint32_t)((entries[i].dir ? 0x01000000u : 0u) | (at - strings_at)));
        if (entries[i].dir) {
            put_be32(e + 8, entries[i].ends);
        } else {
            put_be32(e + 4, entries[i].off);
            put_be32(e + 8, entries[i].size);
        }
        memcpy(fst + at, entries[i].name, strlen(entries[i].name) + 1);
        at += strlen(entries[i].name) + 1;
    }
    put_be32(header + 0x420, dol_off);
    put_be32(header + 0x424, fst_off);
    put_be32(header + 0x428, (uint32_t)fst_size);

    // A zeroed executable header: no section offsets or sizes, so main.dol is
    // just these 0x100 bytes.
    uint8_t dol[0x100];
    memset(dol, 0, sizeof dol);
    sha1_hex(dol, sizeof dol, sha);

    FILE* f = fopen(path, "wb");
    assert(f != NULL);
    assert(fwrite(header, 1, sizeof header, f) == sizeof header);
    assert(fwrite(dol, 1, sizeof dol, f) == sizeof dol);
    assert(fwrite(fst, 1, fst_size, f) == fst_size);
    assert(fwrite(arc, 1, arc_size, f) == arc_size);
    assert(fclose(f) == 0);
    free(fst);
}

// The USA layout, as measured on a retail GZLE01 rev 0: root,
// res{ Msg{ bmgres.arc, bmgresh.arc, fontres.arc } }, and rels/ plus RELS.arc
// beside them. The font lives under res/Msg, not a res/Font of its own.
static void usa_entries(Entry* e, uint32_t arc_off, uint32_t arc_size) {
    e[0] = (Entry){"", 1, 8, 0, 0};                       // 0 root
    e[1] = (Entry){"res", 1, 6, 0, 0};                    // 1
    e[2] = (Entry){"Msg", 1, 6, 0, 0};                    // 2
    e[3] = (Entry){"bmgres.arc", 0, 0, arc_off, 640672};  // 3
    e[4] = (Entry){"bmgresh.arc", 0, 0, arc_off, 2848};   // 4
    e[5] = (Entry){"fontres.arc", 0, 0, arc_off, 34304};  // 5
    e[6] = (Entry){"rels", 1, 7, 0, 0};                   // 6, no children
    e[7] = (Entry){"RELS.arc", 0, 0, arc_off, arc_size};  // 7
}

// The PAL layout: res{ Msg{ data0 .. data4, fontres.arc } }.
static void pal_entries(Entry* e, uint32_t arc_off, uint32_t arc_size) {
    e[0] = (Entry){"", 1, 11, 0, 0};
    e[1] = (Entry){"res", 1, 9, 0, 0};
    e[2] = (Entry){"Msg", 1, 9, 0, 0};
    e[3] = (Entry){"data0", 0, 0, arc_off, 640736};
    e[4] = (Entry){"data1", 0, 0, arc_off, 664736};
    e[5] = (Entry){"data2", 0, 0, arc_off, 586880};
    e[6] = (Entry){"data3", 0, 0, arc_off, 539136};
    e[7] = (Entry){"data4", 0, 0, arc_off, 538912};
    e[8] = (Entry){"fontres.arc", 0, 0, arc_off, 34816};
    e[9] = (Entry){"rels", 1, 10, 0, 0};  // no children
    e[10] = (Entry){"RELS.arc", 0, 0, arc_off, arc_size};
}

static int read_file(const char* path, char* out, size_t size) {
    FILE* f = fopen(path, "rb");
    if (f == NULL)
        return -1;
    const size_t n = fread(out, 1, size - 1, f);
    out[n] = '\0';
    fclose(f);
    return 0;
}

int main(void) {
    char root[] = "/tmp/bluewake-text-test-XXXXXX";
    assert(mkdtemp(root) != NULL);
    char iso[4096], out[4096], path[8192], error[1024];
    size_t arc_size = 0;
    uint8_t* arc = build_arc(&arc_size);
    char sha[41];
    Entry entries[16];

    // 1. A USA disc: one archive and its font, which means English.
    snprintf(iso, sizeof iso, "%s/GZLE01.iso", root);
    usa_entries(entries, 0, (uint32_t)arc_size);
    write_image(iso, entries, 8, arc, arc_size, sha);
    setenv("BLUEWAKE_ACCEPT_DOL_SHA1", sha, 1);
    BluewakeDiscText text;
    error[0] = '\0';
    assert(bluewake_disc_text_scan(iso, &text, error, sizeof error) == 0);
    assert(strcmp(text.languages, "English") == 0);
    assert(strcmp(text.tags, "en") == 0);
    assert(text.pal == 0);
    assert(text.archive_count == 3);  // bmgres.arc, bmgresh.arc, fontres.arc
    assert(strcmp(text.archives[0], "res/Msg/bmgres.arc") == 0);
    assert(text.bytes[0] == 640672);
    assert(text.has_font == 1);
    assert(strcmp(text.font, "res/Msg/fontres.arc") == 0);

    // 2. The import records that beside the game files, and it reads back.
    snprintf(out, sizeof out, "%s/out", root);
    assert(mkdir(out, 0755) == 0);
    error[0] = '\0';
    const int rc = bluewake_disc_prepare(iso, out, NULL, NULL, NULL, NULL, error, sizeof error);
    if (rc != 0)
        fprintf(stderr, "the USA fixture did not import: %d %s\n", rc, error);
    assert(rc == 0);
    snprintf(path, sizeof path, "%s/disc-text.txt", out);
    char record[1024];
    assert(read_file(path, record, sizeof record) == 0);
    assert(strstr(record, "languages = en") != NULL);
    assert(strstr(record, "font = res/Msg/fontres.arc") != NULL);
    assert(strstr(record, "archive.0 = res/Msg/bmgres.arc 640672") != NULL);
    BluewakeDiscText again;
    assert(bluewake_disc_text_read(out, &again) == 0);
    assert(strcmp(again.tags, "en") == 0);
    assert(strcmp(again.languages, "English") == 0);  // the names, from the tags
    assert(again.archive_count == 3);
    assert(again.has_font == 1);

    // 3. A PAL disc: five numbered archives, one per language.
    snprintf(iso, sizeof iso, "%s/pal.iso", root);
    pal_entries(entries, 0, (uint32_t)arc_size);
    write_image(iso, entries, 11, arc, arc_size, sha);
    setenv("BLUEWAKE_ACCEPT_DOL_SHA1", sha, 1);
    error[0] = '\0';
    assert(bluewake_disc_text_scan(iso, &text, error, sizeof error) == 0);
    assert(strcmp(text.tags, "en,de,fr,es,it") == 0);
    assert(strcmp(text.languages, "English, German, French, Spanish, Italian") == 0);
    assert(text.pal == 1);
    assert(text.archive_count == 6);  // data0 .. data4 and the font
    assert(text.has_font == 1);

    // 4. A disc with no message archive says so instead of guessing.
    snprintf(iso, sizeof iso, "%s/empty.iso", root);
    entries[0] = (Entry){"", 1, 1, 0, 0};
    write_image(iso, entries, 1, arc, arc_size, sha);
    error[0] = '\0';
    assert(bluewake_disc_text_scan(iso, &text, error, sizeof error) == 0);
    assert(strcmp(text.languages, "Unknown") == 0);
    assert(text.archive_count == 0);

    free(arc);
    printf("disc_text_scan_test: 4 cases pass (a USA disc reads as English, a PAL "
           "disc as five languages, the import's record reads back, and a disc "
           "with no text says Unknown)\n");
    return 0;
}
