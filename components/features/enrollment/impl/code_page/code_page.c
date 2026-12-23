#include "code_page.h"
#include <stdio.h>
#include <stdlib.h>

#define SIZE 2048

static const char s_reload[] = "<meta http-equiv=\"refresh\" content=\"5\">";
static const char s_refused[] = "<p>The server refused the login certificate of this mower. It needs a new one.</p>";

static void write_body(const code_page_t *p, char *out, size_t size)
{
    const char *refused = p->refused ? s_refused : "";
    switch (p->kind) {
    case CODE_PAGE_NO_INTERNET:
        snprintf(out, size, "%s<h1>Waiting for the internet</h1><p>%s.</p>", refused, p->reason);
        break;
    case CODE_PAGE_WAITING:
        snprintf(out, size,
                 "%s<h1>%s</h1><p>Open <a href=\"%s\">%s</a> and approve this code. A phone does it over its mobile internet.</p>"
                 "<p>The code is valid for %d more minute%s.</p>%s",
                 refused, p->code, p->link, p->link, p->minutes, p->minutes == 1 ? "" : "s",
                 p->online ? "" : "<p>The mower has no internet now. It goes on when the internet is back.</p>");
        break;
    case CODE_PAGE_DONE:
        snprintf(out, size, "<h1>Done</h1><p>This is %s. The app can connect to it now.</p>", p->name);
        break;
    case CODE_PAGE_FAILED:
        snprintf(out, size, "<h1>Failed</h1><p>%s.</p><p>Open this page again to start a new try.</p>", p->reason);
        break;
    }
}

char *code_page_write(const code_page_t *page)
{
    char body[SIZE / 2], *text = malloc(SIZE);
    if (!text) return NULL;
    write_body(page, body, sizeof body);
    snprintf(text, SIZE,
             "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width\">%s"
             "<title>RMX mower</title><style>body{font:18px sans-serif;margin:2em}</style></head><body>%s</body></html>",
             page->kind == CODE_PAGE_FAILED ? "" : s_reload, body);
    return text;
}
