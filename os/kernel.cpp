typedef unsigned char uint8_t;
typedef signed char int8_t;
typedef unsigned short uint16_t;
typedef unsigned int uint32_t;
typedef signed int int32_t;
typedef unsigned long long uint64_t;
typedef signed long long int64_t;
typedef unsigned long long uintptr_t;

static void put_pixel(int x, int y, uint32_t color);
static void pixel(uint16_t x, uint16_t y, uint8_t color);
static void draw_start_menu_applications();
static void draw_start_menu_actions();
static void restore_mouse_cursor();
static void draw_mouse_cursor();
static void handle_mouse_packet();
static void close_context_menu();
static void refresh_file_manager_volume();
static void reload_file_manager_directory();
static void redraw_file_manager();
static void copy_zex_literal(char* destination, uint32_t capacity,
                             const char* source);
static void append_text(char* destination, uint32_t capacity,
                        const char* source);
static void begin_create_dialog(bool directory);
static void draw_create_dialog();
static bool handle_create_dialog_key(uint8_t scan_code, bool extended);
static void paste_file_manager_clipboard(bool file_manager);
extern "C" bool mpt_initialize();
extern "C" uint32_t mpt_disk_count();
extern "C" bool mpt_read_sector(uint32_t disk, uint32_t lba,
                                uint8_t* destination);
extern "C" bool mpt_write_sector(uint32_t disk, uint32_t lba,
                                 const uint8_t* source);

#include <logo_data.h>
#include <mouse_cursor_data.h>
#include <file_icons.h>
#include <zex_apps.h>
#include "chinese_font.h"
#include "../HZKX/asc48_map.h"
#include "ascii_font.h"
#include <cstddef>

static volatile uint32_t* framebuffer;
static uint32_t* render_target;
static uint32_t screen_width;
static uint32_t screen_height;
static uint32_t screen_pitch;
static bool start_menu_open;
static int mouse_x;
static int mouse_y;
static uint8_t mouse_packet[3];
static uint8_t mouse_packet_stage;
static uint8_t mouse_buttons;
static bool mouse_cursor_drawn;
static bool keyboard_extended;
static bool keyboard_alt_down;
static uint8_t menu_selection;
static const uint32_t desktop_icon_source_size = 96;
static const uint32_t desktop_icon_size = 64;
static const uint32_t no_pending_zex_program = 0xFFFFFFFF;
static bool context_menu_open;
static bool context_menu_new_open;
static bool context_menu_file_manager;
static int context_menu_x;
static int context_menu_y;
static uint32_t mouse_cursor_background[MOUSE_CURSOR_WIDTH * MOUSE_CURSOR_HEIGHT];
static uint8_t mouse_cursor_coverage[MOUSE_CURSOR_WIDTH * MOUSE_CURSOR_HEIGHT];
static uint8_t mouse_cursor_shade[MOUSE_CURSOR_WIDTH * MOUSE_CURSOR_HEIGHT];
static uint32_t desktop_icon_source[
    desktop_icon_source_size * desktop_icon_source_size
];
static const uintptr_t backbuffer_address = 0x01000000;
// Preserve the clean desktop so overlays only need to redraw their own bounds.
static const uintptr_t desktop_cache_address = 0x02000000;
static const uintptr_t start_menu_cache_address = 0x02800000;
static const uint32_t start_menu_width = 570;
static const uint32_t start_menu_height = 530;
static const uintptr_t wallpaper_address = 0x03000000;
static const uint32_t wallpaper_lba = 265;
static const uintptr_t zex_load_address = 0x00400000;
static const uint32_t wallpaper_width = 1920;
static const uint32_t wallpaper_height = 1080;
static const uint32_t file_manager_columns = 6;
static const uint32_t file_manager_rows = 4;
static const uint32_t file_manager_visible_entries =
    file_manager_columns * file_manager_rows;
static const uint32_t file_manager_entry_limit = 128;
static bool create_dialog_open;
static bool create_dialog_directory;
static bool create_dialog_file_manager;
static uint8_t create_dialog_volume;
static uint32_t create_dialog_parent_cluster;
static uint8_t create_dialog_name_length;
static char create_dialog_name[13];
static char create_dialog_error[48];

struct ZexRegisterFrame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rdi, rsi, rbp, rdx, rcx, rbx, rax;
    uint64_t rip, cs, rflags;
};

struct ZexIdtEntry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed));

struct ZexProgram {
    const uint8_t* image;
    uint32_t image_size;
};

struct ZexRuntime {
    bool running;
    bool window_open;
    bool close_requested;
    bool file_manager;
    uint32_t code_end;
    uint32_t data_start;
    uint32_t data_end;
    int window_width;
    int window_height;
    int window_x;
    int window_y;
    uint32_t window_order;
    char title[64];
    char message[128];
};

struct FatVolume {
    uint8_t ata_drive;
    uint8_t fat_type;
    uint8_t sectors_per_cluster;
    uint8_t fat_count;
    uint16_t reserved_sectors;
    uint16_t root_entry_count;
    uint32_t partition_start;
    uint32_t partition_sectors;
    uint32_t total_sectors;
    uint32_t fat_sectors;
    uint32_t root_cluster;
    uint32_t root_sector;
    uint32_t root_sectors;
    uint32_t data_sector;
    bool mounted;
};

struct FileManagerEntry {
    char name[64];
    uint8_t short_name[11];
    uint8_t attributes;
    uint32_t cluster;
    uint32_t size;
    bool directory;
};

static ZexIdtEntry zex_idt[256];
static uint8_t zex_idtr[10];
static ZexRuntime zex_runtime;
static FatVolume file_manager_volumes[2];
static FileManagerEntry file_manager_entries[file_manager_entry_limit];
static uint32_t file_manager_entry_count;
static uint32_t file_manager_selected;
static uint32_t file_manager_scroll;
static uint32_t file_manager_directory_cluster;
static uint32_t file_manager_parent_clusters[16];
static char file_manager_parent_names[16][64];
static uint8_t file_manager_parent_depth;
static uint8_t file_manager_volume_index;
static bool file_manager_entries_truncated;
static bool file_manager_read_error;
static char file_manager_status[128];
static char file_manager_feedback[96];
static uint16_t file_manager_long_name[260];
static uint8_t ata_sector_buffer[512];
static uint8_t fat_sector_buffer[512];
static uint8_t directory_sector_buffer[512];
static uint8_t copy_sector_buffer[512];
static uint8_t copy_directory_entries[16][128][32];
static FileManagerEntry file_manager_clipboard_entry;
static uint8_t file_manager_clipboard_volume;
static bool file_manager_clipboard_valid;
static bool start_menu_cache_ready;
static ZexRuntime zex_window_states[5];
static uint32_t active_zex_program;
static uint32_t focused_zex_program;
static uint32_t pending_zex_program = no_pending_zex_program;
static uint32_t next_window_order;
static bool pending_start_menu;
static const ZexProgram zex_programs[] = {
    { zex_filemgr, zex_filemgr_size },
    { zex_notepad, zex_notepad_size },
    { zex_browser, zex_browser_size },
    { zex_settings, zex_settings_size },
    { zex_terminal, zex_terminal_size }
};
static const char* const zex_program_names[] = {
    "文件管理器", "记事本", "浏览器", "设置", "终端"
};

extern "C" void zex_interrupt_handler();
extern "C" void zex_exit_trampoline();
extern "C" void zex_call_entry(uint64_t entry);
extern "C" void zex_syscall_dispatch(ZexRegisterFrame* registers);

static void run_zex_file_manager();
static void run_zex_program(uint32_t program_index);
static void file_manager_select_mouse_row();
static void handle_file_manager_key(uint8_t scan_code, bool extended);
static void render_zex_window();
static void render_open_zex_windows();
static void refresh_taskbar();
static void select_zex_window(uint32_t program_index);
static void close_zex_window(uint32_t program_index);
static void cache_rect(
    uintptr_t destination_address,
    uint32_t destination_stride,
    int x,
    int y,
    int width,
    int height
);
static __attribute__((noreturn)) void restart_system();
static __attribute__((noreturn)) void shutdown_system();

static inline void copy_to_framebuffer(
    volatile uint32_t* destination,
    const uint32_t* source,
    uint32_t pixel_count
) {
    __asm__ volatile(
        "cld; rep movsl"
        : "+D"(destination), "+S"(source), "+c"(pixel_count)
        :
        : "memory"
    );
}

static void initialize_mouse_cursor() {
    for (int index = 0; index < MOUSE_CURSOR_WIDTH * MOUSE_CURSOR_HEIGHT; ++index) {
        mouse_cursor_background[index] = 0;
        mouse_cursor_coverage[index] = 0;
        mouse_cursor_shade[index] = 0;
    }
    for (int row = 0; row < MOUSE_CURSOR_HEIGHT; ++row) {
        for (int column = 0; column < MOUSE_CURSOR_WIDTH; ++column) {
            const int index = row * MOUSE_CURSOR_WIDTH + column;
            mouse_cursor_coverage[index] = mouse_cursor_alpha[index];
            mouse_cursor_shade[index] = mouse_cursor_luma[index];
        }
    }
}

static const uint32_t logo_colors[16] = {
    0x000000, 0x172554, 0x14532D, 0x155E75,
    0x7F1D1D, 0x701A75, 0x854D0E, 0xCBD5E1,
    0x64748B, 0x60A5FA, 0x4ADE80, 0x67E8F9,
    0xF87171, 0xE879F9, 0x75D8FF, 0xFFFFFF
};

static void pixel(uint16_t x, uint16_t y, uint8_t color) {
    put_pixel(x, y, logo_colors[color & 15]);
}

static uint32_t mix_color(uint32_t a, uint32_t b, uint32_t amount, uint32_t total) {
    const uint32_t inverse = total - amount;
    const uint32_t red = (((a >> 16) & 255) * inverse + ((b >> 16) & 255) * amount) / total;
    const uint32_t green = (((a >> 8) & 255) * inverse + ((b >> 8) & 255) * amount) / total;
    const uint32_t blue = ((a & 255) * inverse + (b & 255) * amount) / total;
    return (red << 16) | (green << 8) | blue;
}

static void put_pixel(int x, int y, uint32_t color) {
    if (x >= 0 && y >= 0 && static_cast<uint32_t>(x) < screen_width &&
        static_cast<uint32_t>(y) < screen_height) {
        framebuffer[static_cast<uint32_t>(y) * (screen_pitch / 4) + static_cast<uint32_t>(x)] = color;
    }
}

static void fill_rect(int x, int y, int width, int height, uint32_t color) {
    if (width <= 0 || height <= 0) return;
    int left = x < 0 ? 0 : x;
    int top = y < 0 ? 0 : y;
    int right = x + width > static_cast<int>(screen_width) ? static_cast<int>(screen_width) : x + width;
    int bottom = y + height > static_cast<int>(screen_height) ? static_cast<int>(screen_height) : y + height;
    for (int row = top; row < bottom; ++row) {
        uint32_t* line = render_target + static_cast<uint32_t>(row) * (screen_pitch / 4) + left;
        for (int column = left; column < right; ++column) *line++ = color;
    }
}

static void draw_triangle(int x1, int y1, int x2, int y2, int x3, int y3, uint32_t color) {
    if (y1 > y2) { int t=x1; x1=x2; x2=t; t=y1; y1=y2; y2=t; }
    if (y2 > y3) { int t=x2; x2=x3; x3=t; t=y2; y2=y3; y3=t; }
    if (y1 > y2) { int t=x1; x1=x2; x2=t; t=y1; y1=y2; y2=t; }
    for (int y = y1; y <= y3; ++y) {
        if (y < 0 || y >= static_cast<int>(screen_height)) continue;
        int long_x = x1 + (y3 == y1 ? 0 : (x3 - x1) * (y - y1) / (y3 - y1));
        int short_x;
        if (y < y2) short_x = x1 + (y2 == y1 ? 0 : (x2 - x1) * (y - y1) / (y2 - y1));
        else short_x = x2 + (y3 == y2 ? 0 : (x3 - x2) * (y - y2) / (y3 - y2));
        if (long_x > short_x) { int t = long_x; long_x = short_x; short_x = t; }
        fill_rect(long_x, y, short_x - long_x + 1, 1, color);
    }
}

static int find_chinese_glyph(uint32_t codepoint) {
    for (int index = 0; index < CHINESE_GLYPH_COUNT; ++index) {
        if (chinese_glyph_codepoints[index] == codepoint) return index;
    }
    return -1;
}

static void draw_chinese_glyph(int glyph_index, int x, int y, int scale, uint32_t color) {
    if (glyph_index < 0) return;
    const uint8_t* bitmap = chinese_glyph_bitmaps[glyph_index];
    for (int row = 0; row < 24; ++row) {
        for (int column = 0; column < 24; ++column) {
            if (bitmap[row * 3 + column / 8] & (0x80 >> (column & 7))) {
                fill_rect(x + column * scale, y + row * scale, scale, scale, color);
            }
        }
    }
}

static bool ascii_source_pixel(const uint8_t* bitmap, int x, int y) {
    return (bitmap[y * 6 + x / 8] & (0x80 >> (x & 7))) != 0;
}

static int draw_ascii_character(char value, int x, int y, int scale, uint32_t color) {
    const uint8_t* bitmap = asc48_get_bitmap(value, ascii_glyph_bitmaps[0]);
    if (bitmap == NULL) {
        const int pixel_scale = scale * 3;
        if (value == '.') {
            fill_rect(x, y + 6 * pixel_scale, pixel_scale, pixel_scale, color);
            return 6 * scale;
        }
        if (value == '-') {
            fill_rect(x, y + 3 * pixel_scale, 4 * pixel_scale, pixel_scale, color);
            return 15 * scale;
        }
        return 15 * scale;
    }

    int first_column = 48;
    int last_column = -1;
    for (int source_y = 0; source_y < 48; ++source_y) {
        for (int source_x = 0; source_x < 48; ++source_x) {
            if (!ascii_source_pixel(bitmap, source_x, source_y)) continue;
            if (source_x < first_column) first_column = source_x;
            if (source_x > last_column) last_column = source_x;
        }
    }
    if (last_column < first_column) return 15 * scale;

    const uint32_t row_stride = screen_pitch / 4;
    const int source_width = last_column - first_column + 1;
    const int output_width = (source_width * scale + 1) / 2;
    const int output_height = 24 * scale;
    for (int output_y = 0; output_y < output_height; ++output_y) {
        const int target_y = y + output_y;
        if (target_y < 0 || target_y >= static_cast<int>(screen_height)) continue;
        uint32_t* line = render_target + static_cast<uint32_t>(target_y) * row_stride;
        for (int output_x = 0; output_x < output_width; ++output_x) {
            int coverage = 0;
            for (int sample_y = 0; sample_y < 2; ++sample_y) {
                const int source_y =
                    (output_y * 2 + sample_y) / scale;
                for (int sample_x = 0; sample_x < 2; ++sample_x) {
                    const int source_x = first_column +
                        (output_x * 2 + sample_x) / scale;
                    if (source_x <= last_column &&
                        ascii_source_pixel(bitmap, source_x, source_y)) {
                        ++coverage;
                    }
                }
            }
            const int target_x = x + output_x;
            if (coverage == 0 || target_x < 0 ||
                target_x >= static_cast<int>(screen_width)) continue;
            line[target_x] = mix_color(line[target_x], color,
                                       static_cast<uint32_t>(coverage), 4);
        }
    }
    return output_width + 2 * scale;
}

static void draw_text(const char* text, int x, int y, int scale, uint32_t color) {
    const uint8_t* current = reinterpret_cast<const uint8_t*>(text);
    while (*current) {
        uint32_t codepoint;
        if (*current < 0x80) {
            codepoint = *current++;
        } else if ((*current & 0xE0) == 0xC0 && current[1] != 0) {
            codepoint = ((*current & 0x1F) << 6) | (current[1] & 0x3F);
            current += 2;
        } else if ((*current & 0xF0) == 0xE0 && current[1] != 0 && current[2] != 0) {
            codepoint = ((*current & 0x0F) << 12) |
                        ((current[1] & 0x3F) << 6) | (current[2] & 0x3F);
            current += 3;
        } else {
            ++current;
            x += 24 * scale;
            continue;
        }

        if (codepoint >= 0x4E00 && codepoint <= 0x9FFF) {
            draw_chinese_glyph(find_chinese_glyph(codepoint), x, y, scale, color);
            x += 24 * scale;
        } else if (codepoint == ' ') {
            x += 7 * scale;
        } else {
            x += draw_ascii_character(static_cast<char>(codepoint), x, y, scale, color);
        }
    }
}

static void decode_logo_row(
    uint8_t* row,
    uint32_t& run_offset,
    uint32_t& run_remaining,
    uint8_t& run_value
) {
    for (int column = 0; column < LOGO_WIDTH; ++column) {
        if (run_remaining == 0) {
            run_remaining = logo_alpha_rle[run_offset++];
            run_value = logo_alpha_rle[run_offset++];
        }
        row[column] = run_value;
        --run_remaining;
    }
}

static void draw_logo(int x, int y, int output_size) {
    if (output_size <= 0) return;
    uint8_t row[LOGO_WIDTH];
    uint32_t run_offset = 0;
    uint32_t run_remaining = 0;
    uint8_t run_value = 0;
    for (int source_y = 0; source_y < LOGO_HEIGHT; ++source_y) {
        decode_logo_row(row, run_offset, run_remaining, run_value);
        const int top = y + source_y * output_size / LOGO_HEIGHT;
        const int bottom = y + (source_y + 1) * output_size / LOGO_HEIGHT;
        for (int source_x = 0; source_x < LOGO_WIDTH; ++source_x) {
            const uint8_t alpha = row[source_x];
            if (alpha == 0) continue;
            const int left = x + source_x * output_size / LOGO_WIDTH;
            const int right = x + (source_x + 1) * output_size / LOGO_WIDTH;
            if (alpha == 15) {
                fill_rect(left, top, right - left, bottom - top, logo_colors[14]);
                continue;
            }

            const int first_y = top < 0 ? 0 : top;
            const int last_y = bottom > static_cast<int>(screen_height)
                ? static_cast<int>(screen_height) : bottom;
            const int first_x = left < 0 ? 0 : left;
            const int last_x = right > static_cast<int>(screen_width)
                ? static_cast<int>(screen_width) : right;
            for (int target_y = first_y; target_y < last_y; ++target_y) {
                uint32_t* line = render_target +
                    static_cast<uint32_t>(target_y) * (screen_pitch / 4);
                for (int target_x = first_x; target_x < last_x; ++target_x) {
                    line[target_x] = mix_color(line[target_x], logo_colors[14],
                        static_cast<uint32_t>(alpha * 17), 255);
                }
            }
        }
    }
}

static void fill_rounded_rect_gradient(
    int x,
    int y,
    int width,
    int height,
    int radius,
    uint32_t top_color,
    uint32_t bottom_color
) {
    if (width <= 0 || height <= 0) return;
    if (radius * 2 > width) radius = width / 2;
    if (radius * 2 > height) radius = height / 2;

    const int radius_squared = radius * radius;
    for (int row = 0; row < height; ++row) {
        int inset = 0;
        int distance_from_corner = 0;
        if (row < radius) distance_from_corner = radius - row;
        else if (row >= height - radius) distance_from_corner = row - (height - radius - 1);

        while (inset < radius &&
               (radius - inset) * (radius - inset) +
                   distance_from_corner * distance_from_corner > radius_squared) {
            ++inset;
        }
        const uint32_t color = mix_color(
            top_color, bottom_color, static_cast<uint32_t>(row),
            static_cast<uint32_t>(height > 1 ? height - 1 : 1));
        fill_rect(x + inset, y + row, width - inset * 2, 1, color);
    }
}

