#define _DEFAULT_SOURCE
#define _BSD_SOURCE
#define _GNU_SOURCE

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define KILO_VERSION "0.0.1"
#define KILO_TAB_STOP 8
#define KILO_QUIT_TIMES 3

#define ABUF_INIT {NULL, 0}
#define CTRL_KEY(k) ((k) & 0x1f)

#define HL_HIGHLIGHT_NUMBERS (1<<0)
#define HL_HIGHLIGHT_STRINGS (1<<1)

enum EDITOR_key {
	BACKSPACE = 127,
	ARROW_LEFT = 1000,
	ARROW_RIGHT,
	ARROW_UP,
	ARROW_DOWN,
	DEL_KEY,
	HOME_KEY,
	END_KEY,
	PAGE_UP,
	PAGE_DOWN
};

enum EDITOR_highlight {
	HIGHLIGHT_NORMAL = 0,
	HIGHLIGHT_COMMENT,
	HIGHLIGHT_MULTILINE_COMMENT,
	HIGHLIGHT_KEYWORD1,
	HIGHLIGHT_KEYWORD2,
	HIGHLIGHT_STRING,
	HIGHLIGHT_NUMBER,
	HIGHLIGHT_MATCH
};

typedef struct EDITOR_row {
	int index;
	int size;
	int render_size;
	char *chars;
	char *render;
	unsigned char *highlight;
	int highlight_open_comment;
} EDITOR_row;

struct EDITOR_syntax {
	char *filetype;
	char **filematch;
	char **keywords;
	char *singleline_comment_start;
	char *multiline_comment_start;
	char *multiline_comment_end;
	int flags;
};

char *C_HL_extensions[] = {".c", ".h", ".cpp", NULL};
char *C_HL_keywords[] = {
	"switch", "if", "while", "for", "break", "continue", "return", "else",
	"struct", "union", "typedef", "static", "enum", "class", "case",
	
	"int|", "long|", "double|", "float|", "char|", "unsigned|", "signed|",
	"void|", NULL
};

struct EDITOR_syntax HLDB[] = {
	{
		"c",
		C_HL_extensions,
		C_HL_keywords,
		"//", "/*", "*/",
		HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS
	},
};

#define HLDB_ENTRIES (sizeof(HLDB) / sizeof(HLDB[0]))

struct ABUF {
	char *buffer;
	int length;
};

struct EDITOR_config {
	int cursor_x, cursor_y;
	int render_x;
	int row_offset;
	int col_offset;
	int screen_rows;
	int screen_cols;
	int num_rows;
	EDITOR_row *row;
	int dirty;
	char *filename;
	char status_message[80];
	time_t status_message_time;
	struct EDITOR_syntax *syntax;
	struct termios orig_termios;
};

void TERMINAL_enable_raw_mode(void);
void TERMINAL_disable_raw_mode(void);
void TERMINAL_die(const char *s);
int TERMINAL_get_window_size(int *rows, int * cols);
int TERMINAL_get_cursor_position(int *rows, int *cols);

void EDITOR_init(void);
void EDITOR_process_key_press(void);
void EDITOR_move_cursor(int key);

void EDITOR_open(char *filename);
void EDITOR_save();

void EDITOR_find(void);
void EDITOR_find_callback(char *query, int key);

void EDITOR_refresh_screen(void);
void EDITOR_draw_rows(struct ABUF *ab);
void EDITOR_draw_status_bar(struct ABUF *ab);
void EDITOR_draw_message_bar(struct ABUF *ab);
void EDITOR_scroll(void);
void EDITOR_set_status_message(const char *format, ...);

void EDITOR_update_row(EDITOR_row *row);
void EDITOR_insert_row(int at, char *string, size_t length);
void EDITOR_row_insert_char(EDITOR_row *row, int at, int c);
void EDITOR_row_del_char(EDITOR_row *row, int at);
void EDITOR_free_row(EDITOR_row *row);
void EDITOR_del_row(int at);
void EDITOR_row_append_string(EDITOR_row *row, char *string, size_t length);

void EDITOR_insert_char(int c);
void EDITOR_insert_new_line(void);
void EDITOR_del_char(void);

void EDITOR_update_syntax(EDITOR_row *row);
void EDITOR_select_syntax_highlight(void);

void ABUF_append(struct ABUF *ab, const char *s, int length);
void ABUF_free(struct ABUF *ab);

int EDITOR_read_key(void);
int EDITOR_row_cursor_x_to_render_x(EDITOR_row *row, int cursor_x);
int EDITOR_row_render_x_to_cursor_x(EDITOR_row *row, int render_x);

int EDITOR_syntax_to_color(int highlight);
int is_separator(int c);

char *EDITOR_rows_to_string(int *buffer_length);
char *EDITOR_prompt(char *prompt, void (*callback)(char *, int));

