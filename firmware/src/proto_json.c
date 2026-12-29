#include "proto_json.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------- leitura

typedef struct {
    const char *p;
    const char *end;
} cursor_t;

static void skip_spaces(cursor_t *c)
{
    while (c->p < c->end && (*c->p == ' ' || *c->p == '\t' || *c->p == '\r' || *c->p == '\n')) {
        c->p++;
    }
}

static bool take(cursor_t *c, char expected)
{
    skip_spaces(c);
    if (c->p < c->end && *c->p == expected) {
        c->p++;
        return true;
    }
    return false;
}

static int hex_value(char h)
{
    if (h >= '0' && h <= '9') return h - '0';
    if (h >= 'a' && h <= 'f') return h - 'a' + 10;
    if (h >= 'A' && h <= 'F') return h - 'A' + 10;
    return -1;
}

static bool read_string(cursor_t *c, char *out, size_t size)
{
    if (!take(c, '"')) {
        return false;
    }
    size_t n = 0;
    while (c->p < c->end) {
        unsigned code = (unsigned char)*c->p++;
        if (code == '"') {
            out[n] = '\0';
            return true;
        }
        if (code < 0x20) {
            return false;
        }
        bool escaped_unicode = false;
        if (code == '\\') {
            if (c->p >= c->end) {
                return false;
            }
            char e = *c->p++;
            switch (e) {
            case '"': case '\\': case '/': code = e; break;
            case 'b': code = '\b'; break;
            case 'f': code = '\f'; break;
            case 'n': code = '\n'; break;
            case 'r': code = '\r'; break;
            case 't': code = '\t'; break;
            case 'u':
                if (c->end - c->p < 4) {
                    return false;
                }
                code = 0;
                for (int i = 0; i < 4; i++) {
                    int v = hex_value(*c->p++);
                    if (v < 0) {
                        return false;
                    }
                    code = code * 16 + v;
                }
                if (code == 0 || (code >= 0xD800 && code <= 0xDFFF)) {
                    return false;
                }
                escaped_unicode = true;
                break;
            default:
                return false;
            }
        }
        // Bytes UTF-8 crus passam direto; só \uXXXX precisa ser codificado.
        unsigned char bytes[3];
        size_t count = 1;
        if (!escaped_unicode || code < 0x80) {
            bytes[0] = code;
        } else if (code < 0x800) {
            bytes[0] = 0xC0 | (code >> 6);
            bytes[1] = 0x80 | (code & 0x3F);
            count = 2;
        } else {
            bytes[0] = 0xE0 | (code >> 12);
            bytes[1] = 0x80 | ((code >> 6) & 0x3F);
            bytes[2] = 0x80 | (code & 0x3F);
            count = 3;
        }
        if (n + count >= size) {
            return false;
        }
        memcpy(out + n, bytes, count);
        n += count;
    }
    return false;
}

static bool read_bool(cursor_t *c, bool *out)
{
    skip_spaces(c);
    size_t left = c->end - c->p;
    if (left >= 4 && memcmp(c->p, "true", 4) == 0) {
        c->p += 4;
        *out = true;
        return true;
    }
    if (left >= 5 && memcmp(c->p, "false", 5) == 0) {
        c->p += 5;
        *out = false;
        return true;
    }
    return false;
}

static bool parse_address(const char *text, uint8_t out[6])
{
    if (strlen(text) != 17) {
        return false;
    }
    for (int i = 0; i < 6; i++) {
        const char *s = text + i * 3;
        // O schema exige hexadecimal maiúsculo.
        if (s[0] >= 'a' || s[1] >= 'a' || (i < 5 && s[2] != ':')) {
            return false;
        }
        int high = hex_value(s[0]);
        int low = hex_value(s[1]);
        if (high < 0 || low < 0) {
            return false;
        }
        out[i] = high * 16 + low;
    }
    return true;
}

enum { HAS_TYPE = 1, HAS_ADDRESS = 2, HAS_ACCEPT = 4, HAS_PIN = 8 };

bool proto_parse(const char *json, size_t len, proto_command_t *command)
{
    cursor_t c = {json, json + len};
    char type[16] = "";
    char address[18] = "";
    unsigned seen = 0;

    memset(command, 0, sizeof(*command));
    if (!take(&c, '{')) {
        return false;
    }
    do {
        char key[12];
        unsigned field;
        bool ok;
        if (!read_string(&c, key, sizeof(key)) || !take(&c, ':')) {
            return false;
        }
        if (strcmp(key, "type") == 0) {
            field = HAS_TYPE;
            ok = read_string(&c, type, sizeof(type));
        } else if (strcmp(key, "address") == 0) {
            field = HAS_ADDRESS;
            ok = read_string(&c, address, sizeof(address));
        } else if (strcmp(key, "accept") == 0) {
            field = HAS_ACCEPT;
            ok = read_bool(&c, &command->accept);
        } else if (strcmp(key, "pin") == 0) {
            field = HAS_PIN;
            ok = read_string(&c, command->pin, sizeof(command->pin)) && command->pin[0];
        } else {
            return false;
        }
        if (!ok || (seen & field)) {
            return false;
        }
        seen |= field;
    } while (take(&c, ','));

    if (!take(&c, '}')) {
        return false;
    }
    skip_spaces(&c);
    if (c.p != c.end || !(seen & HAS_TYPE)) {
        return false;
    }

    if (strcmp(type, "connect") == 0) {
        command->type = PROTO_CONNECT;
        return seen == (HAS_TYPE | HAS_ADDRESS) && parse_address(address, command->address);
    }
    if (strcmp(type, "pair_reply") == 0) {
        command->type = PROTO_PAIR_REPLY;
        return (seen & ~HAS_PIN) == (HAS_TYPE | HAS_ACCEPT);
    }
    if (strcmp(type, "scan") == 0) {
        command->type = PROTO_SCAN;
    } else if (strcmp(type, "disconnect") == 0) {
        command->type = PROTO_DISCONNECT;
    } else if (strcmp(type, "forget") == 0) {
        command->type = PROTO_FORGET;
    } else if (strcmp(type, "get_state") == 0) {
        command->type = PROTO_GET_STATE;
    } else {
        return false;
    }
    return seen == HAS_TYPE;
}

