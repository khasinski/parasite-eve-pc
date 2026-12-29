#include "menu_memcard_image.h"
#include "menu_memcard_menu.h"
#include "menu_memcard_screen.h"
#include "pe1/boot.h"
#include "pe_hooks.h"
#include "pe1/memcard.h"
#include "pe1/mouse_input.h"
#include <psyz/video.h>
#include <stdio.h>

/* Screen state belongs to the original title module. Native GPU tags and
 * DRAWENV no longer share hardcoded PS1 byte offsets with image workspaces. */
static MemcardScreenBuffer g_MemcardScreenStorage[2];
MemcardScreenBuffer *g_MemcardScreenBuffers[2] = {
    &g_MemcardScreenStorage[0], &g_MemcardScreenStorage[1]
};
MemcardScreenBuffer *g_MemcardCurrentScreen;
s32 g_MemcardScreenPage, g_LogoFadePlayed;
s32 g_MemcardPrevPad, g_MemcardScreenTimer;
DISPENV g_MemcardListSavedDispEnv[2];
DRAWENV g_MemcardListSavedDrawEnv[2];

static inline MemcardImageNode *MenuCard_FindImageNode(s32 kind) {
    MemcardImageNode *node;

    for (node = (g_MemcardActiveNodeHead); node != 0; node = node->next) {
        if (node->kind == kind) {
            break;
        }
    }
    return node;
}

/* The mouse over the title menu: its rows are 20 pixels apart, the cursor's
 * y on each (140 Load when a card has a file, 160 New Game, 180 Continue,
 * 200 Tutorial), each row's words drawn from y + 2. The rows the cursor can
 * take are those Up/Down reach (MenuCard_HandleListInput). */
static void MenuCard_PointListRow(MemcardImageNode *cursor) {
    static unsigned seen;
    int x, y, row;
    if (!Mouse_Moved(&seen, &x, &y) || x < 96 || x >= 224 || y < 142) {
        return;
    }
    row = 140 + (y - 142) / 20 * 20;
    if (row == cursor->y || row < (MenuCard_FindImageNode(6)->intensity == 0x100 ? 140 : 160) ||
        row > MenuCard_FindImageNode(5)->y) {
        return;
    }
    g_MemcardScreenTimer = 0;
    cursor->y = row;
    Menu_PlayMoveSound();
}