struct EDITOR_config E;

int main(int argc, char *argv[])
{
	TERMINAL_enable_raw_mode();
	EDITOR_init();
	if (argc >= 2) {
		EDITOR_open(argv[1]);
	}

	EDITOR_set_status_message("Ctrl-S: Save | Ctrl-F: Find | Ctrl-Q: Quit");

	while (1) {
		EDITOR_refresh_screen();
		EDITOR_process_key_press();
	}

	return 0;
} /* main */

void EDITOR_init(void)
{
	E.cursor_x = 0;
	E.cursor_y = 0;
	E.render_x = 0;
	E.row_offset = 0;
	E.col_offset = 0;
	E.num_rows = 0;
	E.row = NULL;
	E.dirty = 0;
	E.filename = NULL;
	E.status_message[0] = '\0';
	E.status_message_time = 0;
	E.syntax = NULL;

	if (TERMINAL_get_window_size(&E.screen_rows, &E.screen_cols) == -1) {
		TERMINAL_die("TERMINAL_get_window_size");
	}
	E.screen_rows -= 2;
} /* EDITOR_init() */

void TERMINAL_enable_raw_mode(void)
{
	struct termios raw;

	if (tcgetattr(STDIN_FILENO, &E.orig_termios) == -1) {
		TERMINAL_die("tcsetattr");
	}
	atexit(TERMINAL_disable_raw_mode);

	raw = E.orig_termios;
	raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
	raw.c_oflag &= ~(OPOST);
	raw.c_cflag |= ~(CS8);
	raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
	raw.c_cc[VMIN] = 0;
	raw.c_cc[VTIME] = 1;

	if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1) {
		TERMINAL_die("tcsetattr");
	}

} /* TERMINAL_enable_raw_mode */

void TERMINAL_disable_raw_mode(void)
{
	if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &E.orig_termios) == -1) {
		TERMINAL_die("tcsetattr");
	}
} /* TERMINAL_disable_raw_mode */

void TERMINAL_die(const char *s)
{
	write(STDOUT_FILENO, "\x1b[2J", 4);
	write(STDOUT_FILENO, "\x1b[H", 3);

	perror(s);
	exit(1);
} /* TERMINAL_die */

int TERMINAL_get_window_size(int *rows, int *cols)
{
	struct winsize ws;

	if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1 || ws.ws_col == 0) {
		if (write(STDOUT_FILENO, "\x1b[999C\x1b[999B", 12) != 12) {
			return -1;
		}
		return TERMINAL_get_cursor_position(rows, cols);
	} else {
		*cols = ws.ws_col;
		*rows = ws.ws_row;
		return 0;
	}
}

int TERMINAL_get_cursor_position(int *rows, int *cols)
{
	char buf[32];
	unsigned int i = 0;

	if (write(STDOUT_FILENO, "\x1b[6n", 4) != 4) {
		return -1;
	}

	while (i < sizeof(buf) - 1) {
		if (read(STDIN_FILENO, &buf[i], 1) != 1) {
			break;
		}
		if (buf[i] == 'R') {
			break;
		}
		i++;
	}
	buf[i] = '\0';

	if (buf[0] != '\x1b' || buf[1] != '[') {
		return -1;
	}
	if (sscanf(&buf[2], "%d;%d", rows, cols) != 2) {
		return -1;
	}

	return 0;
} /* TERMINAL_get_cursor_position */

void EDITOR_process_key_press(void)
{
	static int quit_times = KILO_QUIT_TIMES;
	int c, times;

	c = EDITOR_read_key();

	switch (c) {
		case '\r':
			EDITOR_insert_new_line();
			break;

		case CTRL_KEY('q'):
			if (E.dirty && quit_times > 0) {
				EDITOR_set_status_message("WARNING! Unsaved changes. "
						"Ctrl-Q %d more times to quit.", quit_times);
				quit_times--;
				return;
			}
			write(STDOUT_FILENO, "\x1b[2J", 4);
			write(STDOUT_FILENO, "\x1b[H", 3);
			exit(0);
			break;

		case CTRL_KEY('s'):
			EDITOR_save();
			break;

		case HOME_KEY:
			E.cursor_x = 0;
			break;

		case END_KEY:
			if (E.cursor_y < E.num_rows) {
				E.cursor_x = E.row[E.cursor_y].size;
			}
			break;

		case CTRL_KEY('f'):
			EDITOR_find();
			break;

		case BACKSPACE:
		case CTRL_KEY('h'):
		case DEL_KEY:
			if (c == DEL_KEY) {
				EDITOR_move_cursor(ARROW_RIGHT);
			}
			EDITOR_del_char();
			break;

		case PAGE_UP:
		case PAGE_DOWN:
			if (c == PAGE_UP) {
				E.cursor_y = E.row_offset;
			} else if (c == PAGE_DOWN) {
				E.cursor_y = E.row_offset + E.screen_rows - 1;
				if (E.cursor_y > E.num_rows) {
					E.cursor_y = E.num_rows;
				}
			}

			times = E.screen_rows;
			while (times--) {
				EDITOR_move_cursor(c == PAGE_UP ? ARROW_UP : ARROW_DOWN);
			}
			break;

		case ARROW_UP:
		case ARROW_DOWN:
		case ARROW_LEFT:
		case ARROW_RIGHT:
			EDITOR_move_cursor(c);
			break;

		case CTRL_KEY('l'):
		case '\x1b':
			break;

		default:
			EDITOR_insert_char(c);
			break;
	}

	quit_times = KILO_QUIT_TIMES;
} /* EDITOR_process_key_press */