static void draw_app_icon(int x, int y, bool explorer) {
    fill_rounded_rect_gradient(x, y, 96, 96, 20, 0x0A4D83, 0x07365F);
    fill_rounded_rect_gradient(x + 2, y + 2, 92, 92, 18, 0x51C5F5, 0x1672B8);
    fill_rounded_rect_gradient(x + 5, y + 5, 86, 86, 15, 0x35A8E5, 0x125B9C);

    if (explorer) {
        fill_rounded_rect_gradient(x + 14, y + 39, 68, 43, 8, 0x9A5B12, 0x623A13);
        fill_rounded_rect_gradient(x + 19, y + 28, 35, 18, 6, 0xFFE89C, 0xEBAF3B);
        fill_rounded_rect_gradient(x + 15, y + 34, 66, 43, 8, 0xFFE17A, 0xD98A20);
        fill_rounded_rect_gradient(x + 22, y + 39, 51, 31, 5, 0xFFFFFF, 0xDDEFFF);
        fill_rounded_rect_gradient(x + 28, y + 46, 34, 3, 1, 0x91B7D1, 0x6D9AB9);
        fill_rounded_rect_gradient(x + 28, y + 53, 27, 3, 1, 0xA7C7DA, 0x83ACC5);
        fill_rounded_rect_gradient(x + 28, y + 60, 31, 3, 1, 0xA7C7DA, 0x83ACC5);
        fill_rounded_rect_gradient(x + 18, y + 54, 63, 23, 6, 0xFFD66A, 0xE99A2A);
        fill_rounded_rect_gradient(x + 20, y + 54, 57, 4, 2, 0xFFF0A8, 0xF6C74D);
    } else {
        fill_rounded_rect_gradient(x + 18, y + 15, 60, 51, 7, 0xE6F8FF, 0x8AC9EA);
        fill_rounded_rect_gradient(x + 22, y + 19, 52, 41, 4, 0x173E68, 0x0E2D50);
        fill_rounded_rect_gradient(x + 26, y + 23, 44, 33, 2, 0x6ACAF3, 0x227DBB);
        fill_rounded_rect_gradient(x + 27, y + 24, 19, 14, 2, 0xC4F4FF, 0x72D2F5);
        fill_rounded_rect_gradient(x + 50, y + 24, 19, 14, 2, 0x8BE0FF, 0x48ACE4);
        fill_rounded_rect_gradient(x + 27, y + 41, 19, 14, 2, 0x79D8FA, 0x3F9DD8);
        fill_rounded_rect_gradient(x + 50, y + 41, 19, 14, 2, 0xB4EEFF, 0x66BFE8);
        fill_rounded_rect_gradient(x + 42, y + 65, 12, 13, 3, 0xE8F7FF, 0x9ACBE7);
        fill_rounded_rect_gradient(x + 31, y + 77, 34, 6, 3, 0xF2FBFF, 0x9FCBE3);
    }
}

static void draw_desktop_app_icon_source(int x, int y, uint8_t app) {
    if (app < 2) {
        draw_app_icon(x, y, app == 0);
        return;
    }

    fill_rounded_rect_gradient(x, y, 96, 96, 20, 0x0A4D83, 0x07365F);
    fill_rounded_rect_gradient(x + 2, y + 2, 92, 92, 18, 0x51C5F5, 0x1672B8);
    fill_rounded_rect_gradient(x + 5, y + 5, 86, 86, 15, 0x35A8E5, 0x125B9C);

    if (app == 2) {
        fill_rounded_rect_gradient(x + 25, y + 14, 48, 66, 6, 0xF7FCFF, 0xC9DFEE);
        fill_rounded_rect_gradient(x + 31, y + 22, 36, 4, 2, 0x2495D0, 0x1271B2);
        fill_rounded_rect_gradient(x + 32, y + 34, 33, 3, 1, 0x91ABC0, 0x7290A9);
        fill_rounded_rect_gradient(x + 32, y + 43, 30, 3, 1, 0x91ABC0, 0x7290A9);
        fill_rounded_rect_gradient(x + 32, y + 52, 33, 3, 1, 0x91ABC0, 0x7290A9);
        fill_rounded_rect_gradient(x + 32, y + 61, 24, 3, 1, 0x91ABC0, 0x7290A9);
    } else if (app == 3) {
        fill_rect(x + 16, y + 45, 64, 4, 0xD7F5FF);
        fill_rect(x + 46, y + 16, 4, 64, 0xD7F5FF);
        fill_rounded_rect_gradient(x + 18, y + 18, 60, 60, 30, 0x75D8FF, 0x1268A7);
        fill_rect(x + 20, y + 45, 56, 4, 0xD7F5FF);
        fill_rect(x + 46, y + 20, 4, 56, 0xD7F5FF);
        fill_rounded_rect_gradient(x + 31, y + 22, 34, 6, 3, 0xD7F5FF, 0x83D5F8);
        fill_rounded_rect_gradient(x + 31, y + 68, 34, 6, 3, 0xD7F5FF, 0x83D5F8);
    } else if (app == 4) {
        for (int spoke = 0; spoke < 8; ++spoke) {
            const int offset = (spoke & 1) ? 13 : 5;
            fill_rounded_rect_gradient(x + 43, y + offset, 10, 20, 4,
                                       0xE7F7FF, 0x9CCDE7);
            if (spoke < 4) {
                fill_rounded_rect_gradient(x + offset, y + 43, 20, 10, 4,
                                           0xE7F7FF, 0x9CCDE7);
            }
        }
        fill_rounded_rect_gradient(x + 25, y + 25, 46, 46, 23, 0xE7F7FF, 0x8CBAD8);
        fill_rounded_rect_gradient(x + 36, y + 36, 24, 24, 12, 0x17446C, 0x0B2F51);
    } else {
        fill_rounded_rect_gradient(x + 15, y + 20, 66, 50, 8, 0xE8F7FF, 0x9BCBE7);
        fill_rounded_rect_gradient(x + 20, y + 25, 56, 39, 4, 0x13253B, 0x071421);
        draw_triangle(x + 29, y + 36, x + 37, y + 43, x + 29, y + 50, 0x65D7FF);
        fill_rounded_rect_gradient(x + 41, y + 47, 22, 3, 1, 0xA5F18B, 0x65C75B);
        fill_rounded_rect_gradient(x + 38, y + 71, 20, 8, 3, 0xE8F7FF, 0x9BCBE7);
        fill_rounded_rect_gradient(x + 29, y + 79, 38, 5, 2, 0xE8F7FF, 0x9BCBE7);
    }
}

static void draw_desktop_app_icon(int x, int y, uint8_t app) {
    uint32_t* const target = render_target;
    const uint32_t row_stride = screen_pitch / 4;
    for (uint32_t row = 0; row < desktop_icon_source_size; ++row) {
        const uint32_t* source = target +
            static_cast<uint32_t>(y + row) * row_stride + x;
        uint32_t* destination =
            desktop_icon_source + row * desktop_icon_source_size;
        for (uint32_t column = 0; column < desktop_icon_source_size; ++column) {
            destination[column] = source[column];
        }
    }

    const uint32_t saved_width = screen_width;
    const uint32_t saved_height = screen_height;
    const uint32_t saved_pitch = screen_pitch;
    render_target = desktop_icon_source;
    screen_width = desktop_icon_source_size;
    screen_height = desktop_icon_source_size;
    screen_pitch = desktop_icon_source_size * sizeof(uint32_t);
    draw_desktop_app_icon_source(0, 0, app);
    render_target = target;
    screen_width = saved_width;
    screen_height = saved_height;
    screen_pitch = saved_pitch;

    for (uint32_t row = 0; row < desktop_icon_size; ++row) {
        const int32_t source_y_fixed = static_cast<int32_t>(
            (2 * row + 1) * desktop_icon_source_size * 32768 /
            desktop_icon_size
        ) - 32768;
        const uint32_t source_y = source_y_fixed <= 0
            ? 0 : static_cast<uint32_t>(source_y_fixed) >> 16;
        const uint32_t next_y = source_y < desktop_icon_source_size - 1
            ? source_y + 1 : source_y;
        const uint32_t fraction_y = source_y_fixed <= 0
            ? 0 : static_cast<uint32_t>(source_y_fixed) & 0xFFFF;
        uint32_t* destination =
            target + static_cast<uint32_t>(y + row) * row_stride + x;

        for (uint32_t column = 0; column < desktop_icon_size; ++column) {
            const int32_t source_x_fixed = static_cast<int32_t>(
                (2 * column + 1) * desktop_icon_source_size * 32768 /
                desktop_icon_size
            ) - 32768;
            const uint32_t source_x = source_x_fixed <= 0
                ? 0 : static_cast<uint32_t>(source_x_fixed) >> 16;
            const uint32_t next_x = source_x < desktop_icon_source_size - 1
                ? source_x + 1 : source_x;
            const uint32_t fraction_x = source_x_fixed <= 0
                ? 0 : static_cast<uint32_t>(source_x_fixed) & 0xFFFF;
            const uint32_t top = mix_color(
                desktop_icon_source[source_y * desktop_icon_source_size + source_x],
                desktop_icon_source[source_y * desktop_icon_source_size + next_x],
                fraction_x,
                65536
            );
            const uint32_t bottom = mix_color(
                desktop_icon_source[next_y * desktop_icon_source_size + source_x],
                desktop_icon_source[next_y * desktop_icon_source_size + next_x],
                fraction_x,
                65536
            );
            destination[column] = mix_color(top, bottom, fraction_y, 65536);
        }
    }
}

static void draw_desktop_icon_label(const char* text, int center_x, int y,
                                    int characters) {
    const int text_width = characters * 24;
    draw_text(text, center_x - text_width / 2, y, 1, 0xFFFFFF);
}

static int desktop_icon_top(uint8_t app) {
    return 36 + static_cast<int>(app) * 98;
}

static uint32_t desktop_app_at(int x, int y) {
    if (x < 42 || x >= 162) return no_pending_zex_program;
    for (uint8_t app = 0; app < 5; ++app) {
        const int top = desktop_icon_top(app);
        if (y >= top && y < top + 94) return app;
    }
    return no_pending_zex_program;
}

static void draw_taskbar_app_icon(int x, int y, uint8_t app) {
    fill_rounded_rect_gradient(x, y, 42, 48, 7, 0x24506F, 0x142C45);
    if (app == 0) {
        fill_rounded_rect_gradient(x + 9, y + 18, 25, 19, 4,
                                   0xFFD66A, 0xD98A20);
        fill_rounded_rect_gradient(x + 11, y + 13, 13, 8, 3,
                                   0xFFF0A8, 0xEBAF3B);
    } else if (app == 1) {
        fill_rounded_rect_gradient(x + 11, y + 8, 20, 32, 3,
                                   0xFFFFFF, 0xC9DFEE);
        fill_rect(x + 15, y + 16, 12, 2, 0x2495D0);
        fill_rect(x + 15, y + 22, 12, 2, 0x91ABC0);
        fill_rect(x + 15, y + 28, 10, 2, 0x91ABC0);
    } else if (app == 2) {
        fill_rounded_rect_gradient(x + 8, y + 9, 26, 28, 13,
                                   0x9DE8FF, 0x1672B8);
        fill_rect(x + 20, y + 10, 2, 26, 0xE7F7FF);
        fill_rect(x + 9, y + 22, 24, 2, 0xE7F7FF);
    } else if (app == 3) {
        fill_rounded_rect_gradient(x + 9, y + 10, 24, 26, 12,
                                   0xE7F7FF, 0x8CBAD8);
        fill_rounded_rect_gradient(x + 16, y + 17, 10, 12, 5,
                                   0x17446C, 0x0B2F51);
        fill_rect(x + 19, y + 7, 4, 7, 0xE7F7FF);
        fill_rect(x + 19, y + 33, 4, 7, 0xE7F7FF);
        fill_rect(x + 6, y + 21, 7, 4, 0xE7F7FF);
        fill_rect(x + 29, y + 21, 7, 4, 0xE7F7FF);
    } else {
        fill_rounded_rect_gradient(x + 7, y + 11, 28, 24, 4,
                                   0xE8F7FF, 0x9BCBE7);
        fill_rounded_rect_gradient(x + 10, y + 14, 22, 17, 2,
                                   0x13253B, 0x071421);
        draw_triangle(x + 14, y + 18, x + 19, y + 22, x + 14, y + 26,
                      0x65D7FF);
        fill_rect(x + 21, y + 24, 7, 2, 0xA5F18B);
    }
}

static void draw_nova_mark(int x, int y) {
    const uint32_t color = 0x75D8FF;
    fill_rect(x, y, 44, 44, 0x103653);
    fill_rect(x + 2, y + 2, 40, 40, 0x15527A);
    fill_rect(x + 9, y + 10, 6, 24, color);
    fill_rect(x + 29, y + 10, 6, 24, color);
    draw_triangle(x + 15, y + 10, x + 21, y + 10, x + 29, y + 34, color);
    draw_triangle(x + 15, y + 10, x + 23, y + 34, x + 29, y + 34, color);
}

static void draw_taskbar() {
    const int top = static_cast<int>(screen_height) - 76;
    fill_rect(0, top, static_cast<int>(screen_width), 76, 0xE8102033);
    fill_rect(0, top, static_cast<int>(screen_width), 1, 0x31506C);
    fill_rect(22, top + 12, 52, 52, start_menu_open ? 0x15527A : 0x102B45);
    draw_nova_mark(26, top + 16);
    fill_rect(92, top + 18, 1, 40, 0x38516A);
    draw_text("Nova", 116, top + 26, 1, 0xFFFFFF);

    uint32_t slot = 0;
    for (uint8_t app = 0; app < 5; ++app) {
        if (!zex_window_states[app].window_open) continue;
        const int x = 178 + static_cast<int>(slot) * 50;
        if (app == focused_zex_program) {
            fill_rounded_rect_gradient(
                x - 3, top + 7, 48, 54, 7, 0x28729D, 0x183D5B
            );
        }
        draw_taskbar_app_icon(x, top + 14, app);
        ++slot;
    }

    draw_text("64位", static_cast<int>(screen_width) - 220, top + 26, 1, 0xA8C4DB);
    fill_rect(static_cast<int>(screen_width) - 120, top + 24, 1, 30, 0x38516A);
    draw_text("26H2版", static_cast<int>(screen_width) - 130, top + 26, 1, 0x75D8FF);
}

static uint32_t taskbar_app_at(int x, int y) {
    const int top = static_cast<int>(screen_height) - 76;
    if (y < top + 14 || y >= top + 62) return no_pending_zex_program;

    uint32_t slot = 0;
    for (uint32_t app = 0; app < 5; ++app) {
        if (!zex_window_states[app].window_open) continue;
        const int left = 178 + static_cast<int>(slot) * 50;
        if (x >= left && x < left + 42) return app;
        ++slot;
    }
    return no_pending_zex_program;
}

static void refresh_taskbar() {
    render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
    draw_taskbar();
    const int top = static_cast<int>(screen_height) - 76;
    cache_rect(
        desktop_cache_address +
            static_cast<uintptr_t>(top) * screen_width * sizeof(uint32_t),
        screen_width,
        0,
        top,
        static_cast<int>(screen_width),
        76
    );
    render_open_zex_windows();
}

static void draw_wallpaper() {
    const uint16_t* wallpaper =
        reinterpret_cast<const uint16_t*>(wallpaper_address);
    const uint32_t row_stride = screen_pitch / 4;
    for (uint32_t y = 0; y < screen_height; ++y) {
        uint32_t* row = render_target + y * row_stride;
        const uint32_t source_y = y * wallpaper_height / screen_height;
        for (uint32_t x = 0; x < screen_width; ++x) {
            const uint32_t source_x = x * wallpaper_width / screen_width;
            const uint16_t color =
                wallpaper[source_y * wallpaper_width + source_x];
            const uint32_t red5 = (color >> 11) & 31;
            const uint32_t green6 = (color >> 5) & 63;
            const uint32_t blue5 = color & 31;
            const uint32_t red = (red5 << 3) | (red5 >> 2);
            const uint32_t green = (green6 << 2) | (green6 >> 4);
            const uint32_t blue = (blue5 << 3) | (blue5 >> 2);
            row[x] = (red << 16) | (green << 8) | blue;
        }
    }
}

static void draw_start_menu() {
    fill_rect(24, static_cast<int>(screen_height) - 618, 570, 530, 0xE8142942);
    fill_rect(24, static_cast<int>(screen_height) - 618, 6, 530, 0x36BDF0);
    draw_text("开始菜单", 62, static_cast<int>(screen_height) - 574, 1, 0xFFFFFF);
    draw_text("Nova 26H2", 62, static_cast<int>(screen_height) - 536, 1, 0x75D8FF);
    draw_start_menu_applications();
    draw_start_menu_actions();

    fill_rect(52, static_cast<int>(screen_height) - 120, 510, 1, 0x38536F);
    draw_text("按Win键开关菜单", 62, static_cast<int>(screen_height) - 117, 1, 0x9BB1C8);
}

static void present_backbuffer() {
    const uint32_t pixels_per_row = screen_width;
    const uint32_t row_stride = screen_pitch / 4;
    for (uint32_t y = 0; y < screen_height; ++y) {
        volatile uint32_t* destination = framebuffer + y * row_stride;
        const uint32_t* source = render_target + y * row_stride;
        copy_to_framebuffer(destination, source, pixels_per_row);
    }
}

static void present_rect(int x, int y, int width, int height) {
    const int left = x < 0 ? 0 : x;
    const int top = y < 0 ? 0 : y;
    const int right = x + width > static_cast<int>(screen_width)
        ? static_cast<int>(screen_width) : x + width;
    const int bottom = y + height > static_cast<int>(screen_height)
        ? static_cast<int>(screen_height) : y + height;
    const uint32_t row_stride = screen_pitch / 4;
    for (int row = top; row < bottom; ++row) {
        volatile uint32_t* destination = framebuffer + static_cast<uint32_t>(row) * row_stride + left;
        const uint32_t* source = render_target + static_cast<uint32_t>(row) * row_stride + left;
        copy_to_framebuffer(destination, source, static_cast<uint32_t>(right - left));
    }
}

static void copy_cached_rect(
    uintptr_t source_address,
    uint32_t source_stride,
    int x,
    int y,
    int width,
    int height
) {
    const int left = x < 0 ? 0 : x;
    const int top = y < 0 ? 0 : y;
    const int right = x + width > static_cast<int>(screen_width)
        ? static_cast<int>(screen_width) : x + width;
    const int bottom = y + height > static_cast<int>(screen_height)
        ? static_cast<int>(screen_height) : y + height;
    const uint32_t row_stride = screen_pitch / 4;
    const uint32_t* source = reinterpret_cast<const uint32_t*>(source_address);
    render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
    for (int row = top; row < bottom; ++row) {
        volatile uint32_t* destination = reinterpret_cast<volatile uint32_t*>(
            render_target + static_cast<uint32_t>(row) * row_stride + left
        );
        const uint32_t* source_row = source +
            static_cast<uint32_t>(row - y) * source_stride + (left - x);
        copy_to_framebuffer(
            destination,
            source_row,
            static_cast<uint32_t>(right - left)
        );
    }
}

static void restore_desktop_rect(int x, int y, int width, int height) {
    const uintptr_t desktop_rect = desktop_cache_address +
        (static_cast<uintptr_t>(y) * screen_width + static_cast<uint32_t>(x)) *
            sizeof(uint32_t);
    copy_cached_rect(
        desktop_rect,
        screen_width,
        x,
        y,
        width,
        height
    );
}