// ---------------------------------------------------------------- escrita

typedef struct {
    char *out;
    size_t len;
} writer_t;

static void put(writer_t *w, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    int n = vsnprintf(w->out + w->len, PROTO_JSON_MAX - w->len, format, args);
    va_end(args);
    if (n > 0) {
        w->len += n;
        if (w->len >= PROTO_JSON_MAX) {
            w->len = PROTO_JSON_MAX - 1;
        }
    }
}

// Tamanho da sequência UTF-8 válida em s, ou 0. Um byte inválido em um quadro de texto
// faria o navegador fechar o WebSocket, e nomes Bluetooth podem vir truncados.
static size_t utf8_length(const unsigned char *s)
{
    size_t n;
    if (s[0] < 0x80) return 1;
    if (s[0] >= 0xC2 && s[0] <= 0xDF) n = 2;
    else if (s[0] >= 0xE0 && s[0] <= 0xEF) n = 3;
    else if (s[0] >= 0xF0 && s[0] <= 0xF4) n = 4;
    else return 0;
    for (size_t i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) return 0;
    }
    if ((s[0] == 0xE0 && s[1] < 0xA0) || (s[0] == 0xED && s[1] > 0x9F) ||
        (s[0] == 0xF0 && s[1] < 0x90) || (s[0] == 0xF4 && s[1] > 0x8F)) {
        return 0;
    }
    return n;
}

static void put_string(writer_t *w, const char *text)
{
    const unsigned char *s = (const unsigned char *)text;
    put(w, "\"");
    while (*s) {
        size_t n = utf8_length(s);
        if (n == 0) {
            put(w, "?");
            n = 1;
        } else if (*s == '"' || *s == '\\') {
            put(w, "\\%c", *s);
        } else if (*s < 0x20) {
            put(w, "\\u%04x", *s);
        } else {
            put(w, "%.*s", (int)n, (const char *)s);
        }
        s += n;
    }
    put(w, "\"");
}

static void put_address(writer_t *w, const uint8_t *a)
{
    put(w, "\"%02X:%02X:%02X:%02X:%02X:%02X\"", a[0], a[1], a[2], a[3], a[4], a[5]);
}

size_t proto_format(const bt_event_t *event, char *out)
{
    static const char *const kinds[] = {"confirm", "passkey_display", "passkey_entry", "pin"};
    writer_t w = {out, 0};

    switch (event->type) {
    case BT_EVENT_STATE:
        put(&w, "{\"type\":\"state\",\"version\":1,\"state\":\"%s\"", bt_state_name(event->state));
        if (event->has_device) {
            put(&w, ",\"device\":{\"address\":");
            put_address(&w, event->address);
            if (event->name[0]) {
                put(&w, ",\"name\":");
                put_string(&w, event->name);
            }
            put(&w, "}");
        }
        if (event->state == BT_STATE_RECONNECTING) {
            put(&w, ",\"retry_in_ms\":%lu", (unsigned long)event->retry_in_ms);
        }
        break;
    case BT_EVENT_SCAN_RESULT:
        put(&w, "{\"type\":\"scan_result\",\"address\":");
        put_address(&w, event->address);
        if (event->name[0]) {
            put(&w, ",\"name\":");
            put_string(&w, event->name);
        }
        if (event->rssi) {
            put(&w, ",\"rssi\":%d", event->rssi);
        }
        break;
    case BT_EVENT_SCAN_DONE:
        put(&w, "{\"type\":\"scan_done\"");
        break;
    case BT_EVENT_PAIR_REQUEST:
        put(&w, "{\"type\":\"pair_request\",\"kind\":\"%s\",\"address\":", kinds[event->pair_kind]);
        put_address(&w, event->address);
        if (event->has_code) {
            put(&w, ",\"code\":\"%06lu\"", (unsigned long)event->code);
        }
        put(&w, ",\"timeout_ms\":%lu", (unsigned long)event->timeout_ms);
        break;
    case BT_EVENT_ERROR:
        put(&w, "{\"type\":\"error\",\"code\":\"%s\",\"message\":", event->error_code);
        put_string(&w, event->error_message);
        break;
    }
    put(&w, "}");
    return w.len;
}