void EDITOR_move_cursor(int key)
{
	int row_length;
	EDITOR_row *row = (E.cursor_y >= E.num_rows) ? NULL : &E.row[E.cursor_y];

	switch (key) {
		case ARROW_LEFT:
			if (E.cursor_x != 0) {
				E.cursor_x--;
			} else if (E.cursor_y > 0) {
				E.cursor_y--;
				E.cursor_x = E.row[E.cursor_y].size;
			}
			break;
		case ARROW_RIGHT:
			if (row && E.cursor_x < row->size) {
			E.cursor_x++;
			} else if (row && E.cursor_x == row->size) {
				E.cursor_y++;
				E.cursor_x = 0;
			}
			break;
		case ARROW_UP:
			if (E.cursor_y != 0) {
				E.cursor_y--;
			}
			break;
		case ARROW_DOWN: 
			if (E.cursor_y < E.num_rows - 1) {
				E.cursor_y++;
			}
			break;
	}

	row = (E.cursor_y >= E.num_rows) ? NULL : &E.row[E.cursor_y];
	row_length = row ? row->size : 0;
	if (E.cursor_x > row_length) {
		E.cursor_x = row_length;
	}
} /* EDITOR_move_cursor */

char *EDITOR_prompt(char* prompt, void (*callback)(char *, int))
{
	int c;
	size_t buffer_size = 128;
	size_t buffer_length = 0;
	char *buffer = malloc(buffer_size);

	buffer[0] = '\0';

	while (1) {
		EDITOR_set_status_message(prompt, buffer);
		EDITOR_refresh_screen();

		c = EDITOR_read_key();
		if (c == DEL_KEY || c == CTRL_KEY('h') || c == BACKSPACE) {
			if (buffer_length != 0) {
				buffer[--buffer_length] = '\0';
			}
		} else if (c == '\x1b') {
			EDITOR_set_status_message("");
			if (callback) {
				callback(buffer, c);
			}
			free(buffer);
			return NULL;
		} else if (c == '\r') {
			if (buffer_length != 0) {
				EDITOR_set_status_message("");
				if (callback) {
					callback(buffer, c);
				}
				return buffer;
			}
		} else if (!iscntrl(c) && c < 128) {
			if (buffer_length == buffer_size - 1) {
				buffer_size *= 2;
				buffer = realloc(buffer, buffer_size);
			}
			buffer[buffer_length++] = c;
			buffer[buffer_length] = '\0';
		}
		if (callback) {
			callback(buffer, c);
		}
	}
} /* EDITOR_prompt */

void EDITOR_open(char *filename) 
{
	char *line = NULL;
	size_t line_cap = 0;
	ssize_t line_length;
	FILE *fp = NULL;

	free(E.filename);
	E.filename = strdup(filename);

	EDITOR_select_syntax_highlight();

	fp = fopen(filename, "r");
	if (!fp) {
		TERMINAL_die("fopen");
	}

	while ((line_length = getline(&line, &line_cap, fp)) != -1) {
		while (line_length > 0 && (line[line_length - 1] == '\n' ||
								   line[line_length - 1] == '\r')) {
			line_length--;
		}
		EDITOR_insert_row(E.num_rows, line, line_length);
	}
	free(line);
	fclose(fp);
	E.dirty = 0;
} /* EDITOR_open */

void EDITOR_save(void)
{
	int length, fd;
	char *buffer;

	if (E.filename == NULL) {
		E.filename = EDITOR_prompt("Save as: %s (ESC to cancel)", NULL);
		if (E.filename == NULL) {
			EDITOR_set_status_message("Save aborted");
			return;
		}
	}
	
	EDITOR_select_syntax_highlight();

	buffer = EDITOR_rows_to_string(&length);

	fd = open(E.filename, O_RDWR | O_CREAT, 0644);
	if (fd != -1) {
		if (ftruncate(fd, length) != -1) {
			if (write(fd, buffer, length) == length) {
				close(fd);
				free(buffer);
				E.dirty = 0;
				EDITOR_set_status_message("%dBi written to disk", length);
				return;
			}
		}
		close(fd);
	}

	free(buffer);
	EDITOR_set_status_message("I/O error: %s", strerror(errno));
} /* EDITOR_save */

