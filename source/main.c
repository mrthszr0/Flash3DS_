#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOP_WIDTH     400
#define TOP_HEIGHT    240
#define BOT_WIDTH     320
#define BOT_HEIGHT    240

#define MAX_CARDS     256
#define MAX_TEXT_LEN  256
#define MAX_WRAP_LEN  320
#define Q_CAP         (MAX_CARDS + 1)

typedef struct {
    char question[MAX_TEXT_LEN];
    char answer[MAX_TEXT_LEN];
    bool known;
} Flashcard;

typedef struct {
    float x, y, w, h;
} Rect;

static Flashcard cards[MAX_CARDS];
static int cardCount = 0;

static int qData[Q_CAP];
static int qHead = 0;
static int qTail = 0;

static bool hitRect(Rect r, u16 px, u16 py) {
    return (px >= r.x && px <= (r.x + r.w) && py >= r.y && py <= (r.y + r.h));
}

static void queueReset(void) {
    qHead = 0;
    qTail = 0;
    for (int i = 0; i < cardCount; i++) {
        cards[i].known = false;
        qData[qTail] = i;
        qTail = (qTail + 1) % Q_CAP;
    }
}

static bool queueIsEmpty(void) {
    return qHead == qTail;
}

static int queueFront(void) {
    return qData[qHead];
}

static int queueSize(void) {
    return (qTail - qHead + Q_CAP) % Q_CAP;
}

static int queuePop(void) {
    int val = qData[qHead];
    qHead = (qHead + 1) % Q_CAP;
    return val;
}

static void queuePush(int val) {
    int nextTail = (qTail + 1) % Q_CAP;
    if (nextTail != qHead) {
        qData[qTail] = val;
        qTail = nextTail;
    }
}

static void trimNewline(char* s) {
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

/* Converts Turkish UTF-8 characters missing from EUR/USA 3DS system font
   (g-breve, s-cedilla, dotless i, dotted I) into safe ASCII equivalents. */
static void sanitizeTurkishFor3DS(const char* src, char* dst, size_t maxLen) {
    size_t j = 0;
    const unsigned char* p = (const unsigned char*)src;

    if (p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) {
        p += 3;
    }

    while (*p && j + 1 < maxLen) {
        if (p[0] == 0xC4 && p[1] == 0x9E) { dst[j++] = 'G'; p += 2; }
        else if (p[0] == 0xC4 && p[1] == 0x9F) { dst[j++] = 'g'; p += 2; }
        else if (p[0] == 0xC4 && p[1] == 0xB0) { dst[j++] = 'I'; p += 2; }
        else if (p[0] == 0xC4 && p[1] == 0xB1) { dst[j++] = 'i'; p += 2; }
        else if (p[0] == 0xC5 && p[1] == 0x9E) { dst[j++] = 'S'; p += 2; }
        else if (p[0] == 0xC5 && p[1] == 0x9F) { dst[j++] = 's'; p += 2; }
        else {
            dst[j++] = (char)(*p++);
        }
    }
    dst[j] = '\0';
}

/* Simple, dependency-free word wrap inserting '\n' at spaces */
static void wrapText(const char* src, char* dst, size_t maxLen, int maxCols) {
    size_t di = 0;
    int col = 0;
    size_t i = 0;
    size_t len = strlen(src);

    while (i < len && di + 1 < maxLen) {
        if (src[i] == '\n') {
            dst[di++] = '\n';
            col = 0;
            i++;
            continue;
        }
        size_t wStart = i;
        while (i < len && src[i] != ' ' && src[i] != '\n') {
            i++;
        }
        int wLen = (int)(i - wStart);

        if (col > 0 && col + 1 + wLen > maxCols) {
            if (di + 1 < maxLen) dst[di++] = '\n';
            col = 0;
        } else if (col > 0) {
            if (di + 1 < maxLen) dst[di++] = ' ';
            col++;
        }

        for (int k = 0; k < wLen && di + 1 < maxLen; k++) {
            dst[di++] = src[wStart + k];
            col++;
            if (col >= maxCols && k + 1 < wLen && di + 1 < maxLen) {
                dst[di++] = '\n';
                col = 0;
            }
        }

        while (i < len && src[i] == ' ') i++;
    }
    dst[di] = '\0';
}

static void loadDefaultCards(void) {
    const char* defs[][2] = {
        {"3DS ust ekran cozunurlugu nedir?", "400 x 240 piksel."},
        {"Flash3DS CIA nereye kurulur?", "FBI ile dogrudan 3DS HOME Menusune kurulur."},
        {"Kendi kartlarini nasil eklersin?", "SD kartta /flashcards.csv veya /3ds/flashcards.csv olustur. Format: Soru;Cevap"},
        {"Tekrar Et butonu ne yapar?", "Kart kuyrugun sonuna eklenir, tum kartlari bilene kadar tur surer."}
    };
    cardCount = 4;
    for (int i = 0; i < cardCount; i++) {
        sanitizeTurkishFor3DS(defs[i][0], cards[i].question, MAX_TEXT_LEN);
        sanitizeTurkishFor3DS(defs[i][1], cards[i].answer, MAX_TEXT_LEN);
        cards[i].known = false;
    }
}

static bool loadCardsFromCSV(const char* path) {
    FILE* f = fopen(path, "r");
    if (!f) return false;

    char line[MAX_TEXT_LEN * 2 + 16];
    cardCount = 0;
    while (fgets(line, sizeof(line), f) && cardCount < MAX_CARDS) {
        trimNewline(line);
        char cleanLine[MAX_TEXT_LEN * 2 + 16];
        sanitizeTurkishFor3DS(line, cleanLine, sizeof(cleanLine));

        if (cleanLine[0] == '\0' || cleanLine[0] == '#') continue;

        char* sep = strchr(cleanLine, ';');
        if (!sep) continue;

        *sep = '\0';
        const char* q = cleanLine;
        const char* a = sep + 1;
        while (*a == ' ') a++;
        if (q[0] == '\0' || a[0] == '\0') continue;

        snprintf(cards[cardCount].question, MAX_TEXT_LEN, "%s", q);
        snprintf(cards[cardCount].answer, MAX_TEXT_LEN, "%s", a);
        cards[cardCount].known = false;
        cardCount++;
    }
    fclose(f);
    return cardCount > 0;
}

static void drawTextLeft(C2D_TextBuf buf, const char* str, float x, float y, float scale, u32 color) {
    C2D_Text t;
    C2D_TextParse(&t, buf, str);
    C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor, x, y, 0.5f, scale, scale, color);
}