/* Scroll and confirm handling for the memory card list screen. */
void MenuCard_HandleListInput(void) {
    s32 pad;
    s32 y;
    MemcardImageNode *node;

    pad = Draw_RemapStatusFlags();
    Mouse_NoteTitleScreen();
    if(g_BootHostActive && g_BootHostPadEventCount && pad!=g_MemcardPrevPad){
        printf("{\"event\":\"title_input\",\"vblank\":%u,\"pad\":%u,\"timer\":%d,\"nodes\":[",
            g_BootHostVBlankCount,(u32)pad,g_MemcardScreenTimer);
        const char *separator="";
        for(MemcardImageNode *n=g_MemcardActiveNodeHead;n;n=n->next){
            printf("%s{\"kind\":%d,\"y\":%d,\"intensity\":%d,\"target\":%d,\"step\":%d}",
                separator,n->kind,n->y,n->intensity,n->targetY,n->stepY);separator=",";
        }
        puts("]}");fflush(stdout);
    }
    if ((pad & 0x800) && !(g_MemcardPrevPad & 0x800)) {
        node = MenuCard_FindImageNode(2);
        if (node != 0 && node->intensity > 0x80) {
            node = MenuCard_FindImageNode(1);
            if (node->stepY == 0) {
                node->stepY = 1;
                node->parameter = 8;
                node->field14 = MenuCard_AttachFadePayload;
                g_MemcardScreenTimer = 0;
                Menu_PlayConfirmSound();
            }
        }
    }
    node = MenuCard_FindImageNode(5);
    if (node != 0 && node->draw == 0) {
        if (MemCard_IsPortPresent(0) != 0 || MemCard_IsPortPresent(1) != 0) {
            if (node->y < 200) {
                node->y++;
                MenuCard_FindImageNode(4)->targetY = 16;
                g_MemcardScreenTimer = 0;
            }
            if (node->y == 200 && MemCard_HasAnyPresentFile() != 0) {
                node = MenuCard_FindImageNode(6);
                if (node->targetY == 0) {
                    node->draw = MenuCard_UpdateFadeDisplay;
                    node->update = MenuCard_BlendRotatedImage;
                    node->targetY = 20;
                    node->stepY = 1;
                }
            }
        } else if (node->y >= 181) {
            node->y--;
            if (MenuCard_FindImageNode(7)->y > node->y) {
                MenuCard_FindImageNode(7)->y = node->y;
            }
            MenuCard_FindImageNode(4)->targetY = -16;
            g_MemcardScreenTimer = 0;
        }
        if (MemCard_HasAnyPresentFile() == 0) {
            node = MenuCard_FindImageNode(6);
            if (node->targetY == 0x54) {
                node->draw = MenuCard_DecreaseFade;
            }
            if (node->intensity != 0) {
                node->stepY = -1;
                if (MenuCard_FindImageNode(7)->y == 140) {
                    MenuCard_FindImageNode(7)->y = 160;
                }
            }
        }
        node = MenuCard_FindImageNode(7);
        MenuCard_PointListRow(node);
        if (pad & 0x20) {
            if (node->y == 160 || node->y == 180 || node->y == 200 || node->y == 140) {
                g_MemcardScreenTimer = 1001;
                Menu_PlayConfirmSound();
            }
        }
        if ((pad & 0x1000) && !(g_MemcardPrevPad & 0x1000)) {
            y = node->y;
            if (MenuCard_FindImageNode(6)->intensity == 0x100 ? y >= 141 : y >= 161) {
                g_MemcardScreenTimer = 0;
                node->y -= 20;
                Menu_PlayMoveSound();
            }
        }
        if ((pad & 0x4000) && !(g_MemcardPrevPad & 0x4000)) {
            y = node->y;
            if (y <= MenuCard_FindImageNode(5)->y - 20) {
                g_MemcardScreenTimer = 0;
                node->y += 20;
                Menu_PlayMoveSound();
            }
        }
    }
    g_MemcardPrevPad = pad;
}