void EDITOR_find(void)
{
	int saved_cursor_x = E.cursor_x;
	int saved_cursor_y = E.cursor_y;
	int saved_col_offset = E.col_offset;
	int saved_row_offset = E.row_offset;

	char *query = EDITOR_prompt("Search: %s (ESC/Arrows/Enter)",
			EDITOR_find_callback);

	if (query) {
		free(query);
	} else {
		E.cursor_x = saved_cursor_x;
		E.cursor_y = saved_cursor_y;
		E.col_offset = saved_col_offset;
		E.row_offset = saved_row_offset;
	}
} /* EDITOR_find */

void EDITOR_find_callback(char *query, int key)
{
	static int last_match = -1;
	static int direction = 1;

	static int saved_highlight_line;
	static char *saved_highlight = NULL;

	int current, i;
	char *match = NULL;
	EDITOR_row *row = NULL;

	if (saved_highlight) {
		memcpy(E.row[saved_highlight_line].highlight, saved_highlight,
				E.row[saved_highlight_line].render_size);
		free(saved_highlight);
		saved_highlight = NULL;
	}

	if (key == '\r' || key == '\x1b') {
		last_match = -1;
		direction = 1;
		return;
	} else if (key == ARROW_RIGHT || key == ARROW_DOWN) {
		direction = 1;
	} else if (key == ARROW_LEFT || key == ARROW_UP) {
		direction = -1;
	} else {
		last_match = -1;
		direction = 1;
	}

	if (last_match == -1) {
		direction = 1;
	}
	current = last_match;
	for (i = 0; i < E.num_rows; i++) {
		current += direction;
		if (current == -1) {
			current = E.num_rows - 1;
		} else if (current == E.num_rows) {
			current = 0;
		}

		row = &E.row[current];
		match = strstr(row->render, query);
		if (match) {
			last_match = current;
			E.cursor_y = current;
			E.cursor_x = 
				EDITOR_row_render_x_to_cursor_x(row, match - row->render);
			E.row_offset = E.num_rows;

			saved_highlight_line = current;
			saved_highlight = malloc(row->render_size);
			memcpy(saved_highlight, row->highlight, row->render_size);
			memset(&row->highlight[match - row->render], HIGHLIGHT_MATCH,
					strlen(query));
			break;
		}
	}
} /* EDITOR_find_callback */

void EDITOR_refresh_screen(void)
{
	char buf[32];
	struct ABUF ab = ABUF_INIT;

	EDITOR_scroll();

	ABUF_append(&ab, "\x1b[?25l", 6);
	ABUF_append(&ab, "\x1b[H", 3);

	EDITOR_draw_rows(&ab);
	EDITOR_draw_status_bar(&ab);
	EDITOR_draw_message_bar(&ab);

	snprintf(buf, sizeof(buf), "\x1b[%d;%dH", 
			(E.cursor_y - E.row_offset) + 1, 
			(E.render_x - E.col_offset) + 1);
	ABUF_append(&ab, buf, strlen(buf));

	ABUF_append(&ab, "\x1b[?25h", 6);

	write(STDOUT_FILENO, ab.buffer, ab.length);
	ABUF_free(&ab);
}/* EDITOR_refresh_screen */

void EDITOR_draw_rows(struct ABUF *ab)
{
	int y, welcome_length, length, padding, file_row, j, color, current_color,
		color_length;
	char welcome [80], buffer[16], sym;
	char *chars = NULL;
	unsigned char *highlight = NULL;

	for (y = 0; y < E.screen_rows; y++) {
		file_row = y + E.row_offset;
		if (file_row >= E.num_rows) {
			if (E.num_rows == 0 && y == E.screen_rows / 3) {
				welcome_length = snprintf(welcome, sizeof(welcome),
						"Kilo editor -- version %s", KILO_VERSION);
				if (welcome_length > E.screen_cols) {
					welcome_length = E.screen_cols;
				}
				padding = (E.screen_cols - welcome_length) / 2;
				if (padding) {
					ABUF_append(ab, "~", 1);
					padding--;
				}
				while (padding--) {
					ABUF_append(ab, " ", 1);
				}
				ABUF_append(ab, welcome, welcome_length);
			} else {
				ABUF_append(ab, "~", 1);
			}
		} else {
			length = E.row[file_row].render_size - E.col_offset;
			if (length < 0) {
				length = 0;
			}
			if (length > E.screen_cols) {
				length = E.screen_cols;
			}
			chars = &E.row[file_row].render[E.col_offset];
			highlight = &E.row[file_row].highlight[E.col_offset];
			current_color = -1;
			for (j = 0; j < length; j++) {
				if (iscntrl(chars[j])) {
					sym = (chars[j] <= 26) ? '@' + chars[j] : '?';
					ABUF_append(ab, "\x1b[7m", 4);
					ABUF_append(ab, &sym, 1);
					ABUF_append(ab, "\x1b[m", 3);
					if (current_color != -1) {
						color_length = snprintf(buffer, sizeof(buffer),
								"\x1b[%dm", current_color);
						ABUF_append(ab, buffer, color_length);
					}
				} else if (highlight[j] == HIGHLIGHT_NORMAL) {
					if (current_color != -1) {
						ABUF_append(ab, "\x1b[39m", 5);
						current_color = -1;
					}
					ABUF_append(ab, &chars[j], 1);
				} else {
					color = EDITOR_syntax_to_color(highlight[j]);
					if (color != current_color) {
						current_color = color;
						color_length = snprintf(buffer, sizeof(buffer),
								"\x1b[%dm", color);
						ABUF_append(ab, buffer, color_length);
					}
					ABUF_append(ab, &chars[j], 1);
				}
			}
			ABUF_append(ab, "\x1b[39m", 5);
		}

		ABUF_append(ab, "\x1b[K", 3);
		ABUF_append(ab, "\r\n", 2);
	}
} /* EDITOR_draw_rows */