static void drawWrappedText(C2D_TextBuf buf, const char* str, float x, float y, float scale, u32 color, int maxCols) {
    char wrapped[MAX_WRAP_LEN];
    wrapText(str, wrapped, sizeof(wrapped), maxCols);
    drawTextLeft(buf, wrapped, x, y, scale, color);
}

static void drawCenteredText(C2D_TextBuf buf, const char* str, float cx, float y, float scale, u32 color) {
    C2D_Text t;
    C2D_TextParse(&t, buf, str);
    C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor | C2D_AlignCenter, cx, y, 0.5f, scale, scale, color);
}

static void drawButton(C2D_TextBuf buf, Rect r, u32 bgColor, const char* label, u32 textColor) {
    C2D_DrawRectSolid(r.x, r.y, 0.5f, r.w, r.h, bgColor);
    drawCenteredText(buf, label, r.x + r.w / 2.0f, r.y + (r.h / 2.0f) - 10.0f, 0.58f, textColor);
}

int main(int argc, char* argv[]) {
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();

    C3D_RenderTarget* top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    C2D_TextBuf dynBuf = C2D_TextBufNew(4096);

    const char* loadedPath = NULL;
    if (loadCardsFromCSV("sdmc:/Flash3DS/flashcards.csv")) {
        loadedPath = "/Flash3DS/flashcards.csv";
    } else if (loadCardsFromCSV("sdmc:/3ds/flashcards.csv")) {
        loadedPath = "/3ds/flashcards.csv";
    } else if (loadCardsFromCSV("sdmc:/flashcards.csv")) {
        loadedPath = "/flashcards.csv";
    } else {
        loadDefaultCards();
    }
    queueReset();

    bool showAnswer = false;
    int knownCount = 0;
    int repeatCount = 0;

    u32 clrBg       = C2D_Color32(0x16, 0x1B, 0x22, 0xFF);
    u32 clrCard     = C2D_Color32(0x21, 0x26, 0x2D, 0xFF);
    u32 clrAnsBox   = C2D_Color32(0x1C, 0x2D, 0x26, 0xFF);
    u32 clrHeader   = C2D_Color32(0x0D, 0x11, 0x17, 0xFF);
    u32 clrWhite    = C2D_Color32(0xF0, 0xF6, 0xFC, 0xFF);
    u32 clrMuted    = C2D_Color32(0x8B, 0x94, 0x9E, 0xFF);
    u32 clrBlue     = C2D_Color32(0x2F, 0x81, 0xF7, 0xFF);
    u32 clrGreen    = C2D_Color32(0x23, 0x86, 0x36, 0xFF);
    u32 clrOrange   = C2D_Color32(0xD2, 0x99, 0x22, 0xFF);
    u32 clrBarBg    = C2D_Color32(0x30, 0x36, 0x3D, 0xFF);

    Rect btnShow    = { 30.0f,  75.0f, 260.0f, 70.0f };
    Rect btnRepeat  = { 18.0f,  75.0f, 134.0f, 70.0f };
    Rect btnKnown   = { 168.0f, 75.0f, 134.0f, 70.0f };
    Rect btnRestart = { 40.0f,  85.0f, 240.0f, 65.0f };

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();
        if (kDown & KEY_START) break;

        touchPosition touch;
        hidTouchRead(&touch);
        bool touched = (kDown & KEY_TOUCH) != 0;

        if (kDown & KEY_SELECT) {
            queueReset();
            showAnswer = false;
            knownCount = 0;
            repeatCount = 0;
        }

        if (queueIsEmpty()) {
            if ((kDown & KEY_A) || (touched && hitRect(btnRestart, touch.px, touch.py))) {
                queueReset();
                showAnswer = false;
                knownCount = 0;
                repeatCount = 0;
            }
        } else if (!showAnswer) {
            if ((kDown & KEY_A) || (touched && hitRect(btnShow, touch.px, touch.py))) {
                showAnswer = true;
            }
        } else {
            if ((kDown & KEY_Y) || (kDown & KEY_A) || (touched && hitRect(btnKnown, touch.px, touch.py))) {
                int idx = queuePop();
                cards[idx].known = true;
                knownCount++;
                showAnswer = false;
            } else if ((kDown & KEY_X) || (kDown & KEY_B) || (touched && hitRect(btnRepeat, touch.px, touch.py))) {
                int idx = queuePop();
                queuePush(idx);
                repeatCount++;
                showAnswer = false;
            }
        }

        C2D_TextBufClear(dynBuf);
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

        /* --- TOP SCREEN (400 x 240) --- */
        C2D_TargetClear(top, clrBg);
        C2D_SceneBegin(top);

        C2D_DrawRectSolid(0, 0, 0.5f, TOP_WIDTH, 32, clrHeader);
        char headerText[128];
        snprintf(headerText, sizeof(headerText), "Flash3DS  |  Bildim: %d / %d  |  Kalan: %d",
                 knownCount, cardCount, queueSize());
        drawTextLeft(dynBuf, headerText, 12.0f, 8.0f, 0.5f, clrWhite);

        float progress = (cardCount > 0) ? ((float)knownCount / (float)cardCount) : 0.0f;
        C2D_DrawRectSolid(0, 32, 0.5f, TOP_WIDTH, 5, clrBarBg);
        C2D_DrawRectSolid(0, 32, 0.5f, TOP_WIDTH * progress, 5, clrGreen);

        if (queueIsEmpty()) {
            C2D_DrawRectSolid(24, 58, 0.5f, 352, 150, clrCard);
            drawCenteredText(dynBuf, "Tebrikler! Tum kartlar bitti.", TOP_WIDTH / 2.0f, 88.0f, 0.62f, clrGreen);
            char summary[128];
            snprintf(summary, sizeof(summary), "Toplam Kart: %d   |   Tekrar: %d", cardCount, repeatCount);
            drawCenteredText(dynBuf, summary, TOP_WIDTH / 2.0f, 130.0f, 0.5f, clrWhite);
            drawCenteredText(dynBuf, "Bastan baslamak icin dokun veya A'ya bas.", TOP_WIDTH / 2.0f, 165.0f, 0.45f, clrMuted);
        } else {
            Flashcard* cur = &cards[queueFront()];

            C2D_DrawRectSolid(16, 48, 0.5f, 368, showAnswer ? 82 : 172, clrCard);
            drawTextLeft(dynBuf, "SORU", 28.0f, 54.0f, 0.42f, clrBlue);
            drawWrappedText(dynBuf, cur->question, 28.0f, 72.0f, 0.52f, clrWhite, 42);

            if (showAnswer) {
                C2D_DrawRectSolid(16, 138, 0.5f, 368, 88, clrAnsBox);
                drawTextLeft(dynBuf, "CEVAP", 28.0f, 144.0f, 0.42f, clrGreen);
                drawWrappedText(dynBuf, cur->answer, 28.0f, 162.0f, 0.50f, clrWhite, 44);
            }
        }

        /* --- BOTTOM SCREEN (320 x 240) --- */
        C2D_TargetClear(bottom, clrBg);
        C2D_SceneBegin(bottom);

        char sourceInfo[96];
        if (loadedPath) {
            snprintf(sourceInfo, sizeof(sourceInfo), "Kaynak: %s", loadedPath);
        } else {
            snprintf(sourceInfo, sizeof(sourceInfo), "Kaynak: Ornek Kartlar (CSV yok)");
        }
        drawCenteredText(dynBuf, sourceInfo, BOT_WIDTH / 2.0f, 18.0f, 0.45f, clrMuted);

        if (queueIsEmpty()) {
            drawButton(dynBuf, btnRestart, clrBlue, "Yeniden Basla (A)", clrWhite);
        } else if (!showAnswer) {
            drawButton(dynBuf, btnShow, clrBlue, "Cevabi Goster (A)", clrWhite);
        } else {
            drawButton(dynBuf, btnRepeat, clrOrange, "Tekrar (B)", clrWhite);
            drawButton(dynBuf, btnKnown, clrGreen, "Bildim (A)", clrWhite);
        }

        drawCenteredText(dynBuf, "SELECT: Sifirla   |   START: Cikis", BOT_WIDTH / 2.0f, 208.0f, 0.45f, clrMuted);

        C3D_FrameEnd(0);
    }

    C2D_TextBufDelete(dynBuf);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}
