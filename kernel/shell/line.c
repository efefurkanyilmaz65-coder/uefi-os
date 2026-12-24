/*
 * line.c — Klavye olaylarından UTF-8 giriş satırı ve komut geçmişi.
 * Tampondaki konumlar bayt, konsoldaki konumlar karakter cinsindendir.
 */
#include "line.h"
#include "arch.h"
#include "console.h"
#include "fbcon.h"
#include "keyboard.h"
#include "string.h"

#define HISTORY_CAPACITY 16
#define PROMPT "> "

struct line_buffer {
    char text[LINE_CAPACITY];
    size_t length;
    size_t cursor;
    size_t cells;
};

static struct line_buffer history[HISTORY_CAPACITY];
static size_t history_next;
static size_t history_count;

static bool continuation(char byte)
{
    return ((uint8_t)byte & 0xC0) == 0x80;
}

static size_t cell_count(const char *text, size_t length)
{
    size_t count = 0;
    for (size_t i = 0; i < length; i++)
        if (!continuation(text[i]))
            count++;
    return count;
}

static void backtrack(size_t cells)
{
    for (size_t i = 0; i < cells; i++)
        console_putc('\b');
}

/* Değişen kısmı yaz, boşalan hücreleri temizle ve düzenleme konumuna dön. */
static void redraw_suffix(const struct line_buffer *line, size_t start, size_t erase)
{
    console_write(line->text + start, line->length - start);
    for (size_t i = 0; i < erase; i++)
        console_putc(' ');
    backtrack(erase + cell_count(line->text + line->cursor, line->length - line->cursor));
}

static void move_left(struct line_buffer *line)
{
    if (line->cursor == 0)
        return;
    do {
        line->cursor--;
    } while (continuation(line->text[line->cursor]));
    console_putc('\b');
}

static void move_right(struct line_buffer *line)
{
    if (line->cursor == line->length)
        return;
    size_t start = line->cursor++;
    while (continuation(line->text[line->cursor]))
        line->cursor++;
    console_write(line->text + start, line->cursor - start);
}

static void insert_char(struct line_buffer *line, const char *text, size_t max_cells)
{
    size_t bytes = strlen(text);
    if (line->cells == max_cells || bytes >= sizeof(line->text) - line->length)
        return;

    size_t start = line->cursor;
    memmove(line->text + start + bytes, line->text + start, line->length - start + 1);
    memcpy(line->text + start, text, bytes);
    line->length += bytes;
    line->cursor += bytes;
    line->cells++;
    redraw_suffix(line, start, 0);
}

static void erase_char(struct line_buffer *line)
{
    if (line->cursor == 0)
        return;

    size_t end = line->cursor;
    move_left(line);
    memmove(line->text + line->cursor, line->text + end, line->length - end + 1);
    line->length -= end - line->cursor;
    line->cells--;
    redraw_suffix(line, line->cursor, 1);
}

static void recall_line(struct line_buffer *line, const struct line_buffer *saved)
{
    size_t erase = line->cells > saved->cells ? line->cells - saved->cells : 0;
    backtrack(cell_count(line->text, line->cursor));
    *line = *saved;
    redraw_suffix(line, 0, erase);
}

char *line_read(void)
{
    static struct line_buffer line;
    struct line_buffer draft;
    size_t history_offset = 0;
    line = (struct line_buffer){0};

    size_t cols = fbcon_cols();
    if (cols == 0)
        cols = 80;  /* Ekran yoksa seri konsol için varsayılan genişlik. */
    if (cols > sizeof(PROMPT)) {
        console_write(PROMPT, sizeof(PROMPT) - 1);
        cols -= sizeof(PROMPT) - 1;
    }
    /* '\b' fiziksel satır sınırını geçmez. Son sütunu boş bırak. */
    size_t max_cells = cols > 1 ? cols - 1 : 1;

    fbcon_cursor_show();
    for (;;) {
        keyboard_poll();
        struct key_event ev;
        while (keyboard_read_event(&ev)) {
            switch (ev.code) {
            case KEY_CHAR:
                insert_char(&line, ev.text, max_cells);
                break;
            case KEY_BACKSPACE:
                erase_char(&line);
                break;
            case KEY_LEFT:
                move_left(&line);
                break;
            case KEY_RIGHT:
                move_right(&line);
                break;
            case KEY_UP:
                if (history_offset < history_count) {
                    if (history_offset == 0)
                        draft = line;
                    history_offset++;
                    recall_line(&line, &history[(history_next + HISTORY_CAPACITY - history_offset)
                                                % HISTORY_CAPACITY]);
                }
                break;
            case KEY_DOWN:
                if (history_offset > 0) {
                    history_offset--;
                    size_t index = (history_next + HISTORY_CAPACITY - history_offset)
                                   % HISTORY_CAPACITY;
                    recall_line(&line, history_offset ? &history[index] : &draft);
                }
                break;
            case KEY_ENTER:
                fbcon_cursor_hide();
                console_putc('\n');
                if (line.length > 0) {
                    history[history_next] = line;
                    history[history_next].cursor = line.length;
                    history_next = (history_next + 1) % HISTORY_CAPACITY;
                    if (history_count < HISTORY_CAPACITY)
                        history_count++;
                }
                return line.text;
            default:
                break;
            }
        }
        arch_wait_for_interrupt();
    }
}
