#ifndef PE_SCENE_H
#define PE_SCENE_H

/* What the field is doing with the player: walking about, watching a scripted scene, or being
 * asked something. One answer for every mod that acts on scenes. Only reads the game. */

/* The dialogue boxes on screen, taken together. */
typedef enum PeDialogueState {
    PE_DIALOGUE_NONE,      /* no box */
    PE_DIALOGUE_OPENING,   /* a box is still opening */
    PE_DIALOGUE_PAGE,      /* every box shows a page that a press turns or closes */
    PE_DIALOGUE_QUESTION   /* a box asks something, or its page can't be read to its end */
} PeDialogueState;
PeDialogueState pe_dialogue_state(void);

typedef enum PeSceneState {
    PE_SCENE_NONE,      /* no scripted scene: Aya can move, or a battle, menu, pause or room change */
    PE_SCENE_PLAYING,   /* the room's script holds Aya and nothing waits for an answer */
    PE_SCENE_ASKING,    /* ... and the player has to choose or steer: a question, or a script reading
                         * the pad itself (an elevator's floors, a keypad) */
    PE_SCENE_MOVIE      /* a movie plays: it has its own skip and its own clock */
} PeSceneState;
/* Needs pe_scene_watch() from the mod's init, once; more calls do nothing. 0, or -1 when refused. */
int pe_scene_watch(void);
PeSceneState pe_scene_state(void);

#endif