static void cache_rect(
    uintptr_t destination_address,
    uint32_t destination_stride,
    int x,
    int y,
    int width,
    int height
) {
    const uint32_t row_stride = screen_pitch / 4;
    const uint32_t* source = render_target;
    uint32_t* destination = reinterpret_cast<uint32_t*>(destination_address);
    for (int row = 0; row < height; ++row) {
        const uint32_t* source_row =
            source + static_cast<uint32_t>(y + row) * row_stride + x;
        uint32_t* destination_row =
            destination + static_cast<uint32_t>(row) * destination_stride;
        for (int column = 0; column < width; ++column) {
            destination_row[column] = source_row[column];
        }
    }
}

static void draw_start_menu_actions() {
    const int restart_y = static_cast<int>(screen_height) - 264;
    const int shutdown_y = static_cast<int>(screen_height) - 204;
    fill_rect(52, restart_y, 510, 52, menu_selection == 5 ? 0x24506F : 0x182F4A);
    fill_rect(68, restart_y + 8, 36, 36, 0x14577A);
    draw_text("重启", 120, restart_y + 14, 1, 0xFFFFFF);
    fill_rect(52, shutdown_y, 510, 52, menu_selection == 6 ? 0x24506F : 0x182F4A);
    fill_rect(68, shutdown_y + 8, 36, 36, 0x673844);
    draw_text("关机", 120, shutdown_y + 14, 1, 0xFFFFFF);
}

static void draw_start_menu_applications() {
    const int menu_top = static_cast<int>(screen_height) - 618;
    for (uint8_t app = 0; app < 5; ++app) {
        const int row_y = menu_top + 82 + static_cast<int>(app) * 46;
        fill_rounded_rect_gradient(
            52, row_y, 510, 44, 6,
            menu_selection == app ? 0x24506F : 0x182F4A,
            menu_selection == app ? 0x1B3D5B : 0x13263B
        );
        draw_taskbar_app_icon(58, row_y - 2, app);
        draw_text(zex_program_names[app], 118, row_y + 10, 1, 0xFFFFFF);
    }
}

static void refresh_start_menu_actions() {
    render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
    if (start_menu_cache_ready) {
        copy_cached_rect(
            start_menu_cache_address,
            start_menu_width,
            24,
            static_cast<int>(screen_height) - 618,
            start_menu_width,
            start_menu_height
        );
    }
    draw_start_menu_applications();
    draw_start_menu_actions();
    present_rect(
        24, static_cast<int>(screen_height) - 618,
        start_menu_width, start_menu_height
    );
}

static void draw_desktop();

static void refresh_start_menu() {
    render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
    const int top = static_cast<int>(screen_height) - 618;
    if (start_menu_open) {
        if (start_menu_cache_ready) {
            copy_cached_rect(
                start_menu_cache_address,
                start_menu_width,
                24,
                top,
                start_menu_width,
                start_menu_height
            );
            draw_start_menu_actions();
        } else {
            draw_start_menu();
        }
        present_rect(24, top, 570, 530);
        return;
    }

    render_open_zex_windows();
}

static void draw_file_manager_item_icon(int x, int y, bool directory) {
    const uint8_t* runs = directory
        ? file_manager_folder_icon_rle : file_manager_file_icon_rle;
    const uint32_t run_length = directory
        ? sizeof(file_manager_folder_icon_rle)
        : sizeof(file_manager_file_icon_rle);
    const uint32_t row_stride = screen_pitch / 4;
    uint32_t run_offset = 0;
    uint32_t run_remaining = 0;
    uint8_t palette_index = 0;
    for (uint32_t source_y = 0; source_y < FILE_MANAGER_ICON_HEIGHT; ++source_y) {
        const int target_y = y + static_cast<int>(source_y);
        for (uint32_t source_x = 0; source_x < FILE_MANAGER_ICON_WIDTH; ++source_x) {
            if (run_remaining == 0) {
                if (run_offset + 1 >= run_length) return;
                run_remaining = runs[run_offset++];
                palette_index = runs[run_offset++];
            }
            --run_remaining;
            const uint32_t color = file_manager_icon_palette[palette_index];
            const uint32_t alpha = color >> 24;
            const int target_x = x + static_cast<int>(source_x);
            if (alpha != 0 && target_x >= 0 &&
                target_x < static_cast<int>(screen_width) &&
                target_y >= 0 && target_y < static_cast<int>(screen_height)) {
                uint32_t* row = render_target +
                    static_cast<uint32_t>(target_y) * row_stride;
                const uint32_t rgb = color & 0x00FFFFFF;
                row[target_x] = alpha == 255
                    ? rgb : mix_color(row[target_x], rgb, alpha, 255);
            }
        }
    }
}

static void draw_file_manager_item_name(const char* name, int x, int y) {
    char label[64];
    uint8_t glyph_bytes[64];
    uint8_t glyph_widths[64];
    uint32_t glyph_count = 0;
    uint32_t source = 0;
    uint32_t output = 0;
    uint32_t width = 0;
    bool truncated = false;
    while (name[source] != '\0') {
        const uint8_t lead = static_cast<uint8_t>(name[source]);
        const uint32_t byte_count = lead < 0x80 ? 1 :
            ((lead & 0xE0) == 0xC0 ? 2 :
             ((lead & 0xF0) == 0xE0 ? 3 :
              ((lead & 0xF8) == 0xF0 ? 4 : 1)));
        uint32_t glyph_width = lead < 0x80
            ? (lead == ' ' ? 7 : 13) : 24;
        if (width + glyph_width > 104 ||
            output + byte_count >= sizeof(label) ||
            glyph_count >= sizeof(glyph_bytes)) {
            truncated = true;
            break;
        }
        glyph_bytes[glyph_count] = static_cast<uint8_t>(byte_count);
        glyph_widths[glyph_count] = static_cast<uint8_t>(glyph_width);
        ++glyph_count;
        for (uint32_t byte = 0; byte < byte_count && name[source + byte] != '\0';
             ++byte) {
            label[output++] = name[source + byte];
        }
        source += byte_count;
        width += glyph_width;
    }
    if (name[source] != '\0') truncated = true;
    if (truncated && output + 3 < sizeof(label)) {
        while (width > 80 && glyph_count != 0) {
            --glyph_count;
            output -= glyph_bytes[glyph_count];
            width -= glyph_widths[glyph_count];
        }
        label[output++] = '.';
        label[output++] = '.';
        label[output++] = '.';
    }
    label[output] = '\0';
    draw_text(label, x, y, 1, 0xFFFFFF);
}

static void draw_file_manager() {
    const int x = zex_runtime.window_x;
    const int y = zex_runtime.window_y;
    const int content_left = x + 20;
    const int content_top = y + 64;
    const int content_height = zex_runtime.window_height - 84;
    const int sidebar_width = 132;
    const int divider_x = content_left + sidebar_width + 7;
    const int main_left = divider_x + 14;
    const int main_right = x + zex_runtime.window_width - 20;
    const int toolbar_y = content_top + 4;
    const int action_toolbar_y = toolbar_y + 38;
    const int parent_x = main_right - 170;
    const int refresh_x = main_right - 82;

    fill_rounded_rect_gradient(content_left, content_top, sidebar_width,
                               content_height, 8, 0x152C43, 0x10253B);
    fill_rect(divider_x, content_top, 12, content_height, 0xF0F5FA);

    for (uint8_t volume = 0; volume < 2; ++volume) {
        const int button_y = content_top + 12 + volume * 46;
        const bool active = file_manager_volume_index == volume;
        const bool mounted = file_manager_volumes[volume].mounted;
        const uint32_t first = active ? 0x28618C : 0x214766;
        const uint32_t second = active ? 0x17466D : 0x19354E;
        fill_rounded_rect_gradient(content_left + 10, button_y, 112, 38, 6,
                                   mounted ? first : 0x35485A,
                                   mounted ? second : 0x293A4A);
        draw_text(volume == 0 ? "数据盘 A:" : "共享目录 B:",
                  content_left + 17, button_y + 7, 1,
                  mounted ? (active ? 0xFFFFFF : 0xA9C3D8) : 0x70849A);
    }

    fill_rounded_rect_gradient(main_left, toolbar_y,
                               main_right - main_left, 34, 6,
                               0x28618C, 0x17466D);
    draw_text(file_manager_status, main_left + 10, toolbar_y + 7, 1,
              0xE3EDF7);
    fill_rounded_rect_gradient(parent_x, toolbar_y, 80, 34, 6,
                               0x315A7D, 0x1B3D5B);
    draw_text("上一级", parent_x + 10, toolbar_y + 7, 1, 0xFFFFFF);
    fill_rounded_rect_gradient(refresh_x, toolbar_y, 74, 34, 6,
                               0x315A7D, 0x1B3D5B);
    draw_text("刷新", refresh_x + 13, toolbar_y + 7, 1, 0xFFFFFF);

    fill_rounded_rect_gradient(main_left, action_toolbar_y,
                               main_right - main_left, 32, 4,
                               0x28618C, 0x17466D);
    const bool copy_available =
        file_manager_volumes[file_manager_volume_index].mounted &&
        file_manager_selected < file_manager_entry_count;
    const int copy_x = main_left + 6;
    const int copy_y = action_toolbar_y + 2;
    const uint32_t copy_button_top = copy_available ? 0x315A7D : 0x35485A;
    const uint32_t copy_button_bottom = copy_available ? 0x1B3D5B : 0x293A4A;
    fill_rounded_rect_gradient(copy_x, copy_y, 34, 28, 4,
                               copy_button_top, copy_button_bottom);
    const uint32_t copy_icon = copy_available ? 0xE3EDF7 : 0x8293A3;
    fill_rect(copy_x + 7, copy_y + 9, 12, 15, 0x16344E);
    fill_rect(copy_x + 8, copy_y + 8, 10, 13, copy_icon);
    fill_rect(copy_x + 13, copy_y + 4, 13, 18, 0x10283D);
    fill_rect(copy_x + 14, copy_y + 5, 11, 16, copy_icon);
    fill_rect(copy_x + 16, copy_y + 8, 7, 1, 0x315A7D);
    fill_rect(copy_x + 16, copy_y + 11, 7, 1, 0x315A7D);
    fill_rect(copy_x + 16, copy_y + 14, 6, 1, 0x315A7D);
    if (file_manager_feedback[0] != '\0') {
        draw_text(file_manager_feedback, copy_x + 44, copy_y + 7, 1,
                  0xD6E4F2);
    }

    if (!file_manager_volumes[file_manager_volume_index].mounted ||
        file_manager_read_error) {
        draw_text(!file_manager_volumes[file_manager_volume_index].mounted
                      ? "卷未挂载或文件系统无效"
                      : "读取目录失败",
                  main_left + 16, action_toolbar_y + 40, 1, 0xA9C3D8);
    } else if (file_manager_entry_count == 0) {
        draw_text("此文件夹为空", main_left + 16, action_toolbar_y + 40, 1,
                  0xA9C3D8);
    } else {
        const int grid_left = main_left + 8;
        const int grid_top = action_toolbar_y + 34;
        uint32_t visible_count = 0;
        while (visible_count < file_manager_visible_entries &&
               file_manager_scroll + visible_count < file_manager_entry_count) {
            const uint32_t index = file_manager_scroll + visible_count;
            const uint32_t row = visible_count / file_manager_columns;
            const uint32_t column = visible_count % file_manager_columns;
            const int tile_x = grid_left + static_cast<int>(column) * 132;
            const int tile_y = grid_top + static_cast<int>(row) * 140;
            if (index == file_manager_selected) {
                fill_rounded_rect_gradient(tile_x, tile_y, 116, 132, 8,
                                           0x24506F, 0x1B3D5B);
            }
            draw_file_manager_item_icon(tile_x + 10, tile_y + 2,
                                        file_manager_entries[index].directory);
            draw_file_manager_item_name(file_manager_entries[index].name,
                                        tile_x + 5, tile_y + 108);
            ++visible_count;
        }
    }

    if (file_manager_entries_truncated) {
        draw_text("列表已达到128项上限", main_left + 12,
                  y + zex_runtime.window_height - 68, 1, 0xFFD479);
    }
    draw_text("单击选择  Enter打开  Backspace返回  F5刷新  Alt+F4关闭",
              x + 24, y + zex_runtime.window_height - 42, 1, 0x9BB1C8);
}

static int context_menu_width() {
    return context_menu_new_open ? 322 : 194;
}

static bool context_menu_create_available() {
    return !context_menu_file_manager ||
           (file_manager_volume_index == 0 &&
            file_manager_volumes[0].mounted);
}

static bool context_menu_paste_available() {
    return file_manager_clipboard_valid &&
        (!context_menu_file_manager || file_manager_volume_index == 0);
}

static void draw_context_menu() {
    if (!context_menu_open) return;
    const uint32_t panel = 0xF0182B40;
    const uint32_t border = 0xFF52718D;
    fill_rounded_rect_gradient(context_menu_x, context_menu_y, 194, 128, 9,
                               border, 0xFF1A2E43);
    fill_rounded_rect_gradient(context_menu_x + 2, context_menu_y + 2,
                               190, 124, 7, panel, 0xE80F1D2B);

    const int first_row = context_menu_y + 7;
    const int second_row = first_row + 36;
    const int third_row = second_row + 36;
    if (context_menu_new_open) {
        fill_rounded_rect_gradient(context_menu_x + 5, second_row, 184, 34, 5,
                                   0x315A7D, 0x1B3D5B);
    }
    draw_text("刷新", context_menu_x + 18, first_row + 6, 1, 0xFFFFFF);
    const uint32_t create_color = context_menu_create_available()
        ? (context_menu_new_open ? 0xFFFFFF : 0xD6E4F2) : 0x71849A;
    draw_text("新建", context_menu_x + 18, second_row + 6, 1, create_color);
    draw_text(">", context_menu_x + 163, second_row + 6, 1, 0xD6E4F2);
    draw_text("粘贴", context_menu_x + 18, third_row + 6, 1,
              context_menu_paste_available() ? 0xD6E4F2 : 0x71849A);
    fill_rect(context_menu_x + 12, second_row - 3, 170, 1, 0x38536F);
    fill_rect(context_menu_x + 12, third_row - 3, 170, 1, 0x38536F);

    if (!context_menu_new_open) return;
    const int submenu_x = context_menu_x + 188;
    const int submenu_y = second_row - 4;
    fill_rounded_rect_gradient(submenu_x, submenu_y, 134, 78, 8,
                               border, 0xFF1A2E43);
    fill_rounded_rect_gradient(submenu_x + 2, submenu_y + 2, 130, 74, 6,
                               panel, 0xE80F1D2B);
    const uint32_t submenu_color = context_menu_create_available()
        ? 0xFFFFFF : 0x71849A;
    draw_text("文件", submenu_x + 16, submenu_y + 12, 1, submenu_color);
    draw_text("文件夹", submenu_x + 16, submenu_y + 46, 1, submenu_color);
}

static void redraw_context_menu_scene() {
    restore_mouse_cursor();
    if (zex_runtime.running) render_open_zex_windows();
    else draw_desktop();
    if (mouse_cursor_drawn) restore_mouse_cursor();

    if (context_menu_open) {
        render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
        draw_context_menu();
        present_rect(context_menu_x, context_menu_y,
                     context_menu_width(), 140);
    }
    if (create_dialog_open) {
        render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
        draw_create_dialog();
        const int dialog_x = (static_cast<int>(screen_width) - 440) / 2;
        const int dialog_y = (static_cast<int>(screen_height) - 220) / 2;
        present_rect(dialog_x, dialog_y, 440, 220);
    }
    draw_mouse_cursor();
}

static void open_context_menu(bool file_manager) {
    if (mouse_y >= static_cast<int>(screen_height) - 78) return;
    context_menu_file_manager = file_manager;
    context_menu_new_open = false;
    context_menu_open = true;
    context_menu_x = mouse_x;
    context_menu_y = mouse_y;
    const int max_x = static_cast<int>(screen_width) - 322;
    const int max_y = static_cast<int>(screen_height) - 195;
    if (context_menu_x > max_x) context_menu_x = max_x;
    if (context_menu_y > max_y) context_menu_y = max_y;
    redraw_context_menu_scene();
}

static void close_context_menu() {
    if (!context_menu_open) return;
    context_menu_open = false;
    context_menu_new_open = false;
    redraw_context_menu_scene();
}

static bool handle_context_menu_click() {
    if (!context_menu_open) return false;
    const int local_x = mouse_x - context_menu_x;
    const int local_y = mouse_y - context_menu_y;
    if (local_x >= 0 && local_x < 194 &&
        local_y >= 7 && local_y < 43) {
        const bool refresh_file_manager = context_menu_file_manager;
        context_menu_open = false;
        context_menu_new_open = false;
        if (refresh_file_manager) refresh_file_manager_volume();
        else redraw_context_menu_scene();
        return true;
    }
    if (local_x >= 0 && local_x < 194 &&
        local_y >= 43 && local_y < 79) {
        if (context_menu_create_available()) {
            context_menu_new_open = true;
            redraw_context_menu_scene();
        }
        return true;
    }
    if (local_x >= 0 && local_x < 194 &&
        local_y >= 79 && local_y < 115) {
        if (context_menu_paste_available()) {
            const bool file_manager = context_menu_file_manager;
            context_menu_open = false;
            context_menu_new_open = false;
            paste_file_manager_clipboard(file_manager);
        }
        return true;
    }
    if (context_menu_new_open && local_x >= 188 && local_x < 322 &&
        local_y >= 39 && local_y < 77 &&
        context_menu_create_available()) {
        context_menu_open = false;
        context_menu_new_open = false;
        begin_create_dialog(false);
        return true;
    }
    if (context_menu_new_open && local_x >= 188 && local_x < 322 &&
        local_y >= 77 && local_y < 117 &&
        context_menu_create_available()) {
        context_menu_open = false;
        context_menu_new_open = false;
        begin_create_dialog(true);
        return true;
    }

    close_context_menu();
    return false;
}

static void draw_desktop() {
    render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
    draw_wallpaper();

    static const uint8_t label_lengths[5] = { 5, 3, 3, 2, 2 };
    for (uint8_t app = 0; app < 5; ++app) {
        const int icon_y = desktop_icon_top(app);
        draw_desktop_app_icon(70, icon_y, app == 0 ? 0 : app + 1);
        draw_desktop_icon_label(
            zex_program_names[app], 102,
            icon_y + static_cast<int>(desktop_icon_size) + 4,
            label_lengths[app]
        );
    }

    draw_taskbar();

    const uint32_t row_stride = screen_pitch / 4;
    const uint32_t* source = render_target;
    volatile uint32_t* destination =
        reinterpret_cast<volatile uint32_t*>(desktop_cache_address);
    for (uint32_t y = 0; y < screen_height; ++y) {
        copy_to_framebuffer(
            destination + y * row_stride,
            source + y * row_stride,
            screen_width
        );
    }
    if (start_menu_open) {
        draw_start_menu();
    }
    if (!start_menu_cache_ready && !start_menu_open) {
        const int menu_x = 24;
        const int menu_y = static_cast<int>(screen_height) - 618;
        draw_start_menu();
        cache_rect(
            start_menu_cache_address,
            start_menu_width,
            menu_x,
            menu_y,
            start_menu_width,
            start_menu_height
        );
        restore_desktop_rect(
            menu_x,
            menu_y,
            start_menu_width,
            start_menu_height
        );
        start_menu_cache_ready = true;
    }
    present_backbuffer();
}