void EDITOR_draw_status_bar(struct ABUF *ab)
{
	int length, render_length;
	char status[80], render_status[80];

	ABUF_append(ab, "\x1b[7m", 4);
	length = snprintf(status, sizeof(status), "%.20s - %d lines %s",
			E.filename ? E.filename : "[No Name]", E.num_rows,
			E.dirty ? "(modified)" : "");
	render_length = snprintf(render_status, sizeof(render_status), "%s | %d/%d",
			E.syntax ? E.syntax->filetype : "no ft",
		   	E.cursor_y + 1, E.num_rows);
	if (length > E.screen_cols) {
		length = E.screen_cols;
	}
	ABUF_append(ab, status, length);
	while (length < E.screen_cols) {
		if (E.screen_cols - length == render_length) {
			ABUF_append(ab, render_status, render_length);
			break;
		} else {
			ABUF_append(ab, " ", 1);
			length++;
		}
	}
	ABUF_append(ab, "\x1b[m", 3);
	ABUF_append(ab, "\r\n", 2);
} /* EDITOR_draw_status_bar */

void EDITOR_draw_message_bar(struct ABUF *ab)
{
	int message_length = strlen(E.status_message);
	ABUF_append(ab, "\x1b[K", 3);
	if (message_length > E.screen_cols) {
		message_length = E.screen_cols;
	}
	if (message_length && time(NULL) - E.status_message_time < 5) {
		ABUF_append(ab, E.status_message, message_length);
	}

} /* EDITOR_draw_message_bar */

void EDITOR_row_insert_char(EDITOR_row *row, int at, int c)
{
	if (at < 0 || at > row->size) {
		at = row->size;
	}
	row->chars = realloc(row->chars, row->size + 2);
	memmove(&row->chars[at + 1], &row->chars[at], row->size - at + 1);
	row->size++;
	row->chars[at] = c;
	EDITOR_update_row(row);
	E.dirty++;
} /* EDITOR_row_insert_char */

void EDITOR_row_del_char(EDITOR_row *row, int at)
{
	if (at < 0 || at >= row->size) {
		return;
	}
	memmove(&row->chars[at], &row->chars[at+1], row->size -at);
	row->size--;
	EDITOR_update_row(row);
	E.dirty++;
} /* EDITOR_row_del_char */

void EDITOR_free_row(EDITOR_row *row)
{
	free(row->render);
	free(row->chars);
	free(row->highlight);
} /* EDITOR_free_row */

void EDITOR_del_row(int at)
{
	int j;

	if (at < 0 || at >= E.num_rows) {
		return;
	}
	EDITOR_free_row(&E.row[at]);
	memmove(&E.row[at], &E.row[at + 1],
			sizeof(EDITOR_row) * (E.num_rows - at - 1));
	for (j = at; j < E.num_rows - 1; j++) {
		E.row[j].index--;
	}
	E.num_rows--;
	E.dirty++;
} /* EDITOR_del_row */

void EDITOR_row_append_string(EDITOR_row *row, char *string, size_t length)
{
	row->chars = realloc(row->chars, row->size + length + 1);
	memcpy(&row->chars[row->size], string, length);
	row->size += length;
	row->chars[row->size] = '\0';
	EDITOR_update_row(row);
	E.dirty++;
} /* EDITOR_row_append_string */