/* Fade a two-part logo in and out over 480 frames on the flipping screens. */
void MenuCard_ShowLogoFade(void) {
    MemcardSprite sprites[2][2];
    MemcardDrawTPage tpages[2][2];
    RECT overlay;
    MemcardTim *tim;
    MemcardTimBlock *block;
    MemcardSprite *sprite;
    MemcardDrawTPage *tpage;
    s32 i;
    s32 page;
    s32 shade;
    s32 widescreen;
    s32 stalePages;

    tim = (MemcardTim *)&g_MemcardImageBundle[g_MemcardImageOffsets[8]];
    LoadImage(&tim->clut.rect, tim->clut.data);
    block = &tim->clut;
    block = (MemcardTimBlock *)((u32 *)block + (block->size >> 2));
    LoadImage(&block->rect, block->data);
    DrawSync(0);

    for (i = 0; i < 2; i++) {
        sprite = sprites[i & 1];
        tpage = tpages[i & 1];
        SetDrawTPage(tpage, 0, 0, 0x18);
        sprite->tag.length = 4;
        sprite->code = 0x64;
        sprite->x0 = 0x20;
        sprite->y0 = 0x58;
        sprite->u0 = sprite->v0 = 0;
        sprite->clut = 0x7800;
        sprite->w = 0x100;
        sprite->h = 0x40;
        sprite++;
        SetDrawTPage(tpage + 1, 0, 0, 0x19);
        sprite->tag.length = 4;
        sprite->code = 0x64;
        sprite->x0 = 0x11C;
        sprite->y0 = 0x50;
        sprite->u0 = sprite->v0 = 0;
        sprite->clut = 0x7800;
        sprite->w = 8;
        sprite->h = 0x50;
    }

    {
        MemcardScreenBuffer *first = g_MemcardScreenBuffers[0];
        MemcardScreenBuffer *second = g_MemcardScreenBuffers[1];

        second->disp.isrgb24 = 0;
        first->disp.isrgb24 = 0;
    }
    /* The first logo draw is RGB555, including opaque-black STP pixels.
     * Leave RGB24 before exposing that page at its first VSync. */
    PutDispEnv(&g_MemcardScreenBuffers[g_MemcardScreenPage == 0]->disp);
    SetDispMask(1);
    widescreen = Psyz_VideoGetWidescreen();
    stalePages = 0;

    for (i = 0; i < 480; i++) {
        /* The logo is drawn over the last frame without a clear. Widescreen
         * switched while it shows changes the logo's drawn shape, so the old
         * shape would stay around the new one: clear each page once before
         * it is next drawn (the shown page stays until the flip). */
        if (Psyz_VideoGetWidescreen() != widescreen) {
            widescreen = Psyz_VideoGetWidescreen();
            stalePages = 2;
        }
        if (stalePages > 0 && g_MemcardCurrentScreen != NULL) {
            ClearImage(&g_MemcardCurrentScreen->draw.clip, 0, 0, 0);
            stalePages--;
        }
        page = g_MemcardScreenPage == 0;
        g_MemcardScreenPage = page;
        g_MemcardCurrentScreen = g_MemcardScreenBuffers[page];
        sprite = sprites[i & 1];
        tpage = tpages[i & 1];
        if (i < 32) {
            shade = i * 4;
        } else if (i < 424) {
            if (i >= 392) {
                shade = (424 - i) * 4;
            } else {
                shade = 0x80;
            }
        } else {
            shade = 0;
        }
        sprite->r0 = sprite->g0 = sprite->b0 = shade;
        DrawPrim(tpage);
        DrawPrim(sprite);
        sprite++;
        sprite->r0 = sprite->g0 = sprite->b0 = shade;
        DrawSync(0);
        if (g_MemcardCurrentScreen->overlay.w > 0) {
            overlay = g_MemcardCurrentScreen->overlay;
            overlay.x = overlay.x * 3 >> 1;
            if (g_MemcardScreenPage == 0) {
                overlay.y += 240;
            }
            overlay.w = overlay.w * 3 >> 1;
            LoadImage(&overlay, g_MemcardCurrentScreen->overlayImage);
        }
        VSync(0);
        ResetGraph(1);
        PutDrawEnv(&g_MemcardCurrentScreen->draw);
        PutDispEnv(&g_MemcardCurrentScreen->disp);
    }

    SetDispMask(0);
    {
        MemcardScreenBuffer *first = g_MemcardScreenBuffers[0];
        MemcardScreenBuffer *second = g_MemcardScreenBuffers[1];

        second->disp.isrgb24 = 1;
        first->disp.isrgb24 = 1;
    }
}