static void draw_zex_window() {
    if (!zex_runtime.window_open) return;

    const int x = zex_runtime.window_x;
    const int y = zex_runtime.window_y;
    fill_rounded_rect_gradient(
        x, y, zex_runtime.window_width, zex_runtime.window_height, 12,
        0x123451, 0x09192A
    );
    fill_rounded_rect_gradient(
        x + 2, y + 2, zex_runtime.window_width - 4, zex_runtime.window_height - 4, 10,
        0x203D5A, 0x10253B
    );
    fill_rounded_rect_gradient(
        x + 4, y + 4, zex_runtime.window_width - 8, 42, 8,
        0x28618C, 0x17466D
    );
    fill_rect(x + 4, y + 34, zex_runtime.window_width - 8, 12, 0x17466D);
    draw_text(zex_runtime.title, x + 22, y + 15, 1, 0xFFFFFF);
    fill_rounded_rect_gradient(
        x + zex_runtime.window_width - 42, y + 10, 26, 24, 6,
        0xA84453, 0x782B3C
    );
    const int close_center_x = x + zex_runtime.window_width - 29;
    const int close_center_y = y + 22;
    for (int offset = 0; offset < 14; ++offset) {
        fill_rect(close_center_x - 7 + offset, close_center_y - 7 + offset,
                  2, 2, 0xFFFFFF);
        fill_rect(close_center_x + 6 - offset, close_center_y - 7 + offset,
                  2, 2, 0xFFFFFF);
    }
    fill_rounded_rect_gradient(
        x + 20, y + 64, zex_runtime.window_width - 40,
        zex_runtime.window_height - 84, 8, 0x152C43, 0x0D1C2C
    );
    if (zex_runtime.file_manager) {
        draw_file_manager();
    } else {
        draw_text(zex_runtime.message, x + 38, y + 90, 1, 0xE3EDF7);
        draw_text("点击右上角按钮或按 Alt+F4 关闭", x + 24,
                  y + zex_runtime.window_height - 42, 1, 0x9BB1C8);
    }
}

static void render_open_zex_windows() {
    if (mouse_cursor_drawn) restore_mouse_cursor();
    render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
    copy_cached_rect(
        desktop_cache_address,
        screen_width,
        0,
        0,
        static_cast<int>(screen_width),
        static_cast<int>(screen_height)
    );

    const ZexRuntime saved_runtime = zex_runtime;
    const uint32_t saved_program = active_zex_program;
    uint32_t order[5];
    uint32_t count = 0;
    for (uint32_t app = 0; app < 5; ++app) {
        if (!zex_window_states[app].window_open) continue;
        uint32_t position = count;
        while (position != 0 &&
               zex_window_states[order[position - 1]].window_order >
                   zex_window_states[app].window_order) {
            order[position] = order[position - 1];
            --position;
        }
        order[position] = app;
        ++count;
    }

    for (uint32_t index = 0; index < count; ++index) {
        active_zex_program = order[index];
        zex_runtime = zex_window_states[active_zex_program];
        draw_zex_window();
    }
    active_zex_program = saved_program;
    zex_runtime = saved_runtime;
    if (start_menu_open) draw_start_menu();
    present_backbuffer();
    draw_mouse_cursor();
}

static void select_zex_window(uint32_t program_index) {
    if (program_index >= 5 ||
        !zex_window_states[program_index].window_open) return;
    focused_zex_program = program_index;
    zex_window_states[program_index].window_order = ++next_window_order;
    if (program_index == active_zex_program) {
        zex_runtime.window_order =
            zex_window_states[program_index].window_order;
        zex_window_states[program_index] = zex_runtime;
    }
    refresh_taskbar();
}

static void close_zex_window(uint32_t program_index) {
    if (program_index >= 5 ||
        !zex_window_states[program_index].window_open) return;

    zex_window_states[program_index].close_requested = true;
    zex_window_states[program_index].window_open = false;
    if (program_index == active_zex_program) {
        zex_runtime.close_requested = true;
        zex_runtime.window_open = false;
    }

    if (focused_zex_program == program_index) {
        focused_zex_program = no_pending_zex_program;
        uint32_t highest_order = 0;
        for (uint32_t app = 0; app < 5; ++app) {
            if (zex_window_states[app].window_open &&
                zex_window_states[app].window_order >= highest_order) {
                focused_zex_program = app;
                highest_order = zex_window_states[app].window_order;
            }
        }
    }
    refresh_taskbar();
}

static void dispatch_focused_file_manager_key(uint8_t scan_code, bool extended) {
    const uint32_t program = focused_zex_program;
    if (program >= 5 || !zex_window_states[program].window_open ||
        !zex_window_states[program].file_manager) return;
    if (program == active_zex_program) {
        handle_file_manager_key(scan_code, extended);
        return;
    }

    const ZexRuntime saved_runtime = zex_runtime;
    const uint32_t saved_program = active_zex_program;
    active_zex_program = program;
    zex_runtime = zex_window_states[program];
    handle_file_manager_key(scan_code, extended);
    zex_window_states[program] = zex_runtime;
    active_zex_program = saved_program;
    zex_runtime = saved_runtime;
}

static void dispatch_focused_file_manager_click() {
    const uint32_t program = focused_zex_program;
    if (program >= 5 || !zex_window_states[program].window_open ||
        !zex_window_states[program].file_manager) return;
    if (program == active_zex_program) {
        file_manager_select_mouse_row();
        return;
    }

    const ZexRuntime saved_runtime = zex_runtime;
    const uint32_t saved_program = active_zex_program;
    active_zex_program = program;
    zex_runtime = zex_window_states[program];
    file_manager_select_mouse_row();
    zex_window_states[program] = zex_runtime;
    active_zex_program = saved_program;
    zex_runtime = saved_runtime;
}