char *EDITOR_rows_to_string(int *buffer_length)
{
	int total_length, j;
	char *buffer, *p;

	total_length = 0;
	for(j = 0; j < E.num_rows; j++) {
		total_length += E.row[j].size + 1;
	}
	*buffer_length = total_length;

	buffer = malloc(total_length);
	p = buffer;
	for (j = 0; j < E.num_rows; j++) {
		memcpy(p, E.row[j].chars, E.row[j].size);
		p += E.row[j].size;
		*p = '\n';
		p++;
	}

	return buffer;
} /* EDITOR_rows_to_string */

void EDITOR_insert_char(int c)
{
	if (E.cursor_y == E.num_rows) {
		EDITOR_insert_row(E.num_rows, "", 0);
	}
	EDITOR_row_insert_char(&E.row[E.cursor_y], E.cursor_x, c);
	E.cursor_x++;
} /* EDITOR_insert_char */

void EDITOR_insert_new_line(void)
{
	EDITOR_row *row = NULL;
		
	if (E.cursor_x == 0) {
		EDITOR_insert_row(E.cursor_y, "", 0);
	} else {
		row = &E.row[E.cursor_y];
		EDITOR_insert_row(E.cursor_y + 1, &row->chars[E.cursor_x],
				row->size - E.cursor_x);
		row = &E.row[E.cursor_y];
		row->size = E.cursor_x;
		row->chars[row->size] = '\0';
		EDITOR_update_row(row);
	}
	E.cursor_y++;
	E.cursor_x = 0;
} /* EDITOR_insert_new_line */

void EDITOR_del_char(void)
{
	EDITOR_row *row = NULL;

	if (E.cursor_y == E.num_rows) {
		return;
	}
	if (E.cursor_x == 0 && E.cursor_y == 0) {
		return;
	}
	row = &E.row[E.cursor_y];
	if (E.cursor_x > 0) {
		EDITOR_row_del_char(row, E.cursor_x - 1);
		E.cursor_x--;
	} else {
		E.cursor_x = E.row[E.cursor_y - 1].size;
		EDITOR_row_append_string(&E.row[E.cursor_y - 1], row->chars, row->size);
		EDITOR_del_row(E.cursor_y);
		E.cursor_y--;
	}
} /* EDITOR_del_char */

void EDITOR_insert_row(int at, char *string, size_t length)
{
	int j;

	if (at < 0 || at > E.num_rows) {
		return;
	}

	E.row = realloc(E.row, sizeof(EDITOR_row) * (E.num_rows + 1));
	memmove(&E.row[at + 1], &E.row[at], sizeof(EDITOR_row) * (E.num_rows - at));
	for (j = at + 1; j <= E.num_rows; j++) {
		E.row[j].index++;
	}

	E.row[at].index = at;

	E.row[at].size = length;
	E.row[at].chars = malloc(length + 1);
	memcpy(E.row[at].chars, string, length);
	E.row[at].chars[length] = '\0';

	E.row[at].render_size = 0;
	E.row[at].render = NULL;
	E.row[at].highlight = NULL;
	E.row[at].highlight_open_comment = 0;
	EDITOR_update_row(&E.row[at]);

	E.num_rows++;
	E.dirty++;
} /* EDITOR_insert_row */

void EDITOR_update_row(EDITOR_row *row)
{
	int j, index, tabs;

	tabs = 0;
	for (j = 0; j < row->size; j++) {
		if (row->chars[j] == '\t') {
			tabs++;
		}
	}

	free(row->render);
	row->render = malloc(row->size + (tabs * (KILO_TAB_STOP - 1)) + 1);

	index = 0;
	for (j = 0; j < row->size; j++) {
		if (row->chars[j] == '\t') {
			row->render[index++] = ' ';
			while (index % KILO_TAB_STOP != 0) {
				row->render[index++] = ' ';
			}
		} else {
			row->render[index++] = row->chars[j];
		}
	}
	row->render[index] = '\0';
	row->render_size = index;

	EDITOR_update_syntax(row);
} /* EDITOR_update_row */

void EDITOR_scroll()
{
	E.render_x = 0;
	if (E.cursor_y < E.num_rows) {
		E.render_x = 
			EDITOR_row_cursor_x_to_render_x(&E.row[E.cursor_y], E.cursor_x);
	}

	if (E.cursor_y < E.row_offset) {
		E.row_offset = E.cursor_y;
	}
	if (E.cursor_y >= E.row_offset + E.screen_rows) {
		E.row_offset = E.cursor_y - E.screen_rows + 1;
	}
	if (E.render_x < E.col_offset) {
		E.col_offset = E.render_x;
	}
	if (E.render_x >= E.col_offset + E.screen_cols) {
		E.col_offset = E.render_x - E.screen_cols + 1;
	}
}

void EDITOR_set_status_message(const char *format, ...)
{
	va_list ap;
	va_start(ap, format);
	vsnprintf(E.status_message, sizeof(E.status_message), format, ap);
	va_end(ap);
	E.status_message_time = time(NULL);
} /* EDITOR_set_status_message */