/* Run the title/card-selection screen, then restore the game display. */
s32 MenuCard_RunListScreen(void) {
    s32 searchKind;
    s32 wantedKind;
    u32 prefix;
    u32 packedColor;
    RECT rect;
    RECT overlay;
    MemcardImageNode *oldFreeHead;
    MemcardImageNode *previous;
    MemcardImageNode *selection;
    MemcardImageNode *nextFree;
    MemcardImageNode *freeEnd;
    MemcardImageNode *freeNode;
    MemcardImageNode *node;
    s32 selectionY;
    s32 screenYRestore;
    s32 titleMode;
    s32 elapsed;
    s32 page;
    s32 initialPage;
    s32 waitFrames;
    s32 result;
    s32 skipIntro;
    s32 loaded = 0;
    s32 groupsRemaining;
    u32 rgb0;
    u32 rgb1;
    u32 rgb2;
    MemcardImage *image;
    u32 *source;
    u32 *destination;

    /* Save both display pages before borrowing their backing memory. */
    g_MemcardListSavedDispEnv[0] = g_RenderDispEnvArray[0];
    g_MemcardListSavedDispEnv[1] = g_RenderDispEnvArray[1];
    titleMode = g_PeImageMountFlags & 1;
    g_MemcardListSavedDrawEnv[0] = g_RenderDrawEnvArray[0];
    g_MemcardListSavedDrawEnv[1] = g_RenderDrawEnvArray[1];
    g_MemcardScreenBuffers[0] = &g_MemcardScreenStorage[0];
    g_MemcardScreenBuffers[1] = &g_MemcardScreenStorage[1];
    g_RenderFrontBufferBase[0] = g_MemcardScreenStorage[0].packets;
    g_RenderBackBufferBase[0] = g_MemcardScreenStorage[1].packets;
    D_800B0E38.ordering[0] = g_MemcardScreenStorage[0].ordering;
    g_RenderOtBufferBaseAlt[0] = (u8 *)g_MemcardScreenStorage[1].ordering;
    Draw_SetPresentEnabled(1);
    result = -1;
    skipIntro = g_BootSkipIntro;
    do {
        MemCard_SetDialogActive(1);
        MemCard_InitState();
        SetDispMask(0);
        rect.x = 0x140;
        rect.w = 0xA0;
        rect.y = 0;
        rect.h = 0x100;
        MoveImage(&rect, 0x2C0, 0);
        DrawSync(0);
        VSync(0);
        VSync(0);
        SetDefDrawEnv(&g_MemcardFirstDrawScreen->draw, 0, 0, 0x140, 0xF0);
        SetDefDrawEnv(&g_MemcardSecondScreenView->draw, 0, 0xF0, 0x140, 0xF0);
        SetDefDispEnv(&g_MemcardScreenBuffers[0]->disp, 0, 0xF0, 0x140, 0xF0);
        SetDefDispEnv(&g_MemcardScreenBuffers[1]->disp, 0, 0, 0x140, 0xF0);
        g_MemcardScreenBuffers[0]->disp.screen.y = g_MemcardScreenBuffers[1]->disp.screen.y = 0;
        g_MemcardScreenBuffers[0]->disp.screen.h = g_MemcardScreenBuffers[1]->disp.screen.h = 0xF0;
        g_MemcardScreenBuffers[0]->disp.isrgb24 = g_MemcardScreenBuffers[1]->disp.isrgb24 = 1;
        g_MemcardScreenBuffers[0]->dirty.w = g_MemcardScreenBuffers[1]->dirty.w = 0;
        g_MemcardScreenBuffers[0]->overlay.w = g_MemcardScreenBuffers[1]->overlay.w = 0;
        rect.x = 0;
        rect.y = 0;
        rect.w = 0x1E0;
        rect.h = 0x1E0;
        ClearImage(&rect, 0, 0, 0);
        DrawSync(0);
        VSync(0);
        VSync(0);
        /* The publisher logo (image 8) is the USA release's; the Japanese title has none. */
        if (g_LogoFadePlayed == 0 && !PE_JAPAN) {
            g_LogoFadePlayed = 1;
            if (!skipIntro) {
                MenuCard_ShowLogoFade();
            }
        }
        if (titleMode != 0) {
            PeHookTitleUi titlePre = {.stage = 0, .title_mode = titleMode};
            PE_HOOK(PE_HOOK_TITLE_UI, &titlePre);
            if (!skipIntro && !titlePre.skip_intro_video && MenuCard_PlayVideo(1) != 0) {
                waitFrames = 0;
                do {
                    waitFrames += 1;
                    MemCard_UpdateSavePolling();
                    VSync(0);
                } while (waitFrames < 0x3C);
            }
            skipIntro = 0; /* an idle title plays the movie as before */
            /* The native movie restores the game's 15-bit/224-line pages.
             * This screen still composites authored RGB24 images in its own
             * two 240-line pages, as configured before the movie above. */
            SetDefDrawEnv(&g_MemcardScreenBuffers[0]->draw,0,0,320,240);
            SetDefDrawEnv(&g_MemcardScreenBuffers[1]->draw,0,240,320,240);
            SetDefDispEnv(&g_MemcardScreenBuffers[0]->disp,0,240,320,240);
            SetDefDispEnv(&g_MemcardScreenBuffers[1]->disp,0,0,320,240);
            g_MemcardScreenBuffers[0]->disp.isrgb24=g_MemcardScreenBuffers[1]->disp.isrgb24=1;
            g_MemcardScreenBuffers[0]->draw.isbg = 0;
            g_MemcardScreenBuffers[1]->draw.isbg = 0;
            g_MemcardScreenBuffers[0]->dirty.w = g_MemcardScreenBuffers[1]->dirty.w = 0;
            g_MemcardScreenPage = g_ActiveDrawSlot;
            g_MemcardScreenBuffers[0]->overlay.w = g_MemcardScreenBuffers[1]->overlay.w = 0;
            /* The Japanese picture area is a row higher: one row less above, one more below. */
            rect.x = 0;
            rect.y = 0;
            rect.w = 0x1E0;
            rect.h = PE_JAPAN ? 0x13 : 0x14;
            ClearImage(&rect, 0, 0, 0);
            rect.x = 0;
            rect.y = PE_JAPAN ? 0xDF : 0xE0;
            rect.w = 0x1E0;
            rect.h = PE_JAPAN ? 0x11 : 0x10;
            ClearImage(&rect, 0, 0, 0);
            rect.x = 0;
            rect.y = 0xF0;
            rect.w = 0x1E0;
            rect.h = PE_JAPAN ? 0x13 : 0x14;
            ClearImage(&rect, 0, 0, 0);
            rect.x = 0;
            rect.y = PE_JAPAN ? 0x1CF : 0x1D0;
            rect.w = 0x1E0;
            rect.h = PE_JAPAN ? 0x11 : 0x10;
            ClearImage(&rect, 0, 0, 0);
            initialPage = g_MemcardScreenPage == 0;
            g_MemcardScreenPage = initialPage;
            g_MemcardCurrentScreen = g_MemcardScreenBuffers[initialPage];
            DrawSync(0);
            if (g_MemcardCurrentScreen->overlay.w > 0) {
                overlay = g_MemcardCurrentScreen->overlay;
                overlay.x = (s16) ((overlay.x * 3) >> 1);
                if (g_MemcardScreenPage == 0) {
                    overlay.y += 0xF0;
                }
                overlay.w = (s16) ((overlay.w * 3) >> 1);
                LoadImage(&overlay, g_MemcardCurrentScreen->overlayImage);
            }
            VSync(0);
            ResetGraph(1);
            PutDrawEnv(&g_MemcardCurrentScreen->draw);
            PutDispEnv(&g_MemcardCurrentScreen->disp);
        }
        MenuCard_FlipScreenPages();
        VSync(0);
        SetDispMask(1);
        /* Rebuild the eight-node free list for this menu pass. */
        freeNode = g_MemcardImageNodePool;
        freeEnd = &g_MemcardImageNodePool[7];
        if (g_MemcardImageNodePool < freeEnd) {
            do {
                nextFree = &freeNode[1];
                freeNode->next = nextFree;
                freeNode = nextFree;
            } while (freeNode < freeEnd);
        }
        freeNode->next = 0;
        g_MemcardFreeImageNodes = g_MemcardImageNodePool;
        g_MemcardPendingNodeTail = 0;
        g_MemcardPendingNodeHead = 0;
        g_MemcardActiveNodeTail = 0;
        g_MemcardActiveNodeHead = 0;
        MenuCard_CreateImageNode(1)->field14 = MenuCard_CreateFadeImageNode;
        g_MemcardScreenTimer = titleMode;
        if (titleMode < 0x3E8) {
            do {
                page = g_MemcardScreenPage == 0;
                g_MemcardScreenPage = page;
                g_MemcardCurrentScreen = g_MemcardScreenBuffers[page];
                MemCard_UpdateSavePolling();
                Field_HandleStateTransition();
                {
                    MemcardImageNode *menuNode = MenuCard_FindImageNode(5);
                    PeHookTitleUi titleIn = {
                        .stage = 1,
                        .title_mode = titleMode,
                        .menu_ready = (titleMode != 0 && menuNode != 0 && menuNode->draw == 0),
                        .page = g_MemcardScreenPage,
                        .pad = titleMode != 0 ? (unsigned)Draw_RemapStatusFlags() : 0u,
                    };
                    if (titleMode != 0) {
                        PE_HOOK(PE_HOOK_TITLE_UI, &titleIn);
                    }
                    if (titleIn.reset_timer) {
                        g_MemcardScreenTimer = 0;
                    }
                    if (titleIn.suppress_native) {
                        g_MemcardPrevPad = (s32)titleIn.pad;
                    } else {
                        MenuCard_HandleListInput();
                    }
                    PE_HOOK(PE_HOOK_TITLE_FRAME, &loaded);
                    if (loaded) {
                        break;
                    }
                    if (!titleIn.skip_redraw) {
                        MenuCard_RedrawImageNodes();
                    }
                }
                node = (g_MemcardActiveNodeHead);
                previous = 0;
                if (node != 0) {
                    do {
                        if (node->freePending != 0) {
                            if (previous != 0) {
                                previous->next = node->next;
                            } else {
                                g_MemcardActiveNodeHead = node->next;
                            }
                            if (g_MemcardActiveNodeTail == node) {
                                g_MemcardActiveNodeTail = previous;
                            }
                            oldFreeHead = g_MemcardFreeImageNodes;
                            g_MemcardFreeImageNodes = node;
                            node->next = oldFreeHead;
                            if (previous != 0) {
                                node = previous->next;
                            } else {
                                node = (g_MemcardActiveNodeHead);
                            }
                        } else {
                            previous = node;
                            node = node->next;
                        }
                    } while (node != 0);
                }
                {
                    MemcardImageNode *pending = g_MemcardPendingNodeHead;
                    if (pending != 0) {
                        MemcardImageNode *tail = g_MemcardActiveNodeTail;
                        MemcardImageNode *nextTail;

                        if (tail != 0) {
                            nextTail = g_MemcardPendingNodeTail;
                            tail->next = pending;
                        } else {
                            nextTail = g_MemcardPendingNodeTail;
                            g_MemcardActiveNodeHead = pending;
                        }
                        g_MemcardActiveNodeTail = nextTail;
                        g_MemcardPendingNodeTail = 0;
                        g_MemcardPendingNodeHead = 0;
                    }
                }
                DrawSync(0);
                if (g_MemcardCurrentScreen->overlay.w > 0) {
                    overlay = g_MemcardCurrentScreen->overlay;
                    overlay.x = (s16) ((overlay.x * 3) >> 1);
                    if (g_MemcardScreenPage == 0) {
                        overlay.y += 0xF0;
                    }
                    overlay.w = (s16) ((overlay.w * 3) >> 1);
                    LoadImage(&overlay, g_MemcardCurrentScreen->overlayImage);
                }
                if (titleMode != 0) {
                    MemcardImageNode *menuNode = MenuCard_FindImageNode(5);
                    PeHookTitleUi titleDraw = {
                        .stage = 2,
                        .title_mode = titleMode,
                        .menu_ready = (menuNode != 0 && menuNode->draw == 0),
                        .page = g_MemcardScreenPage,
                    };
                    PE_HOOK(PE_HOOK_TITLE_UI, &titleDraw);
                }
                VSync(2);
                ResetGraph(1);
                PutDrawEnv(&g_MemcardCurrentScreen->draw);
                PutDispEnv(&g_MemcardCurrentScreen->disp);
                elapsed = g_MemcardScreenTimer + titleMode;
                g_MemcardScreenTimer = elapsed;
            } while (elapsed < 0x3E8);
        }
        SetDispMask(0);
        rect.x = 0x2C0;
        rect.w = 0xA0;
        rect.y = 0;
        rect.h = 0x100;
        MoveImage(&rect, 0x140, 0);
        rect.x = 0;
        rect.y = 0;
        rect.w = 0x140;
        rect.h = 0x1E0;
        ClearImage(&rect, 0, 0, 0);
        DrawSync(0);
        VSync(0);
        VSync(0);
        screenYRestore = 8;
        Draw_InitBuffers();
        Draw_SelectBuffer();
        Draw_PresentFrame(2);
        if (loaded == PE_TITLE_START_IMPORTED) {
            result = PE_NEW_GAME_TITLE; /* a mod plays another game in a new game */
            GameTime_InitCounter2();
            GameTime_InitCounter0();
            Boot_RequestPrologueSkip();
        } else if (loaded && loaded != PE_TITLE_LOAD_IMPORTED) {
            result = 2; /* a mod loaded a save: on as Continue */
        } else if (loaded == PE_TITLE_LOAD_IMPORTED || g_MemcardScreenTimer >= 0x3E9) {
            selectionY = 0; /* PE_TITLE_LOAD_IMPORTED: the card's load screen, as Load */
            if (loaded != PE_TITLE_LOAD_IMPORTED) {
                wantedKind = 7;
                selection = (g_MemcardActiveNodeHead);
                while (selection != 0) {
                    searchKind = selection->kind;
                    if (searchKind == wantedKind) {
                        break;
                    }
                    selection = selection->next;
                }
                selectionY = selection->y;
            }
            if (selectionY == 0xA0) {
                result = 1;
                GameTime_InitCounter2();
                GameTime_InitCounter0();
            } else if ((selectionY >= 0xB5) || ((selectionY == 0xB4) && (MemCard_IsPortPresent(0) == 0) && (MemCard_IsPortPresent(1) == 0))) {
                result = 3;
            } else {
                Draw_SetPresentImage(g_MemcardScreenStorage[1].presentImage);
                image = (MemcardImage *)&g_MemcardImageBundle[*g_MemcardImageOffsets];
                source = (u32 *)(image + 1);
                groupsRemaining = (image->width * image->height) / 6;
                destination = (u32 *)(g_MemcardScreenStorage[1].presentImage);
                /* Pack four RGB24 pixels into two dimmed RGB555 words.
                 * The inclusive last group is intentional: retail uses >= 0. */
                if (groupsRemaining >= 0) {
                    do {
                        rgb0 = *source++;
                        rgb1 = *source++;
                        rgb2 = *source++;
                        groupsRemaining -= 1;
                        prefix = ((rgb0 >> 3) & 0x1F);
                        prefix |= ((rgb0 >> 6) & 0x3E0);
                        prefix |= ((rgb0 >> 9) & 0x7C00);
                        prefix |= ((rgb0 >> 0xB) & 0x1F0000);
                        prefix |= ((rgb1 << 0x12) & 0x03E00000);
                        packedColor = ((prefix | ((rgb1 << 0xF) & 0x7C000000)) >> 2) & 0x1CE71CE7;
                        *destination++ = packedColor;
                        prefix = ((rgb1 >> 0x13) & 0x1F);
                        prefix |= ((rgb1 >> 0x16) & 0x3E0);
                        prefix |= ((rgb2 << 7) & 0x7C00);
                        prefix |= ((rgb2 << 5) & 0x1F0000);
                        prefix |= ((rgb2 * 4) & 0x03E00000);
                        packedColor = ((prefix | ((rgb2 >> 1) & 0x7C000000)) >> 2) & 0x1CE71CE7;
                        *destination++ = packedColor;
                    } while (groupsRemaining >= 0);
                }
                SetDispMask(1);
#ifdef PE_MODS
                if (loaded == PE_TITLE_LOAD_IMPORTED) Menu_OpenImportedCardLoad();   /* the selected game's saves */
                else
#endif
                    Menu_OpenMemCardSelectDialog(0);
                Save_SetTitleStyleFlag(selectionY == 0x8C);
                do {
                    Field_HandleStateTransition();
                    result = Menu_RunFrameWithArg(0);
                } while (result == 0);
                loaded = PE_TITLE_STAY;
                if ((result == 2) && (selectionY == 0x8C)) {
                    GameTime_InitCounter2();
                }
                SetDispMask(0);
                Draw_SetPresentImage(0);
                rect.x = 0;
                rect.y = 0;
                rect.w = 0x140;
                rect.h = 0x1E0;
                ClearImage(&rect, 0, 0, 0);
                DrawSync(0);
                screenYRestore = g_RenderDispEnvArray[0].screen.y;
            }
        }
    } while (result < 0);
    g_RenderDrawEnvArray[0] = g_MemcardListSavedDrawEnv[0];
    g_RenderDrawEnvArray[1] = g_MemcardListSavedDrawEnv[1];
    g_RenderDispEnvArray[0] = g_MemcardListSavedDispEnv[0];
    g_RenderDispEnvArray[1] = g_MemcardListSavedDispEnv[1];
    {
        /* Color processing is complete; reuse its scratch for display Y. */
        packedColor = screenYRestore;
        g_RenderDispEnvArray[1].screen.y = packedColor;
        g_RenderDispEnvArray[0].screen.y = packedColor;
    }
    Psyz_VideoSetRgb24Backdrop(NULL,NULL,0,0,0,0);
    MemCard_SetDialogActive(0);
    Draw_SetPresentEnabled(0);
    return result;
}