static uint8_t in8(uint16_t port) {
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void out8(uint16_t port, uint8_t value) {
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static void out16(uint16_t port, uint16_t value) {
    __asm__ volatile("outw %0, %1" : : "a"(value), "Nd"(port));
}

static void out32(uint16_t port, uint32_t value) {
    __asm__ volatile("outl %0, %1" : : "a"(value), "Nd"(port));
}

static uint16_t in16(uint16_t port) {
    uint16_t value;
    __asm__ volatile("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static uint16_t read_le16(const uint8_t* bytes, uint32_t offset) {
    return static_cast<uint16_t>(bytes[offset]) |
           (static_cast<uint16_t>(bytes[offset + 1]) << 8);
}

static uint32_t read_le32(const uint8_t* bytes, uint32_t offset) {
    return static_cast<uint32_t>(bytes[offset]) |
           (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<uint32_t>(bytes[offset + 3]) << 24);
}

static bool ata_wait(uint16_t base, bool require_data) {
    for (uint32_t attempt = 0; attempt < 1000000; ++attempt) {
        const uint8_t status = in8(base + 7);
        if (status == 0 || status == 0xFF) return false;
        if ((status & 0x80) != 0) continue;
        if ((status & 0x21) != 0) return false;
        if (!require_data || (status & 0x08) != 0) return true;
    }
    return false;
}

static bool ata_read_sector(uint8_t drive, uint32_t lba, uint8_t* destination) {
    if (lba >= 0x10000000) return false;
    if (drive >= 4) {
        return mpt_read_sector(static_cast<uint32_t>(drive - 4), lba,
                               destination);
    }
    const uint16_t base = drive < 2 ? 0x1F0 : 0x170;
    const uint8_t unit = drive & 1;

    out8(base + 6, static_cast<uint8_t>(
        0xE0 | (unit << 4) | ((lba >> 24) & 0x0F)
    ));
    for (uint32_t delay = 0; delay < 4; ++delay) {
        (void)in8(base + 0x206);
    }
    if (!ata_wait(base, false)) return false;
    out8(base + 2, 1);
    out8(base + 3, static_cast<uint8_t>(lba));
    out8(base + 4, static_cast<uint8_t>(lba >> 8));
    out8(base + 5, static_cast<uint8_t>(lba >> 16));
    out8(base + 7, 0x20);
    if (!ata_wait(base, true)) return false;

    uint16_t* words = reinterpret_cast<uint16_t*>(destination);
    for (uint32_t index = 0; index < 256; ++index) {
        words[index] = in16(base);
    }
    return ata_wait(base, false);
}

static bool ata_write_sector(uint8_t drive, uint32_t lba,
                             const uint8_t* source) {
    if (lba >= 0x10000000) return false;
    if (drive >= 4) {
        return mpt_write_sector(static_cast<uint32_t>(drive - 4), lba,
                                source);
    }
    const uint16_t base = drive < 2 ? 0x1F0 : 0x170;
    const uint8_t unit = drive & 1;

    out8(base + 6, static_cast<uint8_t>(
        0xE0 | (unit << 4) | ((lba >> 24) & 0x0F)
    ));
    for (uint32_t delay = 0; delay < 4; ++delay) {
        (void)in8(base + 0x206);
    }
    if (!ata_wait(base, false)) return false;
    out8(base + 2, 1);
    out8(base + 3, static_cast<uint8_t>(lba));
    out8(base + 4, static_cast<uint8_t>(lba >> 8));
    out8(base + 5, static_cast<uint8_t>(lba >> 16));
    out8(base + 7, 0x30);
    if (!ata_wait(base, true)) return false;

    const uint16_t* words = reinterpret_cast<const uint16_t*>(source);
    for (uint32_t index = 0; index < 256; ++index) {
        out16(base, words[index]);
    }
    if (!ata_wait(base, false)) return false;
    out8(base + 7, 0xE7);
    return ata_wait(base, false);
}

static bool load_desktop_wallpaper_from_drive(uint8_t drive) {
    uint8_t* const destination =
        reinterpret_cast<uint8_t*>(wallpaper_address);
    const uint32_t sector_count =
        wallpaper_width * wallpaper_height * sizeof(uint16_t) / 512;
    for (uint32_t sector = 0; sector < sector_count; ++sector) {
        if (!ata_read_sector(drive, wallpaper_lba + sector,
                             destination + sector * 512)) return false;
    }
    return true;
}

static bool load_desktop_wallpaper() {
    if (load_desktop_wallpaper_from_drive(0)) return true;
    const uint32_t scsi_disk_count = mpt_disk_count();
    for (uint32_t disk = 0; disk < scsi_disk_count; ++disk) {
        if (load_desktop_wallpaper_from_drive(
                static_cast<uint8_t>(4 + disk))) return true;
    }

    uint16_t* const fallback = reinterpret_cast<uint16_t*>(wallpaper_address);
    const uint32_t pixel_count = wallpaper_width * wallpaper_height;
    for (uint32_t pixel_index = 0; pixel_index < pixel_count; ++pixel_index) {
        fallback[pixel_index] = 0x10A5;
    }
    return true;
}

static bool mount_fat_volume(FatVolume& volume) {
    volume.mounted = false;
    volume.partition_start = 0;
    volume.partition_sectors = 0;
    if (!ata_read_sector(volume.ata_drive, 0, ata_sector_buffer) ||
        ata_sector_buffer[510] != 0x55 || ata_sector_buffer[511] != 0xAA) {
        return false;
    }

    if (read_le16(ata_sector_buffer, 11) != 512) {
        bool found_partition = false;
        for (uint32_t index = 0; index < 4; ++index) {
            const uint32_t offset = 446 + index * 16;
            const uint8_t type = ata_sector_buffer[offset + 4];
            const bool fat_partition = type == 0x01 || type == 0x04 ||
                type == 0x06 || type == 0x0B || type == 0x0C ||
                type == 0x0E;
            const uint32_t start = read_le32(ata_sector_buffer, offset + 8);
            const uint32_t sectors = read_le32(ata_sector_buffer, offset + 12);
            if (!fat_partition || start == 0 || sectors == 0) continue;
            if (!ata_read_sector(volume.ata_drive, start, ata_sector_buffer) ||
                read_le16(ata_sector_buffer, 11) != 512 ||
                ata_sector_buffer[510] != 0x55 ||
                ata_sector_buffer[511] != 0xAA) {
                return false;
            }
            volume.partition_start = start;
            volume.partition_sectors = sectors;
            found_partition = true;
            break;
        }
        if (!found_partition) return false;
    }

    volume.sectors_per_cluster = ata_sector_buffer[13];
    volume.reserved_sectors = read_le16(ata_sector_buffer, 14);
    volume.fat_count = ata_sector_buffer[16];
    volume.root_entry_count = read_le16(ata_sector_buffer, 17);
    volume.total_sectors = read_le16(ata_sector_buffer, 19);
    if (volume.total_sectors == 0) {
        volume.total_sectors = read_le32(ata_sector_buffer, 32);
    }
    volume.fat_sectors = read_le16(ata_sector_buffer, 22);
    if (volume.fat_sectors == 0) {
        volume.fat_sectors = read_le32(ata_sector_buffer, 36);
    }
    volume.root_cluster = read_le32(ata_sector_buffer, 44) & 0x0FFFFFFF;

    if (volume.sectors_per_cluster == 0 ||
        volume.sectors_per_cluster > 128 ||
        (volume.sectors_per_cluster & (volume.sectors_per_cluster - 1)) != 0 ||
        volume.reserved_sectors == 0 || volume.fat_count == 0 ||
        volume.fat_sectors == 0 || volume.total_sectors == 0 ||
        volume.partition_start >= 0x10000000U ||
        volume.total_sectors > 0x10000000U - volume.partition_start) {
        return false;
    }

    volume.root_sectors =
        (static_cast<uint32_t>(volume.root_entry_count) * 32 + 511) / 512;
    const uint64_t root_sector =
        static_cast<uint64_t>(volume.reserved_sectors) +
        static_cast<uint64_t>(volume.fat_count) * volume.fat_sectors;
    const uint64_t data_sector = root_sector + volume.root_sectors;
    if (root_sector > volume.total_sectors ||
        data_sector > volume.total_sectors) return false;
    volume.root_sector = static_cast<uint32_t>(root_sector);
    volume.data_sector = static_cast<uint32_t>(data_sector);
    if (volume.data_sector >= volume.total_sectors ||
        (volume.partition_sectors != 0 &&
         volume.total_sectors > volume.partition_sectors)) return false;

    const uint32_t cluster_count =
        (volume.total_sectors - volume.data_sector) /
        volume.sectors_per_cluster;
    if (cluster_count == 0) return false;
    volume.fat_type = cluster_count < 4085 ? 12 :
                      (cluster_count < 65525 ? 16 : 32);
    if (volume.fat_type == 32 &&
        (volume.root_entry_count != 0 || volume.root_cluster < 2 ||
         volume.root_cluster - 2 >= cluster_count)) return false;
    volume.mounted = true;
    return true;
}

static bool mount_nova_data_volume(FatVolume& volume) {
    static const uint8_t drive_order[4] = {2, 0, 1, 3};
    static const char volume_label[] = "NOVA DATA  ";
    const uint32_t candidate_count = 4 + mpt_disk_count();
    for (uint32_t index = 0; index < candidate_count; ++index) {
        volume.ata_drive = index < 4
            ? drive_order[index]
            : static_cast<uint8_t>(4 + index - 4);
        if (!mount_fat_volume(volume) || volume.fat_type != 16 ||
            !ata_read_sector(volume.ata_drive, volume.partition_start,
                             ata_sector_buffer)) {
            volume.mounted = false;
            continue;
        }

        bool matches_label = true;
        for (uint32_t byte = 0; byte < sizeof(volume_label) - 1; ++byte) {
            if (ata_sector_buffer[43 + byte] !=
                static_cast<uint8_t>(volume_label[byte])) {
                matches_label = false;
                break;
            }
        }
        if (matches_label) return true;
        volume.mounted = false;
    }
    return false;
}

static bool read_fat_byte(const FatVolume& volume, uint32_t offset, uint8_t& value) {
    const uint32_t sector = offset / 512;
    if (sector >= volume.fat_sectors ||
        !ata_read_sector(volume.ata_drive,
                         volume.partition_start + volume.reserved_sectors + sector,
                         fat_sector_buffer)) {
        return false;
    }
    value = fat_sector_buffer[offset & 511];
    return true;
}

static bool read_fat_entry(
    const FatVolume& volume,
    uint32_t cluster,
    uint32_t& next_cluster
) {
    uint32_t offset;
    if (volume.fat_type == 12) {
        offset = cluster + cluster / 2;
        uint8_t low;
        uint8_t high;
        if (!read_fat_byte(volume, offset, low) ||
            !read_fat_byte(volume, offset + 1, high)) return false;
        next_cluster = static_cast<uint32_t>(low) |
                       (static_cast<uint32_t>(high) << 8);
        next_cluster = (cluster & 1) != 0
            ? next_cluster >> 4 : next_cluster & 0x0FFF;
    } else if (volume.fat_type == 16) {
        offset = cluster * 2;
        uint8_t low;
        uint8_t high;
        if (!read_fat_byte(volume, offset, low) ||
            !read_fat_byte(volume, offset + 1, high)) return false;
        next_cluster = static_cast<uint32_t>(low) |
                       (static_cast<uint32_t>(high) << 8);
    } else {
        offset = cluster * 4;
        uint8_t bytes[4];
        for (uint32_t index = 0; index < 4; ++index) {
            if (!read_fat_byte(volume, offset + index, bytes[index])) return false;
        }
        next_cluster = read_le32(bytes, 0) & 0x0FFFFFFF;
    }
    return true;
}

static void append_utf8(char* destination, uint32_t capacity, uint32_t& length,
                        uint32_t codepoint) {
    if (codepoint < 0x80) {
        if (length + 1 < capacity) destination[length++] = static_cast<char>(codepoint);
    } else if (codepoint < 0x800) {
        if (length + 2 < capacity) {
            destination[length++] = static_cast<char>(0xC0 | (codepoint >> 6));
            destination[length++] = static_cast<char>(0x80 | (codepoint & 0x3F));
        }
    } else {
        if (length + 3 < capacity) {
            destination[length++] = static_cast<char>(0xE0 | (codepoint >> 12));
            destination[length++] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
            destination[length++] = static_cast<char>(0x80 | (codepoint & 0x3F));
        }
    }
}

static void copy_fat_name(
    const uint8_t* entry,
    const uint16_t* long_name,
    char* destination,
    uint32_t capacity
) {
    uint32_t output = 0;
    if (long_name[0] != 0xFFFF && long_name[0] != 0) {
        for (uint32_t index = 0; index < 260; ++index) {
            uint32_t codepoint = long_name[index];
            if (codepoint == 0 || codepoint == 0xFFFF) break;
            if (codepoint >= 0xD800 && codepoint <= 0xDBFF &&
                index + 1 < 260 && long_name[index + 1] >= 0xDC00 &&
                long_name[index + 1] <= 0xDFFF) {
                codepoint = 0x10000 + ((codepoint - 0xD800) << 10) +
                            (long_name[++index] - 0xDC00);
            }
            append_utf8(destination, capacity, output, codepoint);
        }
    } else {
        for (uint32_t index = 0; index < 8 && entry[index] != ' '; ++index) {
            if (entry[index] == 0x05) destination[output++] = static_cast<char>(0xE5);
            else if (output + 1 < capacity) destination[output++] = entry[index];
        }
        uint32_t extension_end = 11;
        while (extension_end > 8 && entry[extension_end - 1] == ' ') --extension_end;
        if (extension_end > 8 && output + 1 < capacity) {
            destination[output++] = '.';
            for (uint32_t index = 8; index < extension_end && output + 1 < capacity; ++index) {
                destination[output++] = entry[index];
            }
        }
    }
    destination[output < capacity ? output : capacity - 1] = '\0';
}

static void store_long_name_part(
    const uint8_t* entry,
    uint16_t* long_name
) {
    static const uint8_t offsets[13] = {
        1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30
    };
    const uint32_t ordinal = entry[0] & 0x1F;
    if (ordinal == 0 || ordinal > 20) return;
    const uint32_t start = (ordinal - 1) * 13;
    for (uint32_t index = 0; index < 13; ++index) {
        long_name[start + index] = read_le16(entry, offsets[index]);
    }
}

static bool add_file_manager_entry(
    const uint8_t* raw,
    const uint16_t* long_name
) {
    if (raw[0] == 0) return false;
    if (raw[0] == 0xE5 || raw[11] == 0x0F ||
        (raw[11] & 0x08) != 0 || raw[0] == '.') return true;
    if (file_manager_entry_count >= file_manager_entry_limit) {
        file_manager_entries_truncated = true;
        return false;
    }

    FileManagerEntry& entry = file_manager_entries[file_manager_entry_count++];
    copy_fat_name(raw, long_name, entry.name, sizeof(entry.name));
    for (uint32_t byte = 0; byte < sizeof(entry.short_name); ++byte) {
        entry.short_name[byte] = raw[byte];
    }
    entry.attributes = raw[11];
    entry.directory = (raw[11] & 0x10) != 0;
    entry.cluster = (static_cast<uint32_t>(read_le16(raw, 20)) << 16) |
                    read_le16(raw, 26);
    if (file_manager_volumes[file_manager_volume_index].fat_type != 32) {
        entry.cluster &= 0xFFFF;
    }
    entry.size = read_le32(raw, 28);
    return true;
}

static bool scan_directory_sector(
    const uint8_t* sector,
    uint16_t* long_name
) {
    for (uint32_t offset = 0; offset < 512; offset += 32) {
        const uint8_t* raw = sector + offset;
        if (raw[0] == 0) return false;
        if (raw[11] == 0x0F) {
            if ((raw[0] & 0x40) != 0) {
                for (uint32_t index = 0; index < 260; ++index) {
                    long_name[index] = 0xFFFF;
                }
            }
            store_long_name_part(raw, long_name);
        } else {
            if (!add_file_manager_entry(raw, long_name)) return false;
            for (uint32_t index = 0; index < 260; ++index) {
                long_name[index] = 0xFFFF;
            }
        }
    }
    return true;
}

static bool load_file_manager_directory() {
    const FatVolume& volume = file_manager_volumes[file_manager_volume_index];
    file_manager_entry_count = 0;
    file_manager_selected = 0;
    file_manager_scroll = 0;
    file_manager_entries_truncated = false;
    for (uint32_t index = 0; index < 260; ++index) {
        file_manager_long_name[index] = 0xFFFF;
    }
    if (!volume.mounted) return false;

    if (file_manager_directory_cluster == 0 && volume.fat_type != 32) {
        for (uint32_t sector = 0; sector < volume.root_sectors; ++sector) {
            if (!ata_read_sector(volume.ata_drive,
                                 volume.partition_start + volume.root_sector + sector,
                                 directory_sector_buffer)) return false;
            if (!scan_directory_sector(directory_sector_buffer,
                                       file_manager_long_name)) break;
        }
        return true;
    }

    uint32_t cluster = file_manager_directory_cluster == 0
        ? volume.root_cluster : file_manager_directory_cluster;
    const uint32_t cluster_count =
        (volume.total_sectors - volume.data_sector) /
        volume.sectors_per_cluster;
    for (uint32_t chain = 0; chain < cluster_count; ++chain) {
        if (cluster < 2) return false;
        if (cluster - 2 >= cluster_count) return false;
        const uint32_t relative_sector = volume.data_sector +
            (cluster - 2) * volume.sectors_per_cluster;
        if (relative_sector >= volume.total_sectors ||
            volume.sectors_per_cluster >
                volume.total_sectors - relative_sector) return false;
        const uint32_t first_sector = volume.partition_start + relative_sector;
        for (uint32_t sector = 0; sector < volume.sectors_per_cluster; ++sector) {
            if (!ata_read_sector(volume.ata_drive, first_sector + sector,
                                 directory_sector_buffer)) return false;
            if (!scan_directory_sector(directory_sector_buffer,
                                       file_manager_long_name)) return true;
        }
        uint32_t next;
        if (!read_fat_entry(volume, cluster, next)) return false;
        const uint32_t end_marker = volume.fat_type == 12 ? 0xFF8 :
                                    (volume.fat_type == 16 ? 0xFFF8 : 0x0FFFFFF8);
        if (next >= end_marker) return true;
        cluster = next;
    }
    return false;
}

static uint32_t fat16_cluster_count(const FatVolume& volume) {
    return (volume.total_sectors - volume.data_sector) /
           volume.sectors_per_cluster;
}

static bool fat16_cluster_sector(const FatVolume& volume, uint32_t cluster,
                                 uint32_t sector, uint32_t& lba) {
    const uint32_t cluster_count = fat16_cluster_count(volume);
    if (cluster < 2 || cluster - 2 >= cluster_count ||
        sector >= volume.sectors_per_cluster) return false;
    lba = volume.partition_start + volume.data_sector +
          (cluster - 2) * volume.sectors_per_cluster + sector;
    return true;
}

static bool write_fat16_entry(const FatVolume& volume, uint32_t cluster,
                              uint16_t value) {
    if (!volume.mounted || volume.fat_type != 16) return false;
    const uint32_t offset = cluster * 2;
    const uint32_t sector = offset / 512;
    if (sector >= volume.fat_sectors) return false;
    for (uint32_t copy = 0; copy < volume.fat_count; ++copy) {
        const uint32_t lba = volume.partition_start + volume.reserved_sectors +
            copy * volume.fat_sectors + sector;
        if (!ata_read_sector(volume.ata_drive, lba, ata_sector_buffer)) {
            return false;
        }
        ata_sector_buffer[offset & 511] = static_cast<uint8_t>(value);
        ata_sector_buffer[(offset & 511) + 1] =
            static_cast<uint8_t>(value >> 8);
        if (!ata_write_sector(volume.ata_drive, lba, ata_sector_buffer)) {
            return false;
        }
    }
    return true;
}

static bool clear_fat16_cluster(const FatVolume& volume, uint32_t cluster) {
    for (uint32_t sector = 0; sector < volume.sectors_per_cluster; ++sector) {
        uint32_t lba;
        if (!fat16_cluster_sector(volume, cluster, sector, lba)) return false;
        for (uint32_t byte = 0; byte < sizeof(directory_sector_buffer); ++byte) {
            directory_sector_buffer[byte] = 0;
        }
        if (!ata_write_sector(volume.ata_drive, lba,
                              directory_sector_buffer)) return false;
    }
    return true;
}

static bool allocate_fat16_cluster(const FatVolume& volume,
                                   uint32_t& allocated_cluster) {
    if (!volume.mounted || volume.fat_type != 16) return false;
    const uint32_t cluster_count = fat16_cluster_count(volume);
    for (uint32_t cluster = 2; cluster < cluster_count + 2; ++cluster) {
        uint32_t next;
        if (!read_fat_entry(volume, cluster, next)) return false;
        if (next != 0) continue;
        if (!write_fat16_entry(volume, cluster, 0xFFFF)) return false;
        if (!clear_fat16_cluster(volume, cluster)) {
            (void)write_fat16_entry(volume, cluster, 0);
            return false;
        }
        allocated_cluster = cluster;
        return true;
    }
    return false;
}

static bool find_fat16_directory_slot(const FatVolume& volume,
                                     uint32_t directory_cluster,
                                     uint32_t& slot_lba,
                                     uint32_t& slot_offset) {
    if (directory_cluster == 0) {
        for (uint32_t sector = 0; sector < volume.root_sectors; ++sector) {
            const uint32_t lba = volume.partition_start +
                                 volume.root_sector + sector;
            if (!ata_read_sector(volume.ata_drive, lba,
                                 directory_sector_buffer)) return false;
            for (uint32_t offset = 0; offset < 512; offset += 32) {
                if (directory_sector_buffer[offset] == 0 ||
                    directory_sector_buffer[offset] == 0xE5) {
                    slot_lba = lba;
                    slot_offset = offset;
                    return true;
                }
            }
        }
        return false;
    }

    uint32_t cluster = directory_cluster;
    const uint32_t cluster_count = fat16_cluster_count(volume);
    for (uint32_t chain = 0; chain < cluster_count; ++chain) {
        for (uint32_t sector = 0; sector < volume.sectors_per_cluster;
             ++sector) {
            uint32_t lba;
            if (!fat16_cluster_sector(volume, cluster, sector, lba) ||
                !ata_read_sector(volume.ata_drive, lba,
                                 directory_sector_buffer)) return false;
            for (uint32_t offset = 0; offset < 512; offset += 32) {
                if (directory_sector_buffer[offset] == 0 ||
                    directory_sector_buffer[offset] == 0xE5) {
                    slot_lba = lba;
                    slot_offset = offset;
                    return true;
                }
            }
        }
        uint32_t next;
        if (!read_fat_entry(volume, cluster, next)) return false;
        if (next >= 0xFFF8) return false;
        cluster = next;
    }
    return false;
}

static int fat16_name_exists(const FatVolume& volume,
                             uint32_t directory_cluster,
                             const uint8_t name[11]) {
    uint32_t cluster = directory_cluster;
    const uint32_t cluster_count = fat16_cluster_count(volume);
    const uint32_t sector_count = directory_cluster == 0
        ? volume.root_sectors : volume.sectors_per_cluster;
    for (uint32_t chain = 0; chain < (directory_cluster == 0 ? 1 : cluster_count);
         ++chain) {
        for (uint32_t sector = 0; sector < sector_count; ++sector) {
            uint32_t lba;
            if (directory_cluster == 0) {
                lba = volume.partition_start + volume.root_sector + sector;
            } else if (!fat16_cluster_sector(volume, cluster, sector, lba)) {
                return -1;
            }
            if (!ata_read_sector(volume.ata_drive, lba,
                                 directory_sector_buffer)) return -1;
            for (uint32_t offset = 0; offset < 512; offset += 32) {
                const uint8_t* entry = directory_sector_buffer + offset;
                if (entry[0] == 0) return 0;
                if (entry[0] == 0xE5 || entry[11] == 0x0F ||
                    (entry[11] & 0x08) != 0) continue;
                bool equal = true;
                for (uint32_t byte = 0; byte < 11; ++byte) {
                    if (entry[byte] != name[byte]) {
                        equal = false;
                        break;
                    }
                }
                if (equal) return 1;
            }
        }
        if (directory_cluster == 0) return 0;
        uint32_t next;
        if (!read_fat_entry(volume, cluster, next)) return -1;
        if (next >= 0xFFF8) return 0;
        if (next < 2 || next - 2 >= cluster_count) return -1;
        cluster = next;
    }
    return -1;
}

static bool parse_fat16_short_name(const char* name, uint8_t output[11]) {
    for (uint32_t byte = 0; byte < 11; ++byte) output[byte] = ' ';
    uint32_t base_length = 0;
    uint32_t extension_length = 0;
    bool in_extension = false;
    if (name[0] == '\0') return false;
    for (uint32_t index = 0; name[index] != '\0'; ++index) {
        char character = name[index];
        if (character == '.') {
            if (in_extension || base_length == 0) return false;
            in_extension = true;
            continue;
        }
        if (character >= 'a' && character <= 'z') {
            character = static_cast<char>(character - 'a' + 'A');
        }
        const bool valid = (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9') ||
            character == '-' || character == '_';
        if (!valid) return false;
        if (in_extension) {
            if (++extension_length > 3) return false;
            output[8 + extension_length - 1] =
                static_cast<uint8_t>(character);
        } else {
            if (++base_length > 8) return false;
            output[base_length - 1] = static_cast<uint8_t>(character);
        }
    }
    return base_length != 0 && (!in_extension || extension_length != 0);
}

static bool initialize_fat16_directory(const FatVolume& volume,
                                       uint32_t cluster,
                                       uint32_t parent_cluster) {
    uint32_t lba;
    if (!fat16_cluster_sector(volume, cluster, 0, lba) ||
        !ata_read_sector(volume.ata_drive, lba, directory_sector_buffer)) {
        return false;
    }
    directory_sector_buffer[0] = '.';
    for (uint32_t index = 1; index < 11; ++index) {
        directory_sector_buffer[index] = ' ';
    }
    directory_sector_buffer[11] = 0x10;
    directory_sector_buffer[26] = static_cast<uint8_t>(cluster);
    directory_sector_buffer[27] = static_cast<uint8_t>(cluster >> 8);
    directory_sector_buffer[32] = '.';
    directory_sector_buffer[33] = '.';
    for (uint32_t index = 34; index < 43; ++index) {
        directory_sector_buffer[index] = ' ';
    }
    directory_sector_buffer[43] = 0x10;
    directory_sector_buffer[58] = static_cast<uint8_t>(parent_cluster);
    directory_sector_buffer[59] = static_cast<uint8_t>(parent_cluster >> 8);
    return ata_write_sector(volume.ata_drive, lba, directory_sector_buffer);
}

enum Fat16CreateResult {
    fat16_create_success,
    fat16_create_unsupported_volume,
    fat16_create_invalid_name,
    fat16_create_directory_read_failed,
    fat16_create_duplicate_name,
    fat16_create_directory_full,
    fat16_create_no_space,
    fat16_create_directory_init_failed,
    fat16_create_entry_read_failed,
    fat16_create_entry_write_failed
};

static Fat16CreateResult create_fat16_entry(
    const FatVolume& volume,
    uint32_t parent_cluster,
    const char* name,
    bool directory
) {
    if (!volume.mounted || volume.fat_type != 16) {
        return fat16_create_unsupported_volume;
    }
    uint8_t short_name[11];
    if (!parse_fat16_short_name(name, short_name)) {
        return fat16_create_invalid_name;
    }
    const int exists = fat16_name_exists(volume, parent_cluster, short_name);
    if (exists < 0) return fat16_create_directory_read_failed;
    if (exists != 0) return fat16_create_duplicate_name;

    uint32_t slot_lba;
    uint32_t slot_offset;
    if (!find_fat16_directory_slot(volume, parent_cluster,
                                   slot_lba, slot_offset)) {
        return fat16_create_directory_full;
    }

    uint32_t child_cluster = 0;
    if (directory &&
        !allocate_fat16_cluster(volume, child_cluster)) {
        return fat16_create_no_space;
    }
    if (directory &&
        !initialize_fat16_directory(volume, child_cluster, parent_cluster)) {
        (void)write_fat16_entry(volume, child_cluster, 0);
        return fat16_create_directory_init_failed;
    }

    if (!ata_read_sector(volume.ata_drive, slot_lba, directory_sector_buffer)) {
        if (directory) (void)write_fat16_entry(volume, child_cluster, 0);
        return fat16_create_entry_read_failed;
    }
    uint8_t* entry = directory_sector_buffer + slot_offset;
    for (uint32_t byte = 0; byte < 11; ++byte) {
        entry[byte] = short_name[byte];
    }
    entry[11] = directory ? 0x10 : 0x20;
    entry[12] = 0;
    entry[13] = 0;
    entry[14] = 0;
    entry[15] = 0;
    entry[16] = 0;
    entry[17] = 0;
    entry[18] = 0;
    entry[19] = 0;
    entry[20] = 0;
    entry[21] = 0;
    entry[22] = 0;
    entry[23] = 0;
    entry[24] = 0;
    entry[25] = 0;
    entry[26] = static_cast<uint8_t>(child_cluster);
    entry[27] = static_cast<uint8_t>(child_cluster >> 8);
    entry[28] = 0;
    entry[29] = 0;
    entry[30] = 0;
    entry[31] = 0;
    if (!ata_write_sector(volume.ata_drive, slot_lba,
                          directory_sector_buffer)) {
        if (directory) (void)write_fat16_entry(volume, child_cluster, 0);
        return fat16_create_entry_write_failed;
    }
    return fat16_create_success;
}

enum Fat16CopyResult {
    fat16_copy_success,
    fat16_copy_unsupported_destination,
    fat16_copy_source_read_failed,
    fat16_copy_destination_read_failed,
    fat16_copy_destination_write_failed,
    fat16_copy_no_space,
    fat16_copy_duplicate_name,
    fat16_copy_entry_limit,
    fat16_copy_depth_limit,
    fat16_copy_invalid_source_chain,
    fat16_copy_into_self
};

static bool fat_volume_cluster_sector(const FatVolume& volume,
                                     uint32_t cluster,
                                     uint32_t sector,
                                     uint32_t& lba) {
    const uint32_t cluster_count =
        (volume.total_sectors - volume.data_sector) /
        volume.sectors_per_cluster;
    if (cluster < 2 || cluster - 2 >= cluster_count ||
        sector >= volume.sectors_per_cluster) return false;
    lba = volume.partition_start + volume.data_sector +
          (cluster - 2) * volume.sectors_per_cluster + sector;
    return true;
}

static Fat16CopyResult insert_fat16_copy_entry(
    const FatVolume& destination,
    uint32_t parent_cluster,
    const uint8_t record[32]
) {
    const int exists = fat16_name_exists(destination, parent_cluster, record);
    if (exists < 0) return fat16_copy_destination_read_failed;
    if (exists != 0) return fat16_copy_duplicate_name;

    uint32_t slot_lba;
    uint32_t slot_offset;
    if (!find_fat16_directory_slot(destination, parent_cluster,
                                   slot_lba, slot_offset)) {
        return fat16_copy_entry_limit;
    }
    if (!ata_read_sector(destination.ata_drive, slot_lba,
                         directory_sector_buffer)) {
        return fat16_copy_destination_read_failed;
    }
    for (uint32_t byte = 0; byte < 32; ++byte) {
        directory_sector_buffer[slot_offset + byte] = record[byte];
    }
    if (!ata_write_sector(destination.ata_drive, slot_lba,
                          directory_sector_buffer)) {
        return fat16_copy_destination_write_failed;
    }
    return fat16_copy_success;
}

static bool release_fat16_chain(const FatVolume& volume, uint32_t cluster) {
    const uint32_t cluster_count = fat16_cluster_count(volume);
    for (uint32_t count = 0; cluster >= 2 && count < cluster_count; ++count) {
        uint32_t next;
        if (!read_fat_entry(volume, cluster, next) ||
            !write_fat16_entry(volume, cluster, 0)) return false;
        if (next >= 0xFFF8) return true;
        if (next < 2 || next - 2 >= cluster_count) return false;
        cluster = next;
    }
    return cluster == 0;
}

static Fat16CopyResult copy_fat16_file_data(
    const FatVolume& source,
    const FatVolume& destination,
    uint32_t source_cluster,
    uint32_t file_size,
    uint32_t& destination_cluster
) {
    destination_cluster = 0;
    if (file_size == 0) return fat16_copy_success;
    if (source_cluster < 2) return fat16_copy_invalid_source_chain;

    const uint32_t source_cluster_count =
        (source.total_sectors - source.data_sector) /
        source.sectors_per_cluster;
    uint32_t current_source_cluster = source_cluster;
    uint32_t source_sector_in_cluster = 0;
    uint32_t destination_cluster_current = 0;
    uint32_t destination_cluster_previous = 0;
    uint32_t destination_sector_in_cluster = 0;
    uint32_t remaining = file_size;

    while (remaining != 0) {
        if (current_source_cluster < 2 ||
            current_source_cluster - 2 >= source_cluster_count) {
            if (destination_cluster != 0) {
                (void)release_fat16_chain(destination, destination_cluster);
            }
            return fat16_copy_invalid_source_chain;
        }

        uint32_t source_lba;
        if (!fat_volume_cluster_sector(source, current_source_cluster,
                                       source_sector_in_cluster,
                                       source_lba) ||
            !ata_read_sector(source.ata_drive, source_lba,
                             copy_sector_buffer)) {
            if (destination_cluster != 0) {
                (void)release_fat16_chain(destination, destination_cluster);
            }
            return fat16_copy_source_read_failed;
        }

        if (destination_cluster_current == 0 ||
            destination_sector_in_cluster ==
                destination.sectors_per_cluster) {
            uint32_t allocated_cluster;
            if (!allocate_fat16_cluster(destination, allocated_cluster)) {
                if (destination_cluster != 0) {
                    (void)release_fat16_chain(destination,
                                               destination_cluster);
                }
                return fat16_copy_no_space;
            }
            if (destination_cluster == 0) {
                destination_cluster = allocated_cluster;
            } else if (!write_fat16_entry(
                           destination, destination_cluster_previous,
                           static_cast<uint16_t>(allocated_cluster))) {
                (void)write_fat16_entry(destination, allocated_cluster, 0);
                (void)release_fat16_chain(destination, destination_cluster);
                return fat16_copy_destination_write_failed;
            }
            destination_cluster_previous = allocated_cluster;
            destination_cluster_current = allocated_cluster;
            destination_sector_in_cluster = 0;
        }

        const uint32_t bytes_to_copy = remaining < 512 ? remaining : 512;
        for (uint32_t byte = bytes_to_copy; byte < 512; ++byte) {
            copy_sector_buffer[byte] = 0;
        }
        uint32_t destination_lba;
        if (!fat16_cluster_sector(destination, destination_cluster_current,
                                  destination_sector_in_cluster,
                                  destination_lba) ||
            !ata_write_sector(destination.ata_drive, destination_lba,
                              copy_sector_buffer)) {
            (void)release_fat16_chain(destination, destination_cluster);
            destination_cluster = 0;
            return fat16_copy_destination_write_failed;
        }

        remaining -= bytes_to_copy;
        ++destination_sector_in_cluster;
        ++source_sector_in_cluster;
        if (remaining != 0 &&
            source_sector_in_cluster == source.sectors_per_cluster) {
            uint32_t next_cluster;
            if (!read_fat_entry(source, current_source_cluster, next_cluster)) {
                (void)release_fat16_chain(destination, destination_cluster);
                destination_cluster = 0;
                return fat16_copy_source_read_failed;
            }
            if (next_cluster >= (source.fat_type == 12 ? 0xFF8 :
                                 source.fat_type == 16 ? 0xFFF8 :
                                                        0x0FFFFFF8)) {
                (void)release_fat16_chain(destination, destination_cluster);
                destination_cluster = 0;
                return fat16_copy_invalid_source_chain;
            }
            current_source_cluster = next_cluster;
            source_sector_in_cluster = 0;
        }
    }
    return fat16_copy_success;
}

static bool is_copy_directory_entry(const uint8_t raw[32]) {
    if (raw[0] == 0 || raw[0] == 0xE5 || raw[11] == 0x0F ||
        (raw[11] & 0x08) != 0 || raw[0] == '.') return false;
    return true;
}

static Fat16CopyResult collect_copy_directory_entries(
    const FatVolume& source,
    uint32_t directory_cluster,
    uint32_t depth,
    uint32_t& entry_count
) {
    entry_count = 0;
    if (depth >= 16) return fat16_copy_depth_limit;
    const uint32_t cluster_count =
        (source.total_sectors - source.data_sector) /
        source.sectors_per_cluster;
    const bool fixed_root = directory_cluster == 0 &&
                            source.fat_type != 32;

    if (fixed_root) {
        for (uint32_t sector = 0; sector < source.root_sectors; ++sector) {
            const uint32_t lba =
                source.partition_start + source.root_sector + sector;
            if (!ata_read_sector(source.ata_drive, lba, copy_sector_buffer)) {
                return fat16_copy_source_read_failed;
            }
            for (uint32_t offset = 0; offset < 512; offset += 32) {
                const uint8_t* raw = copy_sector_buffer + offset;
                if (raw[0] == 0) return fat16_copy_success;
                if (!is_copy_directory_entry(raw)) continue;
                if (entry_count >= 128) return fat16_copy_entry_limit;
                for (uint32_t byte = 0; byte < 32; ++byte) {
                    copy_directory_entries[depth][entry_count][byte] = raw[byte];
                }
                ++entry_count;
            }
        }
        return fat16_copy_success;
    }

    uint32_t cluster = directory_cluster == 0
        ? source.root_cluster : directory_cluster;
    for (uint32_t chain = 0; chain < cluster_count; ++chain) {
        if (cluster < 2 || cluster - 2 >= cluster_count) {
            return fat16_copy_invalid_source_chain;
        }
        for (uint32_t sector = 0; sector < source.sectors_per_cluster;
             ++sector) {
            uint32_t lba;
            if (!fat_volume_cluster_sector(source, cluster, sector, lba) ||
                !ata_read_sector(source.ata_drive, lba, copy_sector_buffer)) {
                return fat16_copy_source_read_failed;
            }
            for (uint32_t offset = 0; offset < 512; offset += 32) {
                const uint8_t* raw = copy_sector_buffer + offset;
                if (raw[0] == 0) return fat16_copy_success;
                if (!is_copy_directory_entry(raw)) continue;
                if (entry_count >= 128) return fat16_copy_entry_limit;
                for (uint32_t byte = 0; byte < 32; ++byte) {
                    copy_directory_entries[depth][entry_count][byte] = raw[byte];
                }
                ++entry_count;
            }
        }
        uint32_t next_cluster;
        if (!read_fat_entry(source, cluster, next_cluster)) {
            return fat16_copy_source_read_failed;
        }
        const uint32_t end_marker = source.fat_type == 12 ? 0xFF8 :
                                    source.fat_type == 16 ? 0xFFF8 :
                                                           0x0FFFFFF8;
        if (next_cluster >= end_marker) return fat16_copy_success;
        cluster = next_cluster;
    }
    return fat16_copy_invalid_source_chain;
}

static Fat16CopyResult copy_fat16_item(
    const FatVolume& source,
    const FatVolume& destination,
    const uint8_t source_record[32],
    uint32_t destination_parent,
    uint32_t depth
);

static Fat16CopyResult copy_fat16_directory(
    const FatVolume& source,
    const FatVolume& destination,
    uint32_t source_directory,
    uint32_t destination_directory,
    uint32_t depth
) {
    uint32_t entry_count;
    Fat16CopyResult result = collect_copy_directory_entries(
        source, source_directory, depth, entry_count);
    if (result != fat16_copy_success) return result;

    for (uint32_t index = 0; index < entry_count; ++index) {
        result = copy_fat16_item(
            source, destination, copy_directory_entries[depth][index],
            destination_directory, depth + 1);
        if (result != fat16_copy_success) return result;
    }
    return fat16_copy_success;
}

static Fat16CopyResult copy_fat16_item(
    const FatVolume& source,
    const FatVolume& destination,
    const uint8_t source_record[32],
    uint32_t destination_parent,
    uint32_t depth
) {
    if (!source.mounted || !destination.mounted ||
        destination.fat_type != 16) {
        return fat16_copy_unsupported_destination;
    }
    if (depth >= 16) return fat16_copy_depth_limit;

    uint8_t record[32];
    for (uint32_t byte = 0; byte < sizeof(record); ++byte) {
        record[byte] = source_record[byte];
    }
    const bool directory = (record[11] & 0x10) != 0;
    uint32_t destination_cluster = 0;
    if (directory) {
        const uint32_t source_cluster =
            (static_cast<uint32_t>(read_le16(record, 20)) << 16) |
            read_le16(record, 26);
        if (source_cluster < 2) return fat16_copy_invalid_source_chain;
        if (!allocate_fat16_cluster(destination, destination_cluster)) {
            return fat16_copy_no_space;
        }
        if (!initialize_fat16_directory(destination, destination_cluster,
                                        destination_parent)) {
            (void)write_fat16_entry(destination, destination_cluster, 0);
            return fat16_copy_destination_write_failed;
        }
        record[20] = 0;
        record[21] = 0;
        record[26] = static_cast<uint8_t>(destination_cluster);
        record[27] = static_cast<uint8_t>(destination_cluster >> 8);
        record[28] = 0;
        record[29] = 0;
        record[30] = 0;
        record[31] = 0;
        Fat16CopyResult result = insert_fat16_copy_entry(
            destination, destination_parent, record);
        if (result != fat16_copy_success) {
            (void)write_fat16_entry(destination, destination_cluster, 0);
            return result;
        }
        return copy_fat16_directory(source, destination, source_cluster,
                                    destination_cluster, depth);
    }

    const uint32_t source_cluster =
        (static_cast<uint32_t>(read_le16(record, 20)) << 16) |
        read_le16(record, 26);
    const uint32_t file_size = read_le32(record, 28);
    Fat16CopyResult result = copy_fat16_file_data(
        source, destination, source_cluster, file_size, destination_cluster);
    if (result != fat16_copy_success) return result;
    record[20] = 0;
    record[21] = 0;
    record[26] = static_cast<uint8_t>(destination_cluster);
    record[27] = static_cast<uint8_t>(destination_cluster >> 8);
    result = insert_fat16_copy_entry(destination, destination_parent, record);
    if (result != fat16_copy_success && destination_cluster != 0) {
        (void)release_fat16_chain(destination, destination_cluster);
    }
    return result;
}

static bool copy_target_is_inside_source(bool file_manager,
                                         uint32_t destination_parent) {
    if (!file_manager_clipboard_entry.directory ||
        file_manager_clipboard_volume != 0 || !file_manager) return false;
    const uint32_t source_cluster = file_manager_clipboard_entry.cluster;
    if (destination_parent == source_cluster) return true;
    if (file_manager_volume_index == 0) {
        if (file_manager_directory_cluster == source_cluster) return true;
        for (uint32_t index = 0; index < file_manager_parent_depth; ++index) {
            if (file_manager_parent_clusters[index] == source_cluster) {
                return true;
            }
        }
    }
    return false;
}

static const char* fat16_copy_error_text(Fat16CopyResult result) {
    switch (result) {
    case fat16_copy_unsupported_destination:
        return "粘贴目标需要 A: FAT16";
    case fat16_copy_source_read_failed:
        return "复制失败：源磁盘读取错误";
    case fat16_copy_destination_read_failed:
        return "复制失败：目标目录读取错误";
    case fat16_copy_destination_write_failed:
        return "复制失败：目标磁盘写入错误";
    case fat16_copy_no_space:
        return "复制失败：A: 空间不足";
    case fat16_copy_duplicate_name:
        return "复制失败：目标已有同名项";
    case fat16_copy_entry_limit:
        return "复制失败：目标目录已满或源目录超过128项";
    case fat16_copy_depth_limit:
        return "复制失败：文件夹层级超过限制";
    case fat16_copy_invalid_source_chain:
        return "复制失败：源文件系统数据无效";
    case fat16_copy_into_self:
        return "不能将文件夹复制到自身内部";
    case fat16_copy_success:
        return "";
    }
    return "复制失败";
}

static void copy_selected_file_manager_entry() {
    if (!file_manager_volumes[file_manager_volume_index].mounted ||
        file_manager_selected >= file_manager_entry_count) {
        return;
    }
    file_manager_clipboard_entry =
        file_manager_entries[file_manager_selected];
    file_manager_clipboard_volume = file_manager_volume_index;
    file_manager_clipboard_valid = true;
    copy_zex_literal(file_manager_feedback, sizeof(file_manager_feedback),
                     "已复制 ");
    append_text(file_manager_feedback, sizeof(file_manager_feedback),
                file_manager_clipboard_entry.name);
    render_zex_window();
}

static void paste_file_manager_clipboard(bool file_manager) {
    if (!file_manager_clipboard_valid) return;
    uint32_t destination_parent =
        file_manager && file_manager_volume_index == 0
            ? file_manager_directory_cluster : 0;
    if (copy_target_is_inside_source(file_manager, destination_parent)) {
        copy_zex_literal(file_manager_feedback, sizeof(file_manager_feedback),
                         fat16_copy_error_text(fat16_copy_into_self));
        if (file_manager) redraw_file_manager();
        return;
    }

    FatVolume& destination = file_manager_volumes[0];
    if (!mount_nova_data_volume(destination)) {
        copy_zex_literal(file_manager_feedback, sizeof(file_manager_feedback),
                         "粘贴失败：A: 数据盘不可用");
        if (file_manager) redraw_file_manager();
        return;
    }
    const FatVolume& source =
        file_manager_volumes[file_manager_clipboard_volume];
    uint8_t record[32] = {};
    for (uint32_t byte = 0; byte < sizeof(file_manager_clipboard_entry.short_name);
         ++byte) {
        record[byte] = file_manager_clipboard_entry.short_name[byte];
    }
    record[11] = file_manager_clipboard_entry.attributes;
    record[20] = static_cast<uint8_t>(
        file_manager_clipboard_entry.cluster >> 16);
    record[21] = static_cast<uint8_t>(
        file_manager_clipboard_entry.cluster >> 24);
    record[26] = static_cast<uint8_t>(file_manager_clipboard_entry.cluster);
    record[27] = static_cast<uint8_t>(
        file_manager_clipboard_entry.cluster >> 8);
    record[28] = static_cast<uint8_t>(file_manager_clipboard_entry.size);
    record[29] = static_cast<uint8_t>(
        file_manager_clipboard_entry.size >> 8);
    record[30] = static_cast<uint8_t>(
        file_manager_clipboard_entry.size >> 16);
    record[31] = static_cast<uint8_t>(
        file_manager_clipboard_entry.size >> 24);

    const Fat16CopyResult result = copy_fat16_item(
        source, destination, record, destination_parent, 0);
    if (result == fat16_copy_success) {
        copy_zex_literal(file_manager_feedback, sizeof(file_manager_feedback),
                         "粘贴完成");
    } else if (file_manager_clipboard_entry.directory) {
        copy_zex_literal(file_manager_feedback, sizeof(file_manager_feedback),
                         "复制未完成：目标文件夹可能部分写入；");
        append_text(file_manager_feedback, sizeof(file_manager_feedback),
                    fat16_copy_error_text(result));
    } else {
        copy_zex_literal(file_manager_feedback, sizeof(file_manager_feedback),
                         fat16_copy_error_text(result));
    }
    if (file_manager) reload_file_manager_directory();
    else redraw_context_menu_scene();
}

static void begin_create_dialog(bool directory) {
    create_dialog_directory = directory;
    create_dialog_file_manager = context_menu_file_manager;
    create_dialog_volume = 0;
    create_dialog_parent_cluster =
        context_menu_file_manager ? file_manager_directory_cluster : 0;
    create_dialog_name_length = 0;
    create_dialog_name[0] = '\0';
    create_dialog_error[0] = '\0';
    if (!mount_nova_data_volume(file_manager_volumes[0])) {
        copy_zex_literal(create_dialog_error, sizeof(create_dialog_error),
                         "A: data disk unavailable");
    }
    create_dialog_open = true;
    redraw_context_menu_scene();
}

static void draw_create_dialog() {
    const int x = (static_cast<int>(screen_width) - 440) / 2;
    const int y = (static_cast<int>(screen_height) - 220) / 2;
    fill_rounded_rect_gradient(x, y, 440, 220, 12, 0xFF52718D, 0xFF1A2E43);
    fill_rounded_rect_gradient(x + 2, y + 2, 436, 216, 10,
                               0xF0182B40, 0xE80F1D2B);
    fill_rounded_rect_gradient(x + 4, y + 4, 432, 42, 8,
                               0x28618C, 0x17466D);
    fill_rect(x + 4, y + 34, 432, 12, 0x17466D);
    draw_text(create_dialog_directory ? "新建文件夹" : "新建文件",
              x + 20, y + 15, 1, 0xFFFFFF);
    draw_text("8.3 Name:", x + 24, y + 82, 1, 0xE3EDF7);
    fill_rounded_rect_gradient(x + 24, y + 112, 392, 42, 6,
                               0x0C1C2C, 0x10253B);
    fill_rect(x + 24, y + 112, 392, 1, 0x54718D);

    char visible_name[14];
    for (uint32_t index = 0; index < create_dialog_name_length; ++index) {
        visible_name[index] = create_dialog_name[index];
    }
    visible_name[create_dialog_name_length] = '_';
    visible_name[create_dialog_name_length + 1] = '\0';
    draw_text(visible_name, x + 36, y + 122, 1, 0xFFFFFF);
    if (create_dialog_error[0] != '\0') {
        draw_text(create_dialog_error, x + 24, y + 166, 1, 0xFFB7A8);
    } else {
        draw_text("Enter: create    Esc: cancel", x + 24, y + 166, 1,
                  0x9BB1C8);
    }
}

static char create_dialog_character(uint8_t scan_code) {
    if (scan_code >= 0x02 && scan_code <= 0x0B) {
        return "1234567890"[scan_code - 0x02];
    }
    if (scan_code >= 0x10 && scan_code <= 0x19) {
        return "qwertyuiop"[scan_code - 0x10];
    }
    if (scan_code >= 0x1E && scan_code <= 0x26) {
        return "asdfghjkl"[scan_code - 0x1E];
    }
    if (scan_code >= 0x2C && scan_code <= 0x32) {
        return "zxcvbnm"[scan_code - 0x2C];
    }
    if (scan_code == 0x0C) return '-';
    if (scan_code == 0x34) return '.';
    return '\0';
}

static bool handle_create_dialog_key(uint8_t scan_code, bool extended) {
    if (!create_dialog_open) return false;
    if ((scan_code & 0x80) != 0) return true;
    if (extended) return true;
    if (scan_code == 0x01) {
        create_dialog_open = false;
        redraw_context_menu_scene();
        return true;
    }
    if (scan_code == 0x0E) {
        if (create_dialog_name_length != 0) {
            --create_dialog_name_length;
            create_dialog_name[create_dialog_name_length] = '\0';
            create_dialog_error[0] = '\0';
            redraw_context_menu_scene();
        }
        return true;
    }
    if (scan_code == 0x1C) {
        const Fat16CreateResult result = create_fat16_entry(
            file_manager_volumes[create_dialog_volume],
            create_dialog_parent_cluster,
            create_dialog_name,
            create_dialog_directory
        );
        if (result == fat16_create_success) {
            create_dialog_open = false;
            if (create_dialog_file_manager) {
                reload_file_manager_directory();
            } else {
                redraw_context_menu_scene();
            }
        } else {
            const char* message =
                result == fat16_create_invalid_name ? "Invalid 8.3 name" :
                result == fat16_create_directory_read_failed ? "Directory read failed" :
                result == fat16_create_duplicate_name ? "Name already exists" :
                result == fat16_create_directory_full ? "Directory full or read error" :
                result == fat16_create_no_space ? "Disk full" :
                result == fat16_create_directory_init_failed ? "Folder setup failed" :
                result == fat16_create_entry_read_failed ? "Directory read failed" :
                result == fat16_create_entry_write_failed ? "Disk write failed" :
                "A: FAT16 required";
            copy_zex_literal(create_dialog_error, sizeof(create_dialog_error),
                             message);
            redraw_context_menu_scene();
        }
        return true;
    }

    const char character = create_dialog_character(scan_code);
    if (character != '\0' && create_dialog_name_length < 12) {
        create_dialog_name[create_dialog_name_length++] = character;
        create_dialog_name[create_dialog_name_length] = '\0';
        create_dialog_error[0] = '\0';
        redraw_context_menu_scene();
    }
    return true;
}

static void install_zex_syscall_gate() {
    const uintptr_t handler = reinterpret_cast<uintptr_t>(&zex_interrupt_handler);
    ZexIdtEntry& gate = zex_idt[0x80];
    gate.offset_low = static_cast<uint16_t>(handler);
    gate.selector = 0x18;
    gate.ist = 0;
    gate.attributes = 0x8E;
    gate.offset_middle = static_cast<uint16_t>(handler >> 16);
    gate.offset_high = static_cast<uint32_t>(handler >> 32);
    gate.reserved = 0;

    const uint16_t limit = static_cast<uint16_t>(sizeof(zex_idt) - 1);
    const uintptr_t base = reinterpret_cast<uintptr_t>(zex_idt);
    zex_idtr[0] = static_cast<uint8_t>(limit);
    zex_idtr[1] = static_cast<uint8_t>(limit >> 8);
    for (uint32_t byte = 0; byte < 8; ++byte) {
        zex_idtr[byte + 2] = static_cast<uint8_t>(base >> (byte * 8));
    }
    __asm__ volatile("lidt %0" : : "m"(zex_idtr));
}

static uint16_t read_zex_u16(const uint8_t* image, uint32_t offset) {
    return static_cast<uint16_t>(image[offset]) |
           (static_cast<uint16_t>(image[offset + 1]) << 8);
}

static uint64_t read_zex_u64(const uint8_t* image, uint32_t offset) {
    uint64_t value = 0;
    for (uint32_t byte = 0; byte < 8; ++byte) {
        value |= static_cast<uint64_t>(image[offset + byte]) << (byte * 8);
    }
    return value;
}

static uintptr_t zex_program_address(uint32_t program) {
    return zex_load_address + static_cast<uintptr_t>(program) * 0x40000;
}

static bool copy_zex_string(uint64_t address, char* destination, uint32_t capacity) {
    if (capacity == 0 || address < zex_runtime.data_start ||
        address >= zex_runtime.data_end) {
        return false;
    }

    const char* source = reinterpret_cast<const char*>(
        static_cast<uintptr_t>(address)
    );
    const uint32_t available = zex_runtime.data_end - static_cast<uint32_t>(address);
    const uint32_t limit = available < capacity ? available : capacity;
    for (uint32_t index = 0; index < limit; ++index) {
        destination[index] = source[index];
        if (source[index] == '\0') return true;
    }
    destination[capacity - 1] = '\0';
    return false;
}

static bool load_zex_program(const ZexProgram& program, uint64_t& entry) {
    const uint32_t header_size = 36;
    const uintptr_t load_address = zex_program_address(active_zex_program);
    if (program.image == 0 || program.image_size < header_size) return false;
    if (read_zex_u16(program.image, 0) != 0x575A ||
        read_zex_u16(program.image, 2) != 2) {
        return false;
    }

    entry = read_zex_u64(program.image, 4);
    const uint64_t code_size = read_zex_u64(program.image, 12);
    const uint64_t data_size = read_zex_u64(program.image, 20);
    const uint64_t bss_size = read_zex_u64(program.image, 28);
    const uint64_t image_size = header_size + code_size + data_size;
    const uint64_t total_size = image_size + bss_size;
    if (code_size == 0 || image_size != program.image_size ||
        total_size > 256 * 1024 ||
        entry < load_address + header_size ||
        entry >= load_address + header_size + code_size) {
        return false;
    }

    uint8_t* const image = reinterpret_cast<uint8_t*>(load_address);
    for (uint32_t offset = 0; offset < program.image_size; ++offset) {
        image[offset] = program.image[offset];
    }
    zex_runtime.code_end = static_cast<uint32_t>(
        load_address + header_size + code_size
    );
    zex_runtime.data_start = zex_runtime.code_end;
    zex_runtime.data_end = static_cast<uint32_t>(
        zex_runtime.data_start + data_size
    );
    for (uint32_t offset = header_size;
         offset + 1 < zex_runtime.code_end - load_address; ++offset) {
        if (image[offset] == 0x0F && image[offset + 1] == 0x05) {
            image[offset] = 0xCD;
            image[offset + 1] = 0x80;
            ++offset;
        }
    }
    for (uint32_t offset = static_cast<uint32_t>(image_size);
         offset < static_cast<uint32_t>(total_size); ++offset) {
        image[offset] = 0;
    }
    return true;
}

static void launch_or_focus_app(uint32_t app) {
    if (app >= 5) return;
    if (zex_window_states[app].window_open) {
        select_zex_window(app);
        return;
    }
    run_zex_program(app);
}

static void process_running_app_action() {
    if (pending_start_menu) {
        pending_start_menu = false;
        restore_mouse_cursor();
        start_menu_open = !start_menu_open;
        refresh_start_menu();
        if (start_menu_open) draw_mouse_cursor();
    }
    if (pending_zex_program == no_pending_zex_program) return;

    const uint32_t app = pending_zex_program;
    pending_zex_program = no_pending_zex_program;
    launch_or_focus_app(app);
}

static bool handle_running_app_key(uint8_t key, bool extended, bool released) {
    if (!extended && key == 0x38) {
        keyboard_alt_down = !released;
        return true;
    }
    if (released) return true;
    if (create_dialog_open) {
        return handle_create_dialog_key(key, extended);
    }

    if (extended && (key == 0x5B || key == 0x5C)) {
        restore_mouse_cursor();
        start_menu_open = !start_menu_open;
        refresh_start_menu();
        if (start_menu_open) draw_mouse_cursor();
        return true;
    }

    if (start_menu_open) {
        if (!extended && key == 0x01) {
            restore_mouse_cursor();
            start_menu_open = false;
            render_open_zex_windows();
        } else if (extended && (key == 0x48 || key == 0x50)) {
            if (key == 0x48) {
                menu_selection = menu_selection == 0 ? 6 : menu_selection - 1;
            } else {
                menu_selection = menu_selection == 6 ? 0 : menu_selection + 1;
            }
            restore_mouse_cursor();
            refresh_start_menu_actions();
            draw_mouse_cursor();
        } else if (!extended && key == 0x1C) {
            if (menu_selection < 5) {
                const uint32_t app = menu_selection;
                restore_mouse_cursor();
                start_menu_open = false;
                render_open_zex_windows();
                launch_or_focus_app(app);
            } else if (menu_selection == 5) {
                restart_system();
            } else {
                shutdown_system();
            }
        }
        return true;
    }

    if (extended == false && key == 0x3E && keyboard_alt_down) {
        close_zex_window(focused_zex_program);
        return true;
    }
    return false;
}

static void wait_for_zex_key() {
    while (!zex_runtime.close_requested) {
        const uint8_t status = in8(0x64);
        if ((status & 1) == 0) {
            __asm__ volatile("pause");
            continue;
        }
        const uint8_t data = in8(0x60);
        if ((status & 0x20) != 0) {
            if (mouse_packet_stage == 0) {
                if ((data & 0x08) != 0) {
                    mouse_packet[0] = data;
                    mouse_packet_stage = 1;
                }
            } else {
                mouse_packet[mouse_packet_stage++] = data;
                if (mouse_packet_stage == 3) {
                    mouse_packet_stage = 0;
                    handle_mouse_packet();
                    process_running_app_action();
                }
            }
        } else if (data == 0xE0) {
            keyboard_extended = true;
        } else {
            const bool released = (data & 0x80) != 0;
            const uint8_t key = data & 0x7F;
            const bool extended = keyboard_extended;
            keyboard_extended = false;
            if (!handle_running_app_key(key, extended, released) && !released) {
                dispatch_focused_file_manager_key(key, extended);
                if (focused_zex_program == active_zex_program) return;
            }
        }
    }
}

static void copy_zex_literal(char* destination, uint32_t capacity, const char* source) {
    uint32_t index = 0;
    while (index + 1 < capacity && source[index] != '\0') {
        destination[index] = source[index];
        ++index;
    }
    destination[index] = '\0';
}

static void append_text(char* destination, uint32_t capacity, const char* source) {
    uint32_t length = 0;
    while (length + 1 < capacity && destination[length] != '\0') ++length;
    uint32_t index = 0;
    while (length + 1 < capacity && source[index] != '\0') {
        destination[length++] = source[index++];
    }
    destination[length] = '\0';
}

static void update_file_manager_path() {
    copy_zex_literal(file_manager_status, sizeof(file_manager_status),
                     file_manager_volume_index == 0 ? "A:\\" : "B:\\");
    for (uint32_t index = 0; index < file_manager_parent_depth; ++index) {
        append_text(file_manager_status, sizeof(file_manager_status),
                    file_manager_parent_names[index]);
        append_text(file_manager_status, sizeof(file_manager_status), "\\");
    }
}

static void redraw_file_manager() {
    update_file_manager_path();
    render_zex_window();
}

static void reload_file_manager_directory() {
    file_manager_read_error = !load_file_manager_directory();
    if (file_manager_read_error) {
        file_manager_entry_count = 0;
        file_manager_scroll = 0;
        file_manager_entries_truncated = false;
    }
    redraw_file_manager();
}

static void refresh_file_manager_volume() {
    mount_fat_volume(file_manager_volumes[file_manager_volume_index]);
    file_manager_directory_cluster = 0;
    file_manager_parent_depth = 0;
    reload_file_manager_directory();
}

static void switch_file_manager_volume(uint8_t volume_index) {
    if (volume_index >= 2) return;
    file_manager_volume_index = volume_index;
    mount_fat_volume(file_manager_volumes[file_manager_volume_index]);
    file_manager_directory_cluster = 0;
    file_manager_parent_depth = 0;
    reload_file_manager_directory();
}

static void file_manager_go_parent() {
    if (file_manager_parent_depth == 0) return;
    --file_manager_parent_depth;
    file_manager_directory_cluster =
        file_manager_parent_clusters[file_manager_parent_depth];
    reload_file_manager_directory();
}

static void file_manager_open_selected() {
    if (file_manager_selected >= file_manager_entry_count) return;
    const FileManagerEntry& entry = file_manager_entries[file_manager_selected];
    if (entry.directory) {
        if (file_manager_parent_depth >= 16) {
            copy_zex_literal(file_manager_status, sizeof(file_manager_status),
                             "目录层级达到上限");
            return;
        }
        file_manager_parent_clusters[file_manager_parent_depth] =
            file_manager_directory_cluster;
        copy_zex_literal(file_manager_parent_names[file_manager_parent_depth],
                         sizeof(file_manager_parent_names[0]), entry.name);
        ++file_manager_parent_depth;
        file_manager_directory_cluster = entry.cluster;
        reload_file_manager_directory();
    }
}

static void file_manager_select_mouse_row() {
    const int window_x = zex_runtime.window_x;
    const int window_y = zex_runtime.window_y;
    if (mouse_y >= window_y + 76 && mouse_y < window_y + 114) {
        if (mouse_x >= window_x + 30 && mouse_x < window_x + 142) {
            switch_file_manager_volume(0);
        }
        return;
    }
    if (mouse_y >= window_y + 122 && mouse_y < window_y + 160 &&
        mouse_x >= window_x + 30 && mouse_x < window_x + 142) {
        switch_file_manager_volume(1);
        return;
    }

    const int toolbar_y = window_y + 68;
    if (mouse_y >= toolbar_y && mouse_y < toolbar_y + 38) {
        if (mouse_x >= window_x + zex_runtime.window_width - 102 &&
            mouse_x < window_x + zex_runtime.window_width - 28) {
            refresh_file_manager_volume();
        } else if (mouse_x >= window_x + zex_runtime.window_width - 190 &&
                   mouse_x < window_x + zex_runtime.window_width - 110) {
            file_manager_go_parent();
        }
        return;
    }

    const int action_toolbar_y = toolbar_y + 38;
    if (mouse_y >= action_toolbar_y && mouse_y < action_toolbar_y + 32) {
        if (mouse_x >= window_x + 179 && mouse_x < window_x + 213) {
            copy_selected_file_manager_entry();
        }
        return;
    }

    const int grid_left = window_x + 181;
    const int grid_top = window_y + 140;
    if (mouse_x < grid_left || mouse_y < grid_top) return;
    const uint32_t column = static_cast<uint32_t>(mouse_x - grid_left) / 132;
    const uint32_t row = static_cast<uint32_t>(mouse_y - grid_top) / 140;
    if (column >= file_manager_columns || row >= file_manager_rows ||
        static_cast<uint32_t>(mouse_x - grid_left) % 132 >= 116 ||
        static_cast<uint32_t>(mouse_y - grid_top) % 140 >= 132) return;
    const uint32_t index =
        file_manager_scroll + row * file_manager_columns + column;
    if (index >= file_manager_entry_count ||
        index >= file_manager_scroll + file_manager_visible_entries) return;
    if (file_manager_selected != index) {
        file_manager_selected = index;
        redraw_file_manager();
    }
}

static void handle_file_manager_key(uint8_t scan_code, bool extended) {
    if (extended) {
        if (scan_code == 0x48 && file_manager_entry_count != 0) {
            if (file_manager_selected != 0) --file_manager_selected;
            if (file_manager_selected < file_manager_scroll) {
                file_manager_scroll =
                    file_manager_selected / file_manager_visible_entries *
                    file_manager_visible_entries;
            }
            redraw_file_manager();
        } else if (scan_code == 0x50 && file_manager_entry_count != 0) {
            if (file_manager_selected + 1 < file_manager_entry_count) {
                ++file_manager_selected;
            }
            if (file_manager_selected >=
                file_manager_scroll + file_manager_visible_entries) {
                file_manager_scroll =
                    file_manager_selected / file_manager_visible_entries *
                    file_manager_visible_entries;
            }
            redraw_file_manager();
        } else if (scan_code == 0x49 && file_manager_entry_count != 0) {
            file_manager_selected = file_manager_selected > file_manager_visible_entries
                ? file_manager_selected - file_manager_visible_entries : 0;
            file_manager_scroll =
                file_manager_selected / file_manager_visible_entries *
                file_manager_visible_entries;
            redraw_file_manager();
        } else if (scan_code == 0x51 && file_manager_entry_count != 0) {
            const uint32_t last_entry = file_manager_entry_count - 1;
            file_manager_selected = file_manager_selected + file_manager_visible_entries
                < last_entry ? file_manager_selected + file_manager_visible_entries
                             : last_entry;
            file_manager_scroll =
                file_manager_selected / file_manager_visible_entries *
                file_manager_visible_entries;
            redraw_file_manager();
        }
        return;
    }

    switch (scan_code) {
    case 0x01:
        if (context_menu_open) close_context_menu();
        else close_zex_window(focused_zex_program);
        break;
    case 0x0E:
        file_manager_go_parent();
        break;
    case 0x0F:
        switch_file_manager_volume(
            static_cast<uint8_t>(1 - file_manager_volume_index)
        );
        break;
    case 0x1C:
        file_manager_open_selected();
        break;
    case 0x3F:
        refresh_file_manager_volume();
        break;
    default:
        break;
    }
}

static void position_zex_window() {
    uint32_t open_count = 0;
    for (uint32_t app = 0; app < 5; ++app) {
        if (zex_window_states[app].window_open) ++open_count;
    }

    zex_runtime.window_x =
        (static_cast<int>(screen_width) - zex_runtime.window_width) / 2 +
        static_cast<int>(open_count) * 42;
    zex_runtime.window_y =
        (static_cast<int>(screen_height) - zex_runtime.window_height) / 2 +
        static_cast<int>(open_count) * 34;
    if (zex_runtime.window_x < 20) zex_runtime.window_x = 20;
    if (zex_runtime.window_y < 20) zex_runtime.window_y = 20;
    const int max_x = static_cast<int>(screen_width) -
        zex_runtime.window_width - 20;
    const int max_y = static_cast<int>(screen_height) -
        zex_runtime.window_height - 90;
    if (zex_runtime.window_x > max_x) zex_runtime.window_x = max_x;
    if (zex_runtime.window_y > max_y) zex_runtime.window_y = max_y;
}

static void run_zex_file_manager() {
    zex_runtime.file_manager = true;
    zex_runtime.window_open = true;
    zex_runtime.close_requested = false;
    zex_runtime.window_width = 1120;
    zex_runtime.window_height = 760;
    position_zex_window();
    zex_runtime.window_order = ++next_window_order;
    copy_zex_literal(zex_runtime.title, sizeof(zex_runtime.title), "文件管理器");
    file_manager_volumes[1].ata_drive = 1;
    mount_nova_data_volume(file_manager_volumes[0]);
    mount_fat_volume(file_manager_volumes[1]);
    file_manager_feedback[0] = '\0';
    file_manager_volume_index = file_manager_volumes[1].mounted ? 1 : 0;
    file_manager_directory_cluster = 0;
    file_manager_parent_depth = 0;
    keyboard_extended = false;
    keyboard_alt_down = false;
    reload_file_manager_directory();

    while (!zex_runtime.close_requested) {
        const uint8_t status = in8(0x64);
        if ((status & 1) == 0) {
            __asm__ volatile("pause");
            continue;
        }

        const uint8_t data = in8(0x60);
        if ((status & 0x20) != 0) {
            if (mouse_packet_stage == 0) {
                if ((data & 0x08) != 0) {
                    mouse_packet[0] = data;
                    mouse_packet_stage = 1;
                }
            } else {
                mouse_packet[mouse_packet_stage++] = data;
                if (mouse_packet_stage == 3) {
                    mouse_packet_stage = 0;
                    handle_mouse_packet();
                    process_running_app_action();
                }
            }
        } else if (data == 0xE0) {
            keyboard_extended = true;
        } else {
            const bool released = (data & 0x80) != 0;
            const uint8_t scan_code = data & 0x7F;
            const bool extended = keyboard_extended;
            keyboard_extended = false;
            if (!handle_running_app_key(scan_code, extended, released) &&
                !released) {
                dispatch_focused_file_manager_key(scan_code, extended);
            }
        }
    }

    restore_mouse_cursor();
    zex_runtime.window_open = false;
    zex_runtime.file_manager = false;
}

static void show_zex_load_error() {
    zex_runtime.window_open = true;
    zex_runtime.close_requested = false;
    zex_runtime.window_width = 520;
    zex_runtime.window_height = 240;
    position_zex_window();
    zex_runtime.window_order = ++next_window_order;
    copy_zex_literal(zex_runtime.title, sizeof(zex_runtime.title), "程序加载失败");
    copy_zex_literal(zex_runtime.message, sizeof(zex_runtime.message), "ZEX程序数据无效");
    render_zex_window();
    wait_for_zex_key();
    zex_runtime.window_open = false;
    render_open_zex_windows();
}

static void run_zex_program(uint32_t program_index) {
    if (program_index >= sizeof(zex_programs) / sizeof(zex_programs[0])) return;
    if (zex_window_states[program_index].window_open) {
        select_zex_window(program_index);
        return;
    }

    const bool parent_running = zex_runtime.running;
    const uint32_t parent_program = active_zex_program;
    if (parent_running) {
        zex_window_states[parent_program] = zex_runtime;
    }
    active_zex_program = program_index;
    zex_runtime = ZexRuntime();
    zex_runtime.running = true;
    keyboard_alt_down = false;
    uint64_t entry = 0;
    if (!load_zex_program(zex_programs[program_index], entry)) {
        show_zex_load_error();
    } else {
        mouse_cursor_drawn = false;
        zex_call_entry(entry);
    }
    zex_runtime.running = false;
    zex_runtime.window_open = false;
    zex_runtime.close_requested = false;
    zex_window_states[program_index] = zex_runtime;

    if (focused_zex_program == program_index) {
        focused_zex_program = no_pending_zex_program;
        uint32_t highest_order = 0;
        for (uint32_t app = 0; app < 5; ++app) {
            if (zex_window_states[app].window_open &&
                zex_window_states[app].window_order >= highest_order) {
                focused_zex_program = app;
                highest_order = zex_window_states[app].window_order;
            }
        }
    }

    if (parent_running) {
        active_zex_program = parent_program;
        zex_runtime = zex_window_states[parent_program];
    } else {
        zex_runtime = ZexRuntime();
    }
    refresh_taskbar();
}

static void render_zex_window() {
    const bool opening =
        zex_runtime.window_open &&
        !zex_window_states[active_zex_program].window_open;
    if (opening && zex_runtime.window_order == 0) {
        zex_runtime.window_order = ++next_window_order;
    }
    if (opening) focused_zex_program = active_zex_program;
    zex_window_states[active_zex_program] = zex_runtime;
    if (opening) refresh_taskbar();
    else render_open_zex_windows();
}

extern "C" void zex_syscall_dispatch(ZexRegisterFrame* registers) {
    if (registers == 0 || !zex_runtime.running) return;

    switch (registers->rax) {
    case 0:
        zex_runtime.running = false;
        registers->rip = reinterpret_cast<uintptr_t>(&zex_exit_trampoline);
        registers->rax = 0;
        break;
    case 1:
        if (copy_zex_string(
                registers->rdi, zex_runtime.message, sizeof(zex_runtime.message)
            )) {
            render_zex_window();
            registers->rax = 0;
        } else {
            registers->rax = static_cast<uint64_t>(-1);
        }
        break;
    case 2:
        wait_for_zex_key();
        registers->rax = 0;
        break;
    case 5:
        if (!copy_zex_string(
                registers->rdi, zex_runtime.title, sizeof(zex_runtime.title)
            )) {
            registers->rax = static_cast<uint64_t>(-1);
            break;
        }
        zex_runtime.window_width = registers->rsi < 320
            ? 320 : static_cast<int>(registers->rsi);
        zex_runtime.window_height = registers->rdx < 220
            ? 220 : static_cast<int>(registers->rdx);
        if (zex_runtime.window_width > static_cast<int>(screen_width) - 80) {
            zex_runtime.window_width = static_cast<int>(screen_width) - 80;
        }
        if (zex_runtime.window_height > static_cast<int>(screen_height) - 100) {
            zex_runtime.window_height = static_cast<int>(screen_height) - 100;
        }
        position_zex_window();
        zex_runtime.window_order = ++next_window_order;
        zex_runtime.window_open = true;
        render_zex_window();
        registers->rax = 0;
        break;
    case 6:
        run_zex_file_manager();
        registers->rax = 0;
        break;
    default:
        registers->rax = static_cast<uint64_t>(-1);
        break;
    }
}

static uint16_t pit_read_count() {
    out8(0x43, 0);
    const uint16_t low = in8(0x40);
    const uint16_t high = in8(0x40);
    return low | (high << 8);
}

static void wait_pit_ticks(uint32_t ticks) {
    uint16_t previous = pit_read_count();
    while (ticks != 0) {
        const uint16_t current = pit_read_count();
        if (current > previous) --ticks;
        previous = current;
        __asm__ volatile("pause");
    }
}

static void draw_loading_screen() {
    render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
    fill_rect(0, 0, static_cast<int>(screen_width), static_cast<int>(screen_height), 0x07172A);

    const int center_x = static_cast<int>(screen_width / 2);
    const int center_y = static_cast<int>(screen_height / 2);
    draw_logo(center_x - 160, center_y - 190, 320);

    const int progress_x = center_x - 180;
    const int progress_y = center_y + 150;
    fill_rect(progress_x, progress_y, 360, 8, 0x31506C);
    fill_rect(progress_x + 2, progress_y + 2, 356, 4, 0x102B45);
    present_backbuffer();

    for (int progress = 0; progress <= 100; progress += 5) {
        const int progress_width = progress * 356 / 100;
        fill_rect(progress_x + 2, progress_y + 2, progress_width, 4, 0x36BDF0);
        present_rect(progress_x + 2, progress_y + 2, progress_width, 4);
        wait_pit_ticks(1);
    }
}

static void draw_shutdown_screen() {
    render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
    fill_rect(0, 0, static_cast<int>(screen_width), static_cast<int>(screen_height), 0x07172A);

    const int center_x = static_cast<int>(screen_width / 2);
    const int center_y = static_cast<int>(screen_height / 2);
    draw_logo(center_x - 120, center_y - 190, 240);
    draw_text("正在关机", center_x - 48, center_y + 76, 1, 0xCBD5E1);

    const int progress_x = center_x - 180;
    const int progress_y = center_y + 128;
    fill_rect(progress_x, progress_y, 360, 8, 0x31506C);
    fill_rect(progress_x + 2, progress_y + 2, 356, 4, 0x102B45);
    present_backbuffer();

    for (int progress = 0; progress <= 100; progress += 5) {
        const int progress_width = progress * 356 / 100;
        fill_rect(progress_x + 2, progress_y + 2, progress_width, 4, 0x36BDF0);
        present_rect(progress_x + 2, progress_y + 2, progress_width, 4);
        wait_pit_ticks(1);
    }
}

static __attribute__((noreturn)) void restart_system() {
    while ((in8(0x64) & 2) != 0) __asm__ volatile("pause");
    out8(0x64, 0xFE);
    for (;;) __asm__ volatile("cli; hlt");
}

static __attribute__((noreturn)) void shutdown_system() {
    draw_shutdown_screen();
    fill_rect(0, 0, static_cast<int>(screen_width), static_cast<int>(screen_height), 0);
    present_backbuffer();
    wait_pit_ticks(2);

    out32(0x00F4, 0x10);
    out16(0x0604, 0x3400);
    out16(0xB004, 0x2000);
    for (;;) __asm__ volatile("cli; hlt");
}

static bool wait_mouse_input_ready() {
    for (uint32_t timeout = 0; timeout < 1000000; ++timeout) {
        if ((in8(0x64) & 2) == 0) return true;
    }
    return false;
}

static bool wait_mouse_output_ready() {
    for (uint32_t timeout = 0; timeout < 1000000; ++timeout) {
        if ((in8(0x64) & 1) != 0) return true;
    }
    return false;
}

static bool send_mouse_command(uint8_t command) {
    if (!wait_mouse_input_ready()) return false;
    out8(0x64, 0xD4);
    if (!wait_mouse_input_ready()) return false;
    out8(0x60, command);
    if (!wait_mouse_output_ready()) return false;
    return in8(0x60) == 0xFA;
}

static bool initialize_mouse() {
    while ((in8(0x64) & 1) != 0) in8(0x60);
    if (!wait_mouse_input_ready()) return false;
    out8(0x64, 0xA8);
    if (!send_mouse_command(0xF6)) return false;
    if (!send_mouse_command(0xF3)) return false;
    if (!send_mouse_command(200)) return false;
    return send_mouse_command(0xF4);
}

static void restore_mouse_cursor() {
    if (!mouse_cursor_drawn) return;

    for (int row = 0; row < MOUSE_CURSOR_HEIGHT; ++row) {
        const int y = mouse_y + row;
        if (y < 0 || y >= static_cast<int>(screen_height)) continue;
        for (int column = 0; column < MOUSE_CURSOR_WIDTH; ++column) {
            const int x = mouse_x + column;
            if (x < 0 || x >= static_cast<int>(screen_width)) continue;
            framebuffer[static_cast<uint32_t>(y) * (screen_pitch / 4) +
                        static_cast<uint32_t>(x)] = mouse_cursor_background[row * MOUSE_CURSOR_WIDTH + column];
        }
    }
    mouse_cursor_drawn = false;
}

static void draw_mouse_cursor() {
    for (int row = 0; row < MOUSE_CURSOR_HEIGHT; ++row) {
        const int y = mouse_y + row;
        if (y < 0 || y >= static_cast<int>(screen_height)) continue;
        for (int column = 0; column < MOUSE_CURSOR_WIDTH; ++column) {
            const int x = mouse_x + column;
            if (x < 0 || x >= static_cast<int>(screen_width)) continue;
            const int pixel_index = row * MOUSE_CURSOR_WIDTH + column;
            const uint32_t offset = static_cast<uint32_t>(y) * (screen_pitch / 4) +
                                    static_cast<uint32_t>(x);
            const uint32_t background = framebuffer[offset];
            mouse_cursor_background[pixel_index] = background;
            const uint8_t alpha = mouse_cursor_coverage[pixel_index];
            if (alpha != 0) {
                const uint32_t shade = mouse_cursor_shade[pixel_index];
                const uint32_t color = (shade << 16) | (shade << 8) | shade;
                framebuffer[offset] = mix_color(background, color, alpha, 255);
            }
        }
    }
    mouse_cursor_drawn = true;
}

static void move_mouse(int delta_x, int delta_y) {
    const int max_x = static_cast<int>(screen_width) - 1;
    const int max_y = static_cast<int>(screen_height) - 1;
    mouse_x += delta_x;
    mouse_y += delta_y;
    if (mouse_x < 0) mouse_x = 0;
    if (mouse_x > max_x) mouse_x = max_x;
    if (mouse_y < 0) mouse_y = 0;
    if (mouse_y > max_y) mouse_y = max_y;
}

static uint32_t zex_window_at_mouse() {
    uint32_t selected = no_pending_zex_program;
    uint32_t highest_order = 0;
    for (uint32_t app = 0; app < 5; ++app) {
        const ZexRuntime& window = zex_window_states[app];
        if (!window.window_open || window.window_order < highest_order) continue;
        if (mouse_x >= window.window_x &&
            mouse_x < window.window_x + window.window_width &&
            mouse_y >= window.window_y &&
            mouse_y < window.window_y + window.window_height) {
            selected = app;
            highest_order = window.window_order;
        }
    }
    return selected;
}

static bool handle_running_start_menu_click() {
    if (!start_menu_open) return false;
    const int bottom = static_cast<int>(screen_height);
    if (mouse_x >= 52 && mouse_x < 562) {
        for (uint8_t app = 0; app < 5; ++app) {
            const int row_y = bottom - 536 + static_cast<int>(app) * 46;
            if (mouse_y >= row_y && mouse_y < row_y + 44) {
                pending_zex_program = app;
                start_menu_open = false;
                render_open_zex_windows();
                return true;
            }
        }
        if (mouse_y >= bottom - 264 && mouse_y < bottom - 212) {
            restart_system();
        }
        if (mouse_y >= bottom - 204 && mouse_y < bottom - 152) {
            shutdown_system();
        }
    }

    if (mouse_x < 24 || mouse_x >= 594 ||
        mouse_y < bottom - 618 || mouse_y >= bottom - 88) {
        start_menu_open = false;
        render_open_zex_windows();
        return false;
    }
    return true;
}

static bool request_window_app_switch() {
    if (!zex_runtime.running) return false;

    const int screen_bottom = static_cast<int>(screen_height);
    const uint32_t taskbar_app = taskbar_app_at(mouse_x, mouse_y);
    if (taskbar_app != no_pending_zex_program) {
        select_zex_window(taskbar_app);
        return true;
    }
    const uint32_t desktop_app = desktop_app_at(mouse_x, mouse_y);
    if (desktop_app != no_pending_zex_program) {
        if (zex_window_states[desktop_app].window_open) {
            select_zex_window(desktop_app);
        } else {
            pending_zex_program = desktop_app;
        }
        return true;
    }
    if (mouse_x >= 22 && mouse_x < 74 &&
        mouse_y >= screen_bottom - 64 && mouse_y < screen_bottom - 12) {
        pending_start_menu = true;
        return true;
    }
    return false;
}

static void process_pending_desktop_action() {
    if (pending_start_menu) {
        pending_start_menu = false;
        start_menu_open = true;
        menu_selection = 0;
        restore_mouse_cursor();
        refresh_start_menu();
        draw_mouse_cursor();
        return;
    }

    if (pending_zex_program == no_pending_zex_program) return;
    const uint32_t program = pending_zex_program;
    pending_zex_program = no_pending_zex_program;
    if (start_menu_open) {
        restore_mouse_cursor();
        start_menu_open = false;
        refresh_start_menu();
        draw_mouse_cursor();
    }
    run_zex_program(program);
}

static void handle_mouse_packet() {
    const uint8_t flags = mouse_packet[0];
    if ((flags & 0xC0) != 0) return;

    restore_mouse_cursor();
    move_mouse(static_cast<int8_t>(mouse_packet[1]),
               -static_cast<int8_t>(mouse_packet[2]));

    const uint8_t buttons = flags & 7;
    if (create_dialog_open) {
        mouse_buttons = buttons;
        draw_mouse_cursor();
        return;
    }

    if ((buttons & 2) != 0 && (mouse_buttons & 2) == 0) {
        const uint32_t clicked_window = zex_window_at_mouse();
        if (clicked_window == no_pending_zex_program) {
            open_context_menu(false);
        } else if (clicked_window == focused_zex_program &&
                   zex_window_states[clicked_window].file_manager) {
            open_context_menu(true);
        }
    }
    if ((buttons & 1) != 0 && (mouse_buttons & 1) == 0) {
        if (handle_context_menu_click()) {
            mouse_buttons = buttons;
            if (!mouse_cursor_drawn) draw_mouse_cursor();
            return;
        }
        if (zex_runtime.window_open) {
            bool consumed = handle_running_start_menu_click();
            if (!consumed) consumed = request_window_app_switch();
            if (!consumed) {
                const uint32_t clicked_window = zex_window_at_mouse();
                if (clicked_window != no_pending_zex_program) {
                    if (clicked_window != focused_zex_program) {
                        select_zex_window(clicked_window);
                    } else {
                        const ZexRuntime& window =
                            zex_window_states[clicked_window];
                        if (mouse_x >= window.window_x +
                                window.window_width - 42 &&
                            mouse_x < window.window_x +
                                window.window_width - 16 &&
                            mouse_y >= window.window_y + 10 &&
                            mouse_y < window.window_y + 34) {
                            close_zex_window(clicked_window);
                        } else {
                            dispatch_focused_file_manager_click();
                        }
                    }
                }
            }
        } else {
            const int screen_bottom = static_cast<int>(screen_height);
            bool launch_from_start_menu = false;
            if (start_menu_open && mouse_x >= 52 && mouse_x < 562) {
                const int menu_top = screen_bottom - 618;
                for (uint8_t app = 0; app < 5; ++app) {
                    const int row_y = menu_top + 82 + static_cast<int>(app) * 46;
                    if (mouse_y >= row_y && mouse_y < row_y + 44) {
                        pending_zex_program = app;
                        pending_start_menu = false;
                        launch_from_start_menu = true;
                        break;
                    }
                }
            }
            if (start_menu_open && mouse_x >= 52 && mouse_x < 562 &&
                mouse_y >= screen_bottom - 264 && mouse_y < screen_bottom - 212) {
                restart_system();
            } else if (start_menu_open && mouse_x >= 52 && mouse_x < 562 &&
                       mouse_y >= screen_bottom - 204 && mouse_y < screen_bottom - 152) {
                shutdown_system();
            } else if (launch_from_start_menu) {
                process_pending_desktop_action();
            } else if (!start_menu_open &&
                       desktop_app_at(mouse_x, mouse_y) != no_pending_zex_program) {
                pending_zex_program = desktop_app_at(mouse_x, mouse_y);
            } else if (mouse_x < 84 && mouse_y >= screen_bottom - 76) {
                start_menu_open = !start_menu_open;
                refresh_start_menu();
            } else if (start_menu_open &&
                       (mouse_x < 24 || mouse_x >= 594 ||
                        mouse_y < screen_bottom - 618 || mouse_y >= screen_bottom - 88)) {
                start_menu_open = false;
                refresh_start_menu();
            }
        }
    }
    mouse_buttons = buttons;
    if (!mouse_cursor_drawn) draw_mouse_cursor();
}

extern "C" __attribute__((noreturn)) void kernel_main(
    uint32_t framebuffer_base,
    uint32_t width,
    uint32_t height,
    uint32_t pitch,
    uint32_t bpp
) {
    if (framebuffer_base == 0 || width == 0 || height == 0 || pitch < width * 4 || bpp != 32) {
        for (;;) __asm__ volatile("cli; hlt");
    }

    framebuffer = reinterpret_cast<volatile uint32_t*>(
        static_cast<unsigned long long>(framebuffer_base));
    screen_width = width;
    screen_height = height;
    screen_pitch = pitch;
    render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
    start_menu_open = false;
    mouse_x = static_cast<int>(screen_width / 2);
    mouse_y = static_cast<int>(screen_height / 2);
    mouse_packet_stage = 0;
    mouse_buttons = 0;
    mouse_cursor_drawn = false;
    keyboard_extended = false;
    keyboard_alt_down = false;
    menu_selection = 0;
    install_zex_syscall_gate();
    initialize_mouse_cursor();
    mpt_initialize();
    if (!load_desktop_wallpaper()) {
        render_target = reinterpret_cast<uint32_t*>(backbuffer_address);
        fill_rect(0, 0, static_cast<int>(screen_width),
                  static_cast<int>(screen_height), 0x07172A);
        draw_text("Nova OS: 无法读取桌面壁纸", 80, 80, 1, 0xFFFFFF);
        present_backbuffer();
        for (;;) __asm__ volatile("cli; hlt");
    }
    draw_loading_screen();
    draw_desktop();
    initialize_mouse();
    draw_mouse_cursor();

    for (;;) {
        const uint8_t status = in8(0x64);
        if ((status & 1) != 0) {
            const uint8_t scan_code = in8(0x60);
            if ((status & 0x20) != 0) {
                if (mouse_packet_stage == 0) {
                    if ((scan_code & 0x08) != 0) {
                        mouse_packet[0] = scan_code;
                        mouse_packet_stage = 1;
                    }
                } else {
                    mouse_packet[mouse_packet_stage++] = scan_code;
                    if (mouse_packet_stage == 3) {
                        mouse_packet_stage = 0;
                        handle_mouse_packet();
                        process_pending_desktop_action();
                    }
                }
            } else if (scan_code == 0xE0) {
                keyboard_extended = true;
            } else {
                const bool extended = keyboard_extended;
                keyboard_extended = false;
                if (create_dialog_open) {
                    handle_create_dialog_key(scan_code, extended);
                } else if (extended && (scan_code == 0x5B || scan_code == 0x5C)) {
                    restore_mouse_cursor();
                    start_menu_open = !start_menu_open;
                    refresh_start_menu();
                    draw_mouse_cursor();
                } else if (!extended && scan_code == 0x01 &&
                           context_menu_open) {
                    close_context_menu();
                } else if (extended && start_menu_open &&
                           (scan_code == 0x48 || scan_code == 0x50)) {
                    if (scan_code == 0x48) {
                        menu_selection = menu_selection == 0 ? 6 : menu_selection - 1;
                    } else {
                        menu_selection = menu_selection == 6 ? 0 : menu_selection + 1;
                    }
                    restore_mouse_cursor();
                    refresh_start_menu_actions();
                    draw_mouse_cursor();
                } else if (!extended && start_menu_open && scan_code == 0x1C) {
                    if (menu_selection < 5) {
                        pending_zex_program = menu_selection;
                        pending_start_menu = false;
                        process_pending_desktop_action();
                    } else if (menu_selection == 5) {
                        restart_system();
                    } else {
                        shutdown_system();
                    }
                } else if (scan_code == 0x01 && start_menu_open) {
                    restore_mouse_cursor();
                    start_menu_open = false;
                    refresh_start_menu();
                    draw_mouse_cursor();
                }
            }
        }
        __asm__ volatile("pause");
    }
}