int EDITOR_read_key(void)
{
	int nread;
	char c, seq[3];

	while ((nread = read(STDIN_FILENO, &c, 1)) != 1) {
		if (nread == -1 && errno != EAGAIN) {
			TERMINAL_die("read");
		}
	}

	if (c == '\x1b') {
		if (read(STDIN_FILENO, &seq[0], 1) != 1) {
			return '\x1b';
		}
		if (read(STDIN_FILENO, &seq[1], 1) != 1) {
			return '\x1b';
		}

		if (seq[0] == '[') {
			if (seq[1] >= '0' && seq[1] <= '9') {
				if (read(STDIN_FILENO, &seq[2], 1) != 1) {
					return '\x1b';
				}
				if (seq[2] == '~') {
					switch (seq[1]) {
						case '1': return HOME_KEY;
						case '3': return DEL_KEY;
						case '4': return END_KEY;
						case '5': return PAGE_UP;
						case '6': return PAGE_DOWN;
						case '7': return HOME_KEY;
						case '8': return END_KEY;
					}
				}
			} else {
				switch (seq[1]) {
					case 'A': return ARROW_UP;
					case 'B': return ARROW_DOWN;
					case 'C': return ARROW_RIGHT;
					case 'D': return ARROW_LEFT;
					case 'H': return HOME_KEY;
					case 'F': return END_KEY;
				}
			}
		} else if (seq[0] == 'O') {
			switch (seq[1]) {
				case 'H': return HOME_KEY;
				case 'F': return END_KEY;
			}
		}

		return '\x1b';
	} else {
		return c;
	}
} /* EDITOR_read_key */

int EDITOR_row_cursor_x_to_render_x(EDITOR_row *row, int cursor_x)
{
	int render_x = 0;
	int j;
	for (j = 0; j < cursor_x; j++) {
		if (row->chars[j] == '\t') {
			render_x += (KILO_TAB_STOP - 1) - (render_x % KILO_TAB_STOP);
		}
		render_x++;
	}
	return render_x;
} /* EDITOR_row_cursor_x_to_render_x */

int EDITOR_row_render_x_to_cursor_x(EDITOR_row *row, int render_x)
{
	int current_render_x = 0;
	int cursor_x;
	for (cursor_x = 0; cursor_x < row->size; cursor_x++) {
		if (row->chars[cursor_x] == '\t') {
			current_render_x += 
				(KILO_TAB_STOP - 1) - (current_render_x % KILO_TAB_STOP);
		}
		current_render_x++;

		if (current_render_x > render_x) {
			return cursor_x;
		}
	}
	return cursor_x;

} /* EDITOR_row_render_x_to_cursor_x */

