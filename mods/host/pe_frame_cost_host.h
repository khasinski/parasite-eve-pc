#ifndef PE_FRAME_COST_HOST_H
#define PE_FRAME_COST_HOST_H
/* Reads what each drawn frame cost (pe_frame_cost.h) and tells the log: a line when a cost comes back
 * every frame past its rule, once a kind a scene, and each scene's worst frame when the scene ends or a
 * mod names a new place. Any game whose host fires PE_HOOK_FRAME_DRAWN and PE_HOOK_SCENE_END. */
void pe_frame_cost_host_install(void);
void pe_frame_cost_host_shutdown(void);
#endif