void EDITOR_update_syntax(EDITOR_row *row)
{
	int i, j;
	int prev_separator, in_string, in_comment, changed;
	int singleline_comment_start_length, multiline_comment_start_length,
		multiline_comment_end_length;
	int keyword_length, keyword2;
	char c;
	unsigned char prev_highlight;
	char *singleline_comment_start = NULL;
	char *multiline_comment_start = NULL;
	char *multiline_comment_end = NULL;
	char **keywords = NULL;

	row->highlight = realloc(row->highlight, row->render_size);
	memset(row->highlight, HIGHLIGHT_NORMAL, row->render_size);

	if (E.syntax == NULL) {
		return;
	}

	keywords = E.syntax->keywords;

	singleline_comment_start = E.syntax->singleline_comment_start;
	multiline_comment_start = E.syntax->multiline_comment_start;
	multiline_comment_end = E.syntax->multiline_comment_end;

	singleline_comment_start_length = singleline_comment_start ?
		strlen(singleline_comment_start) : 0;
	multiline_comment_start_length = multiline_comment_start ?
		strlen(multiline_comment_start) : 0;
	multiline_comment_end_length = multiline_comment_end ?
		strlen(multiline_comment_end) : 0;

	prev_separator = 1;
	in_string = 0;
	in_comment = (row->index > 0 &&
			E.row[row->index - 1].highlight_open_comment);

	i = 0;
	while (i < row->render_size) {
		c = row->render[i];
		prev_highlight = (i > 0) ? row->highlight[i - 1] : HIGHLIGHT_NORMAL;

		if (singleline_comment_start_length && !in_string && !in_comment) {
			if (!strncmp(&row->render[i], singleline_comment_start,
						singleline_comment_start_length)) {
				memset(&row->highlight[i], HIGHLIGHT_COMMENT,
						row->render_size - i);
				break;
			}
		}

		if (multiline_comment_start_length && !in_string) {
			if (in_comment) {
				row->highlight[i] = HIGHLIGHT_MULTILINE_COMMENT;
				if(!strncmp(&row->render[i], multiline_comment_end,
							multiline_comment_end_length)) {
					memset(&row->highlight[i], HIGHLIGHT_MULTILINE_COMMENT, 
							multiline_comment_end_length);
					i += multiline_comment_end_length;
					in_comment = 0;
					prev_separator = 1;
					continue;
				} else {
					i++;
					continue;
				}
			} else if (!strncmp(&row->render[i], multiline_comment_start,
						multiline_comment_start_length)) {
				memset(&row->highlight[i], HIGHLIGHT_MULTILINE_COMMENT,
						multiline_comment_start_length);
				i += multiline_comment_start_length;
				in_comment = 1;
				continue;
			}
		}

		if (E.syntax->flags & HL_HIGHLIGHT_STRINGS) {
			if (in_string) {
				row->highlight[i] = HIGHLIGHT_STRING;
				if (c == '\\' && i + 1 < row->render_size) {
					row->highlight[i + 1] = HIGHLIGHT_STRING;
					i += 2;
					continue;
				}
				if (c == in_string) {
					in_string = 0;
				}
				i++;
				prev_separator = 1;
				continue;
			} else {
				if (c == '"' || c == '\'') {
					in_string = c;
					row->highlight[i] = HIGHLIGHT_STRING;
					i++;
					continue;
				}
			}
		}

		if (E.syntax->flags & HL_HIGHLIGHT_NUMBERS) {
			if ((isdigit(c) && 
					(prev_separator || prev_highlight == HIGHLIGHT_NUMBER)) ||
					(c == '.' && prev_highlight == HIGHLIGHT_NUMBER)) {
				row->highlight[i] = HIGHLIGHT_NUMBER;
				i++;
				prev_separator = 0;
				continue;
			}
		}

		if (prev_separator) {
			for (j = 0; keywords[j]; j++) {
				keyword_length = strlen(keywords[j]);
				keyword2 = keywords[j][keyword_length - 1] == '|';
				if (keyword2) {
					keyword_length--;
				}

				if (!strncmp(&row->render[i], keywords[j], keyword_length) &&
						is_separator(row->render[i + keyword_length])) {
					memset(&row->highlight[i], keyword2 ? HIGHLIGHT_KEYWORD2 :
							HIGHLIGHT_KEYWORD1, keyword_length);
					i += keyword_length;
					break;
				}
			}
			if (keywords[j] != NULL) {
				prev_separator = 0;
				continue;
			}
		}

		prev_separator = is_separator(c);
		i++;
	}

	changed = (row->highlight_open_comment != in_comment);
	row->highlight_open_comment = in_comment;
	if (changed && row->index + 1 < E.num_rows) {
		EDITOR_update_syntax(&E.row[row->index + 1]);
	}
} /* EDITOR_update_syntax */

int EDITOR_syntax_to_color(int highlight)
{
	switch (highlight) {
		case HIGHLIGHT_COMMENT:
		case HIGHLIGHT_MULTILINE_COMMENT: return 36;
		case HIGHLIGHT_KEYWORD1: return 33;
		case HIGHLIGHT_KEYWORD2: return 32;
		case HIGHLIGHT_STRING: return 35;
		case HIGHLIGHT_NUMBER: return 31;
		case HIGHLIGHT_MATCH: return 34;
		default: return 37;
	}
} /* EDITOR_syntax_to_color */

void EDITOR_select_syntax_highlight(void)
{
	int is_extension, file_row;
	unsigned int i, j;
	char *extension = NULL;
	struct EDITOR_syntax *syntax = NULL;

	E.syntax = NULL;
	if (E.filename == NULL) {
		return;
	}

	extension = strrchr(E.filename, '.');
	for (j = 0; j < HLDB_ENTRIES; j++) {
		syntax = &HLDB[j];
		i = 0;
		while (syntax->filematch[i]) {
			is_extension = (syntax->filematch[i][0] == '.');
			if ((is_extension && extension && !strcmp(extension,
					syntax->filematch[i])) ||
				(!is_extension && strstr(E.filename,
					 syntax->filematch[i]))) {
				E.syntax = syntax;

				for (file_row = 0; file_row < E.num_rows; file_row++) {
					EDITOR_update_syntax(&E.row[file_row]);
				}

				return;
			}
			i++;
		}
	}
} /* EDITOR_select_syntax_highlight */

int is_separator(int c)
{
	return isspace(c) || c == '\0' || strchr(",.()+-/*=~%<>[];", c) != NULL;
} /* is_separator */

void ABUF_append(struct ABUF *ab, const char *s, int length)
{
	char *new = realloc(ab->buffer, ab->length + length);

	if (new == NULL) {
		return;
	}

	memcpy(&new[ab->length], s, length);
	ab->buffer = new;
	ab->length += length;
} /* ABUF_append */

void ABUF_free(struct ABUF *ab)
{
	free(ab->buffer);
} /* ABUF_free */
